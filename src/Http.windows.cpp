// The requests on Windows are not written yet, so the data calls say so, rather than failing silently.
#include "Http.h"

ApiResult httpGet(const std::string& /*url*/, const std::string& /*token*/) {
    return {false, {}, "Reading Discord isn't available on Windows yet."};
}

ApiResult httpSend(const std::string& /*method*/, const std::string& /*url*/, const std::string& /*token*/) {
    return {false, {}, "Sending to Discord isn't available on Windows yet."};
}

ApiResult httpPost(const std::string& /*url*/, const std::string& /*token*/, const std::string& /*json*/) {
    return {false, {}, "Sending to Discord isn't available on Windows yet."};
}

ApiResult httpPatch(const std::string& /*url*/, const std::string& /*token*/, const std::string& /*json*/) {
    return {false, {}, "Changing messages on Discord isn't available on Windows yet."};
}

ApiResult httpUpload(const std::string& /*url*/, const std::string& /*token*/, const std::string& /*payloadJson*/, const std::vector<UploadFile>& /*files*/) {
    return {false, {}, "Sending files to Discord isn't available on Windows yet."};
}

Preview httpPreview(const std::string& /*url*/, std::size_t /*maxBytes*/, bool /*followRedirects*/) {
    Preview out;
    out.error = "Previews aren't available on Windows yet.";
    return out;
}
