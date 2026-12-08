#include "Application.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

#include "DiscordWindow.h"
#include "UiWindow.h"
#include "Host.h"
#include "ProgressWindow.h"
#include "SettingsWindow.h"
#include "Sha256.h"

namespace {

std::filesystem::path behaviourFile() {
    return settingsFolder() / "behaviour.json";
}

// Whether minimising keeps the window in the taskbar. The default is to keep it there.
bool loadKeepInTaskbar() {
    try {
        std::ifstream in(behaviourFile());
        if (!in) {
            return true;
        }
        return Json::parse(in).at("keepInTaskbar").get<bool>();
    } catch (const std::exception&) {
        return true;
    }
}

void saveKeepInTaskbar(bool keepInTaskbar) {
    try {
        std::filesystem::create_directories(behaviourFile().parent_path());
        std::ofstream out(behaviourFile(), std::ios::trunc);
        out << Json{{"keepInTaskbar", keepInTaskbar}}.dump(2) << '\n';
    } catch (const std::exception&) {
        // The choice still applies until the program closes, so a failed save isn't worth stopping for.
    }
}

std::string lowercase(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

const char* stageName(UpdateStage stage) {
    switch (stage) {
        case UpdateStage::Checking: return "checking";
        case UpdateStage::Current: return "current";
        case UpdateStage::Available: return "available";
        case UpdateStage::Failed: return "failed";
        case UpdateStage::Idle: break;
    }
    return "idle";
}

}  // namespace

Application::Application(MainPage page) : page_(page), keepInTaskbar_(loadKeepInTaskbar()) {}

Application::~Application() {
    *alive_ = false;
    progress_.reset();
    settings_.reset();
    main_.reset();
}

void Application::run() {
    if (page_ == MainPage::Ui) {
        main_ = std::make_unique<UiWindow>(*this);
    } else {
        main_ = std::make_unique<DiscordWindow>(*this);
    }
    main_->open();
    main_->restoreFrame();
    showTray();
    // The main window loads hidden, and the loading window covers the wait. It shows itself once its page is ready.
    showLoading();
    checkForUpdateOnStart();
    runEventLoop();
}

void Application::showMain() {
    if (main_) {
        main_->present();
    }
}

void Application::showTray() {
    trayShown_ = showTrayIcon(
        "Discord", [this] { main_->present(); },
        {{"Show Discord", [this] { main_->present(); }}, {"Quit", [this] { main_->close(); }}});
}

void Application::showLoading() {
    ++jobId_;
    loadingMain_ = true;
    progress_ = std::make_unique<ProgressWindow>(
        *this, Json{{"title", "Discord"}, {"heading", "Loading Discord"}, {"note", ""}, {"cancellable", false}});
    progress_->open();
    progress_->present();
}

void Application::mainReady() {
    if (loadingMain_) {
        loadingMain_ = false;
        dismissProgress();
    }
}

void Application::mainClosed() {
    stopEventLoop();
}

void Application::setKeepInTaskbar(bool keepInTaskbar) {
    keepInTaskbar_ = keepInTaskbar;
    saveKeepInTaskbar(keepInTaskbar);
    pushSettingsState();
}

void Application::openSettings() {
    if (!settings_) {
        settings_ = std::make_unique<SettingsWindow>(*this);
        settings_->open();
    }
    settings_->present();
}

Json Application::settingsState() const {
    return Json{
        {"keepInTaskbar", keepInTaskbar_},
        {"trayAvailable", trayShown_},
        {"update", Json{
                       {"stage", stageName(stage_)},
                       {"message", message_},
                       {"available", available_.has_value()},
                       {"busy", busy()},
                   }},
    };
}

bool Application::busy() const {
    return stage_ == UpdateStage::Checking || jobRunning_;
}

void Application::setStage(UpdateStage stage, const std::string& message) {
    stage_ = stage;
    message_ = message;
    pushSettingsState();
}

void Application::setAvailable(const UpdateInfo& update) {
    available_ = update;
    setStage(UpdateStage::Available, "Version r" + std::to_string(update.build) + " is available.");
    pushUpdateNotice();
}

void Application::pushUpdateNotice() {
    if (main_) {
        main_->setUpdateAvailable(updateAvailable());
    }
}

void Application::pushSettingsState() {
    if (settings_) {
        settings_->emit("state", settingsState());
    }
}

void Application::checkForUpdateOnStart() {
    auto alive = alive_;
    std::thread([this, alive] {
        const auto update = latestUpdate();
        if (!update) {
            return;
        }
        runOnUiThread([this, alive, update = *update] {
            if (*alive) {
                setAvailable(update);
            }
        });
    }).detach();
}

void Application::checkForUpdate() {
    if (busy()) {
        return;
    }
    setStage(UpdateStage::Checking, "Checking for an update...");
    auto alive = alive_;
    std::thread([this, alive] {
        std::optional<UpdateInfo> update;
        std::string error;
        try {
            update = fetchUpdate();
        } catch (const std::exception& failure) {
            error = failure.what();
        }
        runOnUiThread([this, alive, update, error] {
            if (!*alive) {
                return;
            }
            if (!error.empty()) {
                setStage(UpdateStage::Failed, error);
            } else if (update) {
                setAvailable(*update);
            } else {
                setStage(UpdateStage::Current, "You have the latest version (r" + std::to_string(kBuildNumber) + ").");
            }
        });
    }).detach();
}

void Application::updateNow() {
    if (!available_ || busy()) {
        return;
    }
    const UpdateInfo info = *available_;
    if (info.download.empty()) {
        launchUrl(info.url);
        return;
    }
    // Taken before the swap: once the new program is in place, the running file's path is the one that was moved aside.
    const std::filesystem::path current = currentExecutable();
    ProgressJob job;
    job.title = "Updating Discord Web View";
    job.heading = "Downloading r" + std::to_string(info.build);
    job.note = "The program restarts once it's updated.";
    job.cancellable = true;
    job.failure = "The update failed";
    job.work = [info, current](const ProgressReport& report, const std::atomic<bool>& cancel) {
        if (current.empty()) {
            throw std::runtime_error("The program's file couldn't be found.");
        }
        const auto staged = current.parent_path() / (".new-" + current.filename().string());
        // A cancelled job removes what it has downloaded, so nothing is left beside the program.
        const auto stopIfCancelled = [&cancel, &staged] {
            if (cancel.load()) {
                std::error_code ignored;
                std::filesystem::remove(staged, ignored);
                throw std::runtime_error(kCancelledMessage);
            }
        };
        report("Downloading the update...", std::nullopt);
        if (!downloadTo(info.download, staged, cancel)) {
            stopIfCancelled();
            throw std::runtime_error("The update couldn't be downloaded.");
        }
        stopIfCancelled();
        report("Checking the download...", 0.9);
        const auto digest = sha256OfFile(staged);
        if (!digest || *digest != lowercase(info.sha256)) {
            std::error_code ignored;
            std::filesystem::remove(staged, ignored);
            throw std::runtime_error("The download didn't match GitHub's checksum.");
        }
        stopIfCancelled();
        report("Installing the update...", std::nullopt);
        replaceExecutable(current, staged);
    };
    job.done = [this, current](const std::optional<std::string>& failure) {
        if (!failure) {
            restartAfterUpdate(current);
            return;
        }
        // A cancelled update leaves the program as it was, with the update still offered.
        if (*failure != kCancelledMessage) {
            setStage(UpdateStage::Failed, *failure);
        }
    };
    runWithProgress(std::move(job));
}

void Application::restartAfterUpdate(const std::filesystem::path& program) {
    restartProgram(program);
    if (main_) {
        main_->close();
    }
}

void Application::runWithProgress(ProgressJob job) {
    const std::uint64_t id = ++jobId_;
    loadingMain_ = false;
    cancel_ = std::make_shared<std::atomic<bool>>(false);
    progress_ = std::make_unique<ProgressWindow>(
        *this, Json{{"title", job.title}, {"heading", job.heading}, {"note", job.note}, {"cancellable", job.cancellable}});
    progress_->open();
    progress_->present();
    jobRunning_ = true;
    pushSettingsState();

    auto cancel = cancel_;
    auto alive = alive_;
    std::thread([this, id, alive, cancel, job = std::move(job)]() mutable {
        // Reports reach the progress window on the UI thread, and only while it's the window of this job.
        ProgressReport report = [this, id, alive](const std::string& stage, std::optional<double> fraction) {
            runOnUiThread([this, id, alive, stage, fraction] {
                if (*alive && id == jobId_ && progress_) {
                    progress_->update(stage, fraction);
                }
            });
        };
        std::optional<std::string> failure;
        try {
            job.work(report, *cancel);
        } catch (const std::exception& error) {
            failure = error.what();
        }
        runOnUiThread([this, id, alive, job, failure] {
            if (*alive) {
                finishJob(id, job, failure);
            }
        });
    }).detach();
}

void Application::finishJob(std::uint64_t id, const ProgressJob& job, const std::optional<std::string>& failure) {
    if (id != jobId_) {
        return;
    }
    jobRunning_ = false;
    const bool cancelled = failure && *failure == kCancelledMessage;
    if (progress_) {
        if (failure && !cancelled) {
            // A failure stays on screen until the user closes the window.
            progress_->failed(job.failure + ": " + *failure);
        } else if (!failure && !job.finished.empty()) {
            progress_->finished(job.finished);
        } else {
            dismissProgress();
        }
    }
    if (job.done) {
        job.done(failure);
    }
    pushSettingsState();
}

void Application::cancelProgress() {
    if (cancel_) {
        *cancel_ = true;
    }
}

void Application::dismissProgress() {
    // Closing a running job cancels it, and the window goes once the job has stopped.
    if (jobRunning_ && cancel_) {
        *cancel_ = true;
    }
    if (!progress_) {
        return;
    }
    // The window is removed on a later turn of the event loop, since it may be the one calling.
    const std::uint64_t id = jobId_;
    auto alive = alive_;
    runOnUiThread([this, alive, id] {
        if (*alive && id == jobId_) {
            progress_.reset();
        }
    });
}

