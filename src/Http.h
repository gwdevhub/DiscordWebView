// A request to Discord's API with the user's code, for the platform the program is built for. The code is sent to the request tool
// through its stdin, not on the command line, so it doesn't show in the process list.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include <nlohmann/json.hpp>

struct ApiResult {
    bool ok = false;
    nlohmann::json body;
    std::string error;
};

ApiResult httpGet(const std::string& url, const std::string& token);

// A request with no body: a PUT or a DELETE. Discord answers with no content, which is still a success.
ApiResult httpSend(const std::string& method, const std::string& url, const std::string& token);

// A POST with a JSON body. The reply's body may be empty, which is still a success.
ApiResult httpPost(const std::string& url, const std::string& token, const std::string& json);

// A PATCH with a JSON body, which changes what it names. The reply is the changed object.
ApiResult httpPatch(const std::string& url, const std::string& token, const std::string& json);

// The start of a file at `url`, read without a code: links to attachments on Discord's CDN are public. `truncated` says the file is longer
// than `maxBytes`, in which case `bytes` holds only the first `maxBytes`.
struct Preview {
    bool ok = false;
    std::string bytes;
    bool truncated = false;
    std::string error;
};
// `followRedirects` follows up to three redirects, for a page's own address; it's off for a file, which is linked directly.
Preview httpPreview(const std::string& url, std::size_t maxBytes, bool followRedirects = false);

// A file to upload with a message: its name on Discord, its content type, and its bytes.
struct UploadFile {
    std::string name;
    std::string contentType;
    std::string data;
};

// A POST as a multipart form: the message's JSON as `payload_json`, then each file as `files[i]`.
ApiResult httpUpload(const std::string& url, const std::string& token, const std::string& payloadJson, const std::vector<UploadFile>& files);
