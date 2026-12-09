// The requests on Linux, through the system's curl program. The code and the request settings go to curl on its stdin, as config lines,
// so the code doesn't show in the process list.
#include "Http.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>

#include "DiscordApi.h"

namespace {

// Reads everything from a file descriptor until it closes.
std::string readAll(int fd) {
    std::string out;
    char buffer[4096];
    for (;;) {
        const ssize_t got = ::read(fd, buffer, sizeof(buffer));
        if (got <= 0) break;
        out.append(buffer, static_cast<std::size_t>(got));
    }
    return out;
}

void writeAll(int fd, const std::string& text) {
    std::size_t done = 0;
    while (done < text.size()) {
        const ssize_t wrote = ::write(fd, text.data() + done, text.size() - done);
        if (wrote <= 0) break;
        done += static_cast<std::size_t>(wrote);
    }
}

// A value for a quoted config line: backslashes and quotes are escaped.
std::string quoted(const std::string& value) {
    std::string out;
    for (const char c : value) {
        if (c == '"' || c == '\\') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

// Runs one request. The config lines (the headers, then `bodyLines`, which give the method and the body) and the code go to curl on stdin.
ApiResult perform(const std::string& method, const std::string& url, const std::string& token, const std::string& bodyLines) {
    // The code goes into a quoted config line, so a quote or backslash in it would break the line. Discord's codes never have them.
    if (token.find_first_of("\"\\") != std::string::npos) {
        return {false, {}, "That code has characters Discord doesn't use. Copy it again."};
    }

    int toChild[2];
    int fromChild[2];
    if (::pipe(toChild) != 0) return {false, {}, "The request couldn't be started."};
    if (::pipe(fromChild) != 0) {
        ::close(toChild[0]);
        ::close(toChild[1]);
        return {false, {}, "The request couldn't be started."};
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        for (int fd : {toChild[0], toChild[1], fromChild[0], fromChild[1]}) ::close(fd);
        return {false, {}, "The request couldn't be started."};
    }
    if (pid == 0) {
        ::dup2(toChild[0], STDIN_FILENO);
        ::dup2(fromChild[1], STDOUT_FILENO);
        for (int fd : {toChild[0], toChild[1], fromChild[0], fromChild[1]}) ::close(fd);
        // The body is followed by the status code on its own line, so the status is read without parsing the body.
        ::execlp("curl", "curl", "-sS", "-K", "-", "--max-time", "20", "-w", "\n%{http_code}", url.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }

    ::close(toChild[0]);
    ::close(fromChild[1]);
    const std::string config = "header = \"Authorization: " + token + "\"\nheader = \"User-Agent: DiscordWebView\"\n" + bodyLines;
    writeAll(toChild[1], config);
    ::close(toChild[1]);
    const std::string output = readAll(fromChild[0]);
    ::close(fromChild[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) == 127) {
        return {false, {}, "The curl program isn't installed, so Discord can't be reached from this computer."};
    }
    if (WEXITSTATUS(status) != 0) {
        return {false, {}, "Discord couldn't be reached. Check your internet connection."};
    }

    const auto split = output.rfind('\n');
    const std::string text = split == std::string::npos ? std::string() : output.substr(0, split);
    const int code = split == std::string::npos ? 0 : std::atoi(output.c_str() + split + 1);
    const bool success = method == "GET" ? code == 200 : code >= 200 && code < 300;
    if (!success) {
        return {false, {}, discord::errorForStatus(code)};
    }
    if (text.empty()) {
        return {true, nlohmann::json(nullptr), {}};
    }
    try {
        return {true, nlohmann::json::parse(text), {}};
    } catch (const std::exception&) {
        return {false, {}, "Discord sent a reply the program couldn't read."};
    }
}

// A request with a JSON body, or none for a GET.
ApiResult request(const std::string& method, const std::string& url, const std::string& token, const std::string& body) {
    if (method == "GET") return perform(method, url, token, {});
    return perform(method, url, token, "request = \"" + method + "\"\nheader = \"Content-Type: application/json\"\ndata-binary = \"" + quoted(body) + "\"\n");
}

// Upload file names and types are checked by the caller, so they can't break a config line. Each file is written to a folder only this
// user can read, for curl to send, and the folder is removed once the request is done.
ApiResult upload(const std::string& url, const std::string& token, const std::string& payloadJson, const std::vector<UploadFile>& files) {
    namespace fs = std::filesystem;
    std::string folder = (fs::temp_directory_path() / "dw-upload-XXXXXX").string();
    if (::mkdtemp(folder.data()) == nullptr) return {false, {}, "The files couldn't be prepared for sending."};
    struct Cleanup {
        fs::path folder;
        ~Cleanup() {
            std::error_code ignored;
            fs::remove_all(folder, ignored);
        }
    } cleanup{folder};

    std::string lines = "request = \"POST\"\nform-string = \"payload_json=" + quoted(payloadJson) + "\"\n";
    for (std::size_t i = 0; i < files.size(); ++i) {
        const fs::path path = fs::path(folder) / std::to_string(i);
        {
            std::ofstream out(path, std::ios::binary);
            if (!out) return {false, {}, "The files couldn't be prepared for sending."};
            out.write(files[i].data.data(), static_cast<std::streamsize>(files[i].data.size()));
            if (!out) return {false, {}, "The files couldn't be prepared for sending."};
        }
        lines += "form = \"files[" + std::to_string(i) + "]=@" + quoted(path.string()) + ";filename=" + files[i].name +
                 ";type=" + files[i].contentType + "\"\n";
    }
    return perform("POST", url, token, lines);
}

}  // namespace

ApiResult httpGet(const std::string& url, const std::string& token) {
    return request("GET", url, token, {});
}

ApiResult httpSend(const std::string& method, const std::string& url, const std::string& token) {
    return request(method, url, token, std::string());
}

ApiResult httpPost(const std::string& url, const std::string& token, const std::string& json) {
    return request("POST", url, token, json);
}

ApiResult httpPatch(const std::string& url, const std::string& token, const std::string& json) {
    return request("PATCH", url, token, json);
}

ApiResult httpUpload(const std::string& url, const std::string& token, const std::string& payloadJson, const std::vector<UploadFile>& files) {
    return upload(url, token, payloadJson, files);
}

Preview httpPreview(const std::string& url, std::size_t maxBytes, bool followRedirects) {
    Preview out;
    int fds[2];
    if (::pipe(fds) != 0) {
        out.error = "The file couldn't be downloaded.";
        return out;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(fds[0]);
        ::close(fds[1]);
        out.error = "The file couldn't be downloaded.";
        return out;
    }
    if (pid == 0) {
        ::dup2(fds[1], STDOUT_FILENO);
        const int null = ::open("/dev/null", O_WRONLY);
        if (null >= 0) ::dup2(null, STDERR_FILENO);
        ::close(fds[0]);
        ::close(fds[1]);
        // One byte past the limit, so a longer file can be told from one that ends at the limit.
        const std::string range = "0-" + std::to_string(maxBytes);
        if (followRedirects) {
            ::execlp("curl", "curl", "-sS", "-f", "-L", "--max-redirs", "3", "--max-time", "20", "-r", range.c_str(), url.c_str(),
                     static_cast<char*>(nullptr));
        }
        ::execlp("curl", "curl", "-sS", "-f", "--max-time", "20", "-r", range.c_str(), url.c_str(), static_cast<char*>(nullptr));
        ::_exit(127);
    }
    ::close(fds[1]);
    std::string data;
    char buffer[4096];
    while (data.size() <= maxBytes) {
        const ssize_t got = ::read(fds[0], buffer, sizeof(buffer));
        if (got <= 0) break;
        data.append(buffer, static_cast<std::size_t>(got));
    }
    // Closing the pipe stops curl, which may still be sending the rest of a long file.
    ::close(fds[0]);
    int status = 0;
    while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
    }
    out.truncated = data.size() > maxBytes;
    if (out.truncated) {
        data.resize(maxBytes);
    } else if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        out.error = WIFEXITED(status) && WEXITSTATUS(status) == 127 ? "The curl program isn't installed, so the file can't be downloaded."
                                                                    : "The file couldn't be downloaded. Check your internet connection.";
        return out;
    }
    out.ok = true;
    out.bytes = std::move(data);
    return out;
}
