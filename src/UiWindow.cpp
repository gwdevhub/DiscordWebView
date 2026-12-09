#include "UiWindow.h"

#include <cstddef>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <functional>
#include <stdexcept>
#include <thread>

#include "Account.h"
#include "AppBadge.h"
#include "DiscordApi.h"
#include "LinkPreview.h"
#include "Members.h"
#include "GatewayClient.h"
#include "Host.h"
#include "OwnerOnlyFile.h"
#include "UiPage.h"

#ifndef DW_BUILD_NUMBER
#define DW_BUILD_NUMBER 0
#endif

namespace {

// The store's file in the settings folder, created owner-only. Where that can't be done yet (Windows, until its owner-only file is
// written), the store is kept in memory for this run, so no message content is left on disk where others can read it.
std::string storePath() {
    const auto file = settingsFolder() / "store.sqlite";
    return createOwnerOnly(file) ? file.string() : std::string(":memory:");
}

using AliveFlag = std::shared_ptr<std::atomic<bool>>;

constexpr const char* kTitle = "Discord";
// The data calls answer with these until the account is connected, and the page shows them.
constexpr const char* kNotConnected = "Connect an account to see Discord here.";

// With DW_EVENT_LOG set in the environment, each gateway event's type and time are appended to a file in the settings folder. Nothing else
// about an event is written, so the file shows which event types arrive without holding any messages.
void logGatewayEvent(const std::string& type, const std::string& detail = std::string()) {
    if (!std::getenv("DW_EVENT_LOG")) return;
    std::ofstream out(settingsFolder() / "gateway-events.log", std::ios::app);
    out << std::time(nullptr) << ' ' << type << (detail.empty() ? "" : " " + detail) << '\n';
}

std::filesystem::path accountFile() {
    return settingsFolder() / "account.json";
}

// The first argument of a call, or empty when it isn't a string.
// How many messages the page holds at once, and how many it asks for at a time from the store or from Discord.
constexpr std::size_t kWindowSize = 150;
constexpr std::size_t kPageSize = 50;
// The most matches a search returns, newest first.
constexpr std::size_t kSearchLimit = 50;

std::string textArgument(const Json& args) {
    return args.is_array() && !args.empty() && args[0].is_string() ? args[0].get<std::string>() : std::string();
}

// Runs a task on the window's thread, unless the window has closed before it gets there.
void deliver(const AliveFlag& alive, std::function<void()> task) {
    runOnUiThread([alive, task = std::move(task)] {
        if (alive->load()) task();
    });
}

// Asks Discord for a path, with the saved code, on a thread of its own: the request and the parsing of its answer both happen there, so
// the window keeps drawing. The parsed answer goes back to the page on the window's thread. `commit` is the only part that runs there, for
// work that must touch the store, which is used from the window's thread alone.
// The request itself is `request`: a GET or a POST, given the saved code.
void askWith(const Reply& reply, const AliveFlag& alive, std::function<ApiResult(const std::string& token)> request,
             std::function<Json(const Json&)> parse, std::function<void(const Json&)> commit) {
    const auto token = account::loadToken(accountFile());
    if (!token) {
        reply.error(kNotConnected);
        return;
    }
    std::thread([reply, alive, request = std::move(request), parse = std::move(parse), commit = std::move(commit), token = *token] {
        const ApiResult result = request(token);
        Json parsed;
        bool ok = result.ok;
        std::string error = result.error;
        if (ok) {
            try {
                parsed = parse(result.body);
            } catch (const std::exception&) {
                ok = false;
                error = "Discord's reply couldn't be read.";
            }
        }
        deliver(alive, [reply, ok, error, parsed, commit] {
            if (!ok) {
                reply.error(error);
                return;
            }
            if (commit) commit(parsed);
            reply.result(parsed);
        });
    }).detach();
}

void askDiscord(const Reply& reply, const AliveFlag& alive, const std::string& path, std::function<Json(const Json&)> parse,
                std::function<void(const Json&)> commit = nullptr) {
    askWith(reply, alive, [path](const std::string& token) { return httpGet(discord::apiUrl(path), token); }, std::move(parse),
            std::move(commit));
}

// A PUT or DELETE with no body, for a reaction. The answer is nothing: the change comes back on the gateway, which updates the message.
void sendDiscord(const Reply& reply, const AliveFlag& alive, const std::string& method, const std::string& path) {
    askWith(reply, alive, [method, path](const std::string& token) { return httpSend(method, discord::apiUrl(path), token); },
            [](const Json&) { return Json(nullptr); }, nullptr);
}

void postDiscord(const Reply& reply, const AliveFlag& alive, const std::string& path, const std::string& body,
                 std::function<Json(const Json&)> parse) {
    askWith(reply, alive, [path, body](const std::string& token) { return httpPost(discord::apiUrl(path), token, body); }, std::move(parse),
            nullptr);
}

void patchDiscord(const Reply& reply, const AliveFlag& alive, const std::string& path, const std::string& body,
                  std::function<Json(const Json&)> parse) {
    askWith(reply, alive, [path, body](const std::string& token) { return httpPatch(discord::apiUrl(path), token, body); }, std::move(parse),
            nullptr);
}

// A multipart POST with the message's files, on a thread of its own. The answer is the sent message, as for a plain message.
void uploadDiscord(const Reply& reply, const AliveFlag& alive, const std::string& path, const std::string& payload,
                   std::shared_ptr<const std::vector<UploadFile>> files, std::function<Json(const Json&)> parse) {
    askWith(reply, alive, [path, payload, files](const std::string& token) { return httpUpload(discord::apiUrl(path), token, payload, *files); },
            std::move(parse), nullptr);
}

// The one message a request for a message answers with, drawn the same way as the rest of the channel.
Json messageFromResponse(const Json& response) {
    const Json list = discord::messages(Json::array({response}));
    if (list.empty()) throw std::runtime_error("The message couldn't be read.");
    return list[0];
}

// Sends the read position of a channel to Discord, on a thread of its own. Nothing is sent back to the page: if the send fails, the page
// still shows the channel as read, and the position is sent again the next time something new arrives and the channel is opened.
void sendReadPosition(const std::string& channel, const std::string& message) {
    const auto token = account::loadToken(accountFile());
    if (!token) return;
    std::thread([channel, message, token = *token] {
        httpPost(discord::apiUrl("/channels/" + channel + "/messages/" + message + "/ack"), token, R"({"token":null})");
    }).detach();
}

// What the page may know about the account: whether one is connected, and a hint of its token. Never the token itself.
Json accountState() {
    const auto token = account::loadToken(accountFile());
    if (!token) {
        return Json{{"connected", false}, {"hint", ""}};
    }
    return Json{{"connected", true}, {"hint", account::tokenHint(*token)}};
}

}  // namespace

#ifdef _DEBUG
// The port of the page's debug endpoint, from DW_DEBUG_PORT. Unset, or not a port number, leaves the endpoint off.
std::uint16_t debugPortFromEnvironment() {
    const char* value = std::getenv("DW_DEBUG_PORT");
    if (value == nullptr || *value == '\0') return 0;
    const long port = std::strtol(value, nullptr, 10);
    return port > 0 && port < 65536 ? static_cast<std::uint16_t>(port) : 0;
}
#endif  // _DEBUG

UiWindow::UiWindow(Application& app) : MainWindow(app, WindowOptions{
                                                    .title = kTitle,
                                                    .width = 1280,
                                                    .height = 800,
                                                    .minWidth = 480,
                                                    .minHeight = 360,
                                                    // The library draws the resize strips along the edges, so the page doesn't.
                                                    .resizeEdges = true,
                                                    // The page is opaque, so there is nothing to see through.
                                                    .transparent = false,
                                                    .hardwareAcceleration = HardwareAcceleration::Never,
                                                    // The page's disk cache, kept under its limit and trimmed when the program starts.
                                                    .webCacheFolder = webCacheFolder(),
                                                    .webCacheLimit = kWebCacheLimit,
#ifdef _DEBUG
                                                    .debugPort = debugPortFromEnvironment(),
#endif  // _DEBUG
                                                }), store_(storePath()), unread_(store_) {
    auto& methods = handler();
    // The build number is what the update check compares, so the page can show the same version as the program.
    methods.on("version", [](WebViewWindow&, const Json&, const Reply& reply) {
        reply.result(std::to_string(DW_BUILD_NUMBER));
    });
    methods.on("accountState", [](WebViewWindow&, const Json&, const Reply& reply) {
        reply.result(accountState());
    });
    // The code is what the user pasted in. It is checked and stored here, and only the hint goes back to the page.
    methods.on("connectAccount", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string token = textArgument(args);
        if (!account::validToken(token)) {
            reply.error("That doesn't look like the code. Copy it again, with nothing before or after it.");
            return;
        }
        if (!account::saveToken(accountFile(), token)) {
            reply.error("The token couldn't be saved in your settings folder.");
            return;
        }
        // What the store holds belongs to the previous account, if there was one, so it is emptied before the new account's messages come in.
        store_.clear();
        startLive();
        reply.result(accountState());
    });
    methods.on("disconnectAccount", [this](WebViewWindow&, const Json&, const Reply& reply) {
        stopLive(false);
        account::removeToken(accountFile());
        store_.clear();
        reply.result(accountState());
    });
    // The page opened a channel. If it had something new, the read position is sent to Discord, on its own thread.
    methods.on("markRead", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string channel = textArgument(args);
        if (!discord::isSnowflake(channel)) {
            reply.error("That channel isn't valid.");
            return;
        }
        const auto sent = unread_.markRead(channel);
        publishUnread();
        if (sent) sendReadPosition(channel, *sent);
        reply.result(Json(nullptr));
    });
    // Sends a message as the user. The page gives the channel, the text and, for a reply, the message it answers. The answer is the
    // sent message, drawn the same way as the rest of the channel.
    // Searches the messages kept on this computer, newest first. A second argument limits the search to one channel. Only the text of a
    // message counts. Messages Discord hasn't sent to this program yet aren't searched.
    methods.on("searchMessages", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.empty() || !args[0].is_string()) {
            reply.error("Type something to search for.");
            return;
        }
        std::string query = args[0].get<std::string>();
        const auto notBlank = query.find_first_not_of(" \t\r\n");
        query = notBlank == std::string::npos ? std::string() : query.substr(notBlank, query.find_last_not_of(" \t\r\n") - notBlank + 1);
        if (query.empty()) {
            reply.error("Type something to search for.");
            return;
        }
        if (query.size() > 200) {
            reply.error("That search is too long.");
            return;
        }
        std::string channel;
        if (args.size() > 1 && args[1].is_string()) {
            channel = args[1].get<std::string>();
            if (!channel.empty() && !discord::isSnowflake(channel)) {
                reply.error("That channel isn't valid.");
                return;
            }
        }
        reply.result(store_.search(query, channel, kSearchLimit));
    });
    methods.on("sendMessage", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.size() < 2 || !args[0].is_string() || !args[1].is_string()) {
            reply.error("That message isn't valid.");
            return;
        }
        const std::string channel = args[0].get<std::string>();
        const std::string content = args[1].get<std::string>();
        const std::string replyTo = args.size() > 2 && args[2].is_string() ? args[2].get<std::string>() : std::string();
        if (!discord::isSnowflake(channel) || (!replyTo.empty() && !discord::isSnowflake(replyTo))) {
            reply.error("That message isn't valid.");
            return;
        }
        if (!discord::validMessageText(content)) {
            reply.error("A message needs text, up to 2000 characters.");
            return;
        }
        postDiscord(reply, alive_, "/channels/" + channel + "/messages", discord::newMessageBody(content, replyTo), messageFromResponse);
    });
    // Sends a message with files. The page gives the channel, the text (empty when there is only a file), the message it answers or null,
    // and the files, each with its name, its type and its bytes in base64.
    methods.on("sendMessageWithFiles", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const auto invalid = [&reply] { reply.error("That message isn't valid."); };
        if (!args.is_array() || args.size() < 4 || !args[0].is_string() || !args[1].is_string() || !args[3].is_array()) {
            invalid();
            return;
        }
        const std::string channel = args[0].get<std::string>();
        const std::string replyTo = args[2].is_string() ? args[2].get<std::string>() : std::string();
        if (!discord::isSnowflake(channel) || (!replyTo.empty() && !discord::isSnowflake(replyTo))) {
            invalid();
            return;
        }
        // Whitespace alone is no text, so a file can be sent without any.
        const std::string text = args[1].get<std::string>().find_first_not_of(" \t\r\n") == std::string::npos ? std::string() : args[1].get<std::string>();
        if (!text.empty() && !discord::validMessageText(text)) {
            reply.error("A message needs text, up to 2000 characters.");
            return;
        }
        if (args[3].empty() || args[3].size() > discord::kMaxUploadFiles) {
            reply.error("Discord takes up to " + std::to_string(discord::kMaxUploadFiles) + " files with a message.");
            return;
        }
        auto files = std::make_shared<std::vector<UploadFile>>();
        std::vector<std::string> names;
        std::size_t total = 0;
        for (const Json& item : args[3]) {
            if (!item.is_object() || !item.contains("name") || !item["name"].is_string() || !item.contains("type") || !item["type"].is_string() ||
                !item.contains("data") || !item["data"].is_string()) {
                invalid();
                return;
            }
            UploadFile file;
            file.name = discord::safeFileName(item["name"].get<std::string>());
            file.contentType = discord::safeContentType(item["type"].get<std::string>());
            if (!discord::decodeBase64(item["data"].get<std::string>(), file.data) || file.data.empty()) {
                reply.error("A file couldn't be read.");
                return;
            }
            total += file.data.size();
            names.push_back(file.name);
            files->push_back(std::move(file));
        }
        if (!discord::validUpload(files->size(), total)) {
            reply.error("Discord takes files of up to " + std::to_string(discord::kMaxUploadBytes / (1024 * 1024)) + " MB in all with a message.");
            return;
        }
        uploadDiscord(reply, alive_, "/channels/" + channel + "/messages", discord::uploadPayload(text, replyTo, names), files, messageFromResponse);
    });
    // The start of a file attached to a message, as text, for a preview. Files that aren't text are refused.
    methods.on("previewFile", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.empty() || !args[0].is_string() || !discord::isAttachmentUrl(args[0].get<std::string>())) {
            reply.error("That file can't be previewed.");
            return;
        }
        const std::string url = args[0].get<std::string>();
        std::thread([reply, alive = alive_, url] {
            const Preview preview = httpPreview(url, discord::kPreviewBytes);
            bool ok = preview.ok;
            std::string error = preview.error;
            // A file cut at the limit may end in the middle of a character: that part is left out before the check.
            const std::string text = preview.truncated ? discord::completeCharacters(preview.bytes) : preview.bytes;
            if (ok && !discord::isTextBytes(text)) {
                ok = false;
                error = "This file isn't text, so it can't be previewed.";
            }
            const Json result = Json{{"text", text}, {"truncated", preview.truncated}};
            deliver(alive, [reply, ok, error, result] {
                if (!ok) {
                    reply.error(error);
                    return;
                }
                reply.result(result);
            });
        }).detach();
    });
    // The card of a web link, from the start of its page: its title, description, picture and site. Only public addresses are read.
    methods.on("linkPreview", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.empty() || !args[0].is_string() || !isPublicHttpUrl(args[0].get<std::string>())) {
            reply.error("That link can't be previewed.");
            return;
        }
        const std::string url = args[0].get<std::string>();
        std::thread([reply, alive = alive_, url] {
            const Preview page = httpPreview(url, kLinkPreviewBytes, true);
            const LinkCard card = page.ok ? parseLinkCard(page.bytes) : LinkCard{};
            const bool any = !card.title.empty() || !card.description.empty() || !card.image.empty();
            const bool ok = page.ok && any;
            const std::string error = !page.ok ? page.error : "There's no preview for this link.";
            const Json result = Json{{"title", card.title}, {"description", card.description}, {"image", card.image}, {"site", card.site}};
            deliver(alive, [reply, ok, error, result] {
                if (!ok) {
                    reply.error(error);
                    return;
                }
                reply.result(result);
            });
        }).detach();
    });
    // Changes the text of one of the user's messages. The answer is the changed message.
    methods.on("editMessage", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.size() < 3 || !args[0].is_string() || !args[1].is_string() || !args[2].is_string()) {
            reply.error("That message isn't valid.");
            return;
        }
        const std::string channel = args[0].get<std::string>();
        const std::string message = args[1].get<std::string>();
        const std::string content = args[2].get<std::string>();
        if (!discord::isSnowflake(channel) || !discord::isSnowflake(message)) {
            reply.error("That message isn't valid.");
            return;
        }
        if (!discord::validMessageText(content)) {
            reply.error("A message needs text, up to 2000 characters.");
            return;
        }
        patchDiscord(reply, alive_, discord::messagePath(channel, message), discord::editMessageBody(content), messageFromResponse);
    });
    // Deletes a message. The answer is nothing: the page takes the message out once Discord has removed it.
    methods.on("deleteMessage", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.size() < 2 || !args[0].is_string() || !args[1].is_string()) {
            reply.error("That message isn't valid.");
            return;
        }
        const std::string channel = args[0].get<std::string>();
        const std::string message = args[1].get<std::string>();
        if (!discord::isSnowflake(channel) || !discord::isSnowflake(message)) {
            reply.error("That message isn't valid.");
            return;
        }
        sendDiscord(reply, alive_, "DELETE", discord::messagePath(channel, message));
    });
    // Adds or removes the user's reaction on a message. Only unicode emoji: a custom emoji can't be named from the page.
    methods.on("reaction", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        if (!args.is_array() || args.size() < 4 || !args[0].is_string() || !args[1].is_string() || !args[2].is_string() || !args[3].is_boolean()) {
            reply.error("That reaction isn't valid.");
            return;
        }
        const std::string channel = args[0].get<std::string>();
        const std::string message = args[1].get<std::string>();
        const std::string emoji = args[2].get<std::string>();
        if (!discord::isSnowflake(channel) || !discord::isSnowflake(message) || !discord::validReactionEmoji(emoji)) {
            reply.error("That reaction isn't valid.");
            return;
        }
        sendDiscord(reply, alive_, args[3].get<bool>() ? "PUT" : "DELETE", discord::reactionPath(channel, message, emoji));
    });
    // The pinned messages of a channel, oldest first, drawn like the channel's own messages.
    methods.on("pins", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string channel = textArgument(args);
        if (!discord::isSnowflake(channel)) {
            reply.error("That channel isn't valid.");
            return;
        }
        askDiscord(reply, alive_, "/channels/" + channel + "/pins", discord::messages);
    });
    // The active threads of a server, as channels: the page lists them and opens one like any channel. They come from the gateway, which
    // sends them with the server and as they change, so nothing is asked of Discord.
    // The member list of a channel, from the first row to the given one. The first request for those rows goes to the gateway; the page
    // is told when the list changes.
    methods.on("memberList", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string guild = args.is_array() && args.size() > 0 && args[0].is_string() ? args[0].get<std::string>() : std::string();
        const std::string channel = args.is_array() && args.size() > 1 && args[1].is_string() ? args[1].get<std::string>() : std::string();
        const int end = args.is_array() && args.size() > 2 && args[2].is_number_integer() ? args[2].get<int>() : 99;
        if (!discord::isSnowflake(guild) || !discord::isSnowflake(channel) || end < 0 || end > 999) {
            reply.error("That member list isn't valid.");
            return;
        }
        const auto asked = memberRange_.find(channel);
        const bool needed = asked == memberRange_.end() || asked->second < end;
        const bool sent = gateway_ && needed;
        if (sent) {
            gateway_->send(discord::members::request(guild, channel, 0, end).dump());
            memberRange_[channel] = end;
            // The reply names its list, and the first reply after this request is the one for this channel. Until the channel is bound,
            // it waits in its server's queue.
            auto& waiting = awaitingList_[guild];
            if (listByChannel_.find(channel) == listByChannel_.end() && std::find(waiting.begin(), waiting.end(), channel) == waiting.end()) {
                waiting.push_back(channel);
            }
        }
        logGatewayEvent("MEMBER_LIST_REQUEST", "guild=" + guild + " channel=" + channel + " end=" + std::to_string(end) +
                                                   " gateway=" + (gateway_ ? "yes" : "no") + " sent=" + (sent ? "yes" : "no"));
        const auto bound = listByChannel_.find(channel);
        const auto found = bound == listByChannel_.end() ? memberLists_.end() : memberLists_.find(bound->second);
        const auto roles = roles_.find(guild);
        reply.result(found == memberLists_.end() ? Json{{"groups", Json::array()}, {"members", Json::array()}}
                                                 : found->second.snapshot(roles == roles_.end() ? discord::members::Roles{} : roles->second));
    });
    methods.on("threads", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string guild = textArgument(args);
        if (!discord::isSnowflake(guild)) {
            reply.error("That server isn't valid.");
            return;
        }
        const auto found = threads_.find(guild);
        reply.result(found == threads_.end() ? Json::array() : found->second);
    });
    // The server order from the last connection, so the servers can be shown in it before this one's order arrives.
    methods.on("cachedLayout", [this](WebViewWindow&, const Json&, const Reply& reply) {
        const auto saved = store_.get("layout", "folders");
        reply.result(saved ? *saved : Json::array());
    });
    methods.on("directMessages", [this](WebViewWindow&, const Json&, const Reply& reply) {
        askDiscord(reply, alive_, "/users/@me/channels", discord::directMessages);
    });
    methods.on("me", [this](WebViewWindow&, const Json&, const Reply& reply) {
        askDiscord(reply, alive_, "/users/@me", discord::me);
    });
    methods.on("guilds", [this](WebViewWindow&, const Json&, const Reply& reply) {
        askDiscord(reply, alive_, "/users/@me/guilds", discord::guilds);
    });
    // The page sends Discord's ids as text. Anything else is refused before it becomes part of an address.
    methods.on("channels", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string guild = textArgument(args);
        if (!discord::isSnowflake(guild)) {
            reply.error("That server isn't valid.");
            return;
        }
        askDiscord(reply, alive_, "/guilds/" + guild + "/channels", discord::channels);
    });
    methods.on("messages", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string channel = textArgument(args);
        if (!discord::isSnowflake(channel)) {
            reply.error("That channel isn't valid.");
            return;
        }
        // An optional second argument asks for the messages before one message, so the page can load older ones in pages. A page of the
        // newest messages also replaces what the cache holds for the channel; an older page only adds to it.
        std::string url = "/channels/" + channel + "/messages?limit=50";
        bool latest = true;
        if (args.is_array() && args.size() > 1 && args[1].is_string()) {
            const std::string before = args[1].get<std::string>();
            if (!discord::isSnowflake(before)) {
                reply.error("That message isn't valid.");
                return;
            }
            url += "&before=" + before;
            latest = false;
        }
        askDiscord(reply, alive_, url, discord::messages, [this, channel, latest](const Json& mapped) {
            if (latest) {
                store_.storeLatest(channel, mapped);
            } else {
                store_.storeOlder(channel, mapped);
            }
        });
    });
    // The newest messages the store holds for a channel, for the page to show at once. The page then asks Discord for the newest messages.
    methods.on("cachedMessages", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string channel = textArgument(args);
        if (!discord::isSnowflake(channel)) {
            reply.error("That channel isn't valid.");
            return;
        }
        reply.result(store_.before(channel, std::string(), kWindowSize));
    });
    // A page of messages the store holds, before or after one message, so the page can move through its window without asking Discord.
    // Arguments: channel, the message to start from, and "before" or "after".
    methods.on("storedMessages", [this](WebViewWindow&, const Json& args, const Reply& reply) {
        const std::string channel = textArgument(args);
        const std::string anchor = args.is_array() && args.size() > 1 && args[1].is_string() ? args[1].get<std::string>() : std::string();
        const std::string direction = args.is_array() && args.size() > 2 && args[2].is_string() ? args[2].get<std::string>() : std::string();
        if (!discord::isSnowflake(channel) || !discord::isSnowflake(anchor)) {
            reply.error("That message isn't valid.");
            return;
        }
        if (direction == "before") {
            reply.result(store_.before(channel, anchor, kPageSize));
        } else if (direction == "after") {
            reply.result(store_.after(channel, anchor, kPageSize));
        } else {
            reply.error("That direction isn't valid.");
        }
    });

    startLive();
}

UiWindow::~UiWindow() {
    // Waits for the connection thread, so nothing from it runs after the window is gone.
    alive_->store(false);
    stopLive(true);
    setAppBadge(0);
}

// Sends the unread state to the page, and shows the mentions waiting on the launcher icon.
void UiWindow::publishUnread() {
    const Json snapshot = unread_.snapshot(std::time(nullptr));
    emit("unread", snapshot);
    int mentions = 0;
    for (const Json& channel : snapshot["channels"]) mentions += channel.value("mentions", 0);
    setAppBadge(mentions);
}

std::string UiWindow::html() const {
    return uiPageHtml();
}

std::string UiWindow::title() const {
    return kTitle;
}

void UiWindow::setUpdateAvailable(bool available) {
    emit("update", Json{{"available", available}});
}

void UiWindow::startLive() {
    stopLive(false);
    const auto token = account::loadToken(accountFile());
    if (!token) return;

    liveAlive_ = std::make_shared<std::atomic<bool>>(true);
    const AliveFlag alive = liveAlive_;
    GatewayClient::Callbacks callbacks;
    callbacks.dispatch = [this, alive](const std::string& type, const Json& data) {
        deliver(alive, [this, type, data] { gatewayEvent(type, data); });
    };
    callbacks.state = [this, alive](const std::string& state) {
        deliver(alive, [this, state] { emit("gateway", Json{{"state", state}}); });
    };
    gateway_ = std::make_unique<GatewayClient>(*token, std::move(callbacks));
    gateway_->start();
}

void UiWindow::stopLive(bool wait) {
    if (liveAlive_) liveAlive_->store(false);
    liveAlive_.reset();
    if (!gateway_) return;
    if (wait) {
        gateway_.reset();
        return;
    }
    // Stopping waits for the connection thread, which can take a moment, so that wait happens on a thread of its own.
    std::thread([client = std::shared_ptr<GatewayClient>(std::move(gateway_))]() mutable { client.reset(); }).detach();
}

void UiWindow::applyThreadEvent(const std::string& type, const Json& data) {
    const std::string guild = data.value("guild_id", std::string());
    if (!discord::isSnowflake(guild)) return;
    Json current = threads_.count(guild) ? threads_[guild] : Json::array();
    // A thread is shown while it is active: an archived one leaves the list, as Discord's client does.
    auto apply = [&current](const Json& thread) {
        if (!thread.is_object() || !discord::isSnowflake(thread.value("id", std::string()))) return;
        if (discord::threadArchived(thread)) {
            current = discord::removeThread(current, thread.value("id", std::string()));
        } else {
            current = discord::upsertThread(current, discord::threads(Json::array({thread}))[0]);
        }
    };
    if (type == "THREAD_DELETE") {
        current = discord::removeThread(current, data.value("id", std::string()));
    } else if (type == "THREAD_LIST_SYNC") {
        if (data.contains("threads") && data["threads"].is_array()) {
            for (const Json& thread : data["threads"]) apply(thread);
        }
    } else {
        apply(data);
    }
    threads_[guild] = current;
    emit("threadsChanged", Json{{"guildId", guild}});
}

void UiWindow::gatewayEvent(const std::string& type, const Json& data) {
    if (!data.is_object()) return;
    logGatewayEvent(type);
    if (type == "READY") {
        const auto user = data.find("user");
        if (user != data.end() && user->is_object() && discord::isSnowflake(user->value("id", std::string()))) {
            selfId_ = user->value("id", std::string());
        }
        // The member lists the page has asked for are gone with the old connection, so they are asked for again.
        memberRange_.clear();
        awaitingList_.clear();
        // Events sent while the connection was down may be lost, so the cache can't be trusted as complete until each channel is fetched.
        // READY's writes are committed together, as each one on its own waits for a disk sync.
        store_.batch([&] {
            store_.markAllIncomplete();
            // Each server in READY carries its active threads, as GUILD_CREATE does for a server that arrives later.
            if (data.contains("guilds") && data["guilds"].is_array()) {
                for (const Json& guild : data["guilds"]) {
                    const std::string guildId = guild.value("id", std::string());
                    if (discord::isSnowflake(guildId)) roles_[guildId] = discord::members::roles(guild);
                    if (discord::isSnowflake(guildId) && guild.contains("threads")) {
                        threads_[guildId] = discord::threads(guild["threads"]);
                        logGatewayEvent("READY_THREADS", "guild=" + guildId + " threads=" + std::to_string(threads_[guildId].size()));
                    }
                }
            }
            // The user's server order and folders arrive once, when the connection is ready. The page builds its server list from them.
            // It is kept, so the next start shows the servers in this order before the connection is ready.
                const Json layout = discord::guildLayout(data);
                store_.put("layout", "folders", "", 0, layout);
                emit("guildLayout", Json{{"folders", layout}});
                unread_.loadReady(data);
        });
        publishUnread();
        return;
    }
    // The active threads of a server come with the server, and change with each thread.
    if (type == "GUILD_MEMBER_LIST_UPDATE") {
        const std::string list = data.value("id", std::string());
        const std::string guild = data.value("guild_id", std::string());
        std::string kinds;
        bool synced = false;
        if (data.contains("ops") && data["ops"].is_array()) {
            for (const Json& op : data["ops"]) {
                const std::string kind = op.value("op", std::string("?"));
                synced = synced || kind == "SYNC";
                kinds += (kinds.empty() ? "" : ",") + kind;
            }
        }
        // The group rows that come with the update, with their counts: ids and numbers only.
        std::string groups;
        if (data.contains("ops") && data["ops"].is_array()) {
            for (const Json& op : data["ops"]) {
                const Json items = op.contains("items") && op["items"].is_array() ? op["items"] : Json::array();
                for (const Json& item : items) {
                    if (!item.contains("group") || !item["group"].is_object()) continue;
                    const Json& group = item["group"];
                    groups += (groups.empty() ? "" : ",") + group.value("id", std::string("?")) + ":" +
                              (group.contains("count") ? std::to_string(group.value("count", 0)) : std::string("none"));
                }
            }
        }
        logGatewayEvent("MEMBER_LIST_UPDATE", "list=" + list + " guild=" + guild + " ops=" + kinds + " groups=" + groups);
        if (list.empty()) return;
        // A SYNC answers the oldest request still waiting in its server, so that channel is bound to this list.
        auto waiting = awaitingList_.find(guild);
        if (synced && waiting != awaitingList_.end() && !waiting->second.empty()) {
            listByChannel_[waiting->second.front()] = list;
            waiting->second.erase(waiting->second.begin());
        }
        const auto roles = roles_.find(guild);
        const discord::members::Roles known = roles == roles_.end() ? discord::members::Roles{} : roles->second;
        if (!memberLists_[list].apply(data, known)) return;
        // Tell the page about every channel showing this list.
        for (const auto& [channel, bound] : listByChannel_) {
            if (bound == list) emit("membersChanged", Json{{"channelId", channel}});
        }
        return;
    }
    if (type == "GUILD_CREATE") {
        const std::string guild = data.value("id", std::string());
        if (discord::isSnowflake(guild)) {
            roles_[guild] = discord::members::roles(data);
            threads_[guild] = discord::threads(data.contains("threads") ? data["threads"] : Json::array());
            logGatewayEvent("GUILD_CREATE", "guild=" + guild + " threads=" + std::to_string(threads_[guild].size()) +
                                                " keys_with_threads=" + std::string(data.contains("threads") ? "yes" : "no"));
            emit("threadsChanged", Json{{"guildId", guild}});
        }
    } else if (type == "THREAD_CREATE" || type == "THREAD_UPDATE" || type == "THREAD_DELETE" || type == "THREAD_LIST_SYNC") {
        applyThreadEvent(type, data);
        return;
    }
    // A server or a conversation was created, changed or deleted: the page fetches its list again. Its channels are sent with the server.
    if (type.rfind("GUILD_", 0) == 0) {
        emit("listChanged", Json{{"kind", "guilds"}});
        return;
    }
    if (type.rfind("CHANNEL_", 0) == 0) {
        // The store's copy of the channel follows Discord, so unread markers and permission checks use the current channel.
        const auto guild = data.find("guild_id");
        const std::string guildId = guild != data.end() && guild->is_string() && discord::isSnowflake(guild->get<std::string>()) ? guild->get<std::string>() : std::string();
        if (type == "CHANNEL_DELETE") {
            unread_.channelDeleted(data.value("id", std::string()));
            publishUnread();
        } else if (type == "CHANNEL_CREATE" || type == "CHANNEL_UPDATE") {
            unread_.channelChanged(data, guildId);
            publishUnread();
        }
        if (!guildId.empty()) {
            emit("listChanged", Json{{"kind", "channels"}, {"guildId", guildId}});
        } else {
            emit("listChanged", Json{{"kind", "directMessages"}});
        }
        return;
    }
    if (type == "USER_GUILD_SETTINGS_UPDATE") {
        // A server's or a channel's mute changed.
        unread_.applySettings(data);
        publishUnread();
        return;
    }
    const auto channelField = data.find("channel_id");
    const std::string channel = channelField != data.end() && channelField->is_string() ? channelField->get<std::string>() : std::string();
    if (!discord::isSnowflake(channel)) return;

    if (type.rfind("MESSAGE_REACTION_", 0) == 0) {
        // A reaction was added, taken away, or cleared. The page and the store apply the same change.
        const Json change = discord::reactionChange(type, data, selfId_);
        const std::string message = data.value("message_id", std::string());
        if (change.is_null() || !discord::isSnowflake(message)) return;
        store_.applyReaction(channel, message, change);
        emit("reaction", Json{{"channelId", channel}, {"messageId", message}, {"change", change}});
        return;
    }
    if (type == "MESSAGE_CREATE" || type == "MESSAGE_UPDATE") {
        // An update without its author is a partial change, such as a link preview. The page keeps what it already has.
        if (type == "MESSAGE_UPDATE" && !data.contains("author")) return;
        if (type == "MESSAGE_CREATE") {
            unread_.messageCreated(data);
            publishUnread();
        }
        const Json mapped = discord::messages(Json::array({data}));
        if (mapped.empty()) return;
        if (type == "MESSAGE_CREATE") {
            store_.appendLive(channel, mapped[0]);
        } else {
            store_.updateExisting(channel, mapped[0]);
        }
        emit("message", Json{{"op", type == "MESSAGE_CREATE" ? "create" : "update"}, {"channelId", channel}, {"message", mapped[0]}});
    } else if (type == "MESSAGE_DELETE") {
        const auto id = data.find("id");
        if (id == data.end() || !id->is_string() || !discord::isSnowflake(id->get<std::string>())) return;
        store_.removeMessage(channel, id->get<std::string>());
        emit("message", Json{{"op", "delete"}, {"channelId", channel}, {"id", id->get<std::string>()}});
    }
}
