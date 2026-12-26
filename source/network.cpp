#include "network.hpp"

#include <3ds.h>
#include <cstdio>
#include <cstdlib>
#include <malloc.h>

namespace Network {
namespace {
uint32_t* g_socBuffer = nullptr;
constexpr size_t SOC_BUFFER_SIZE = 256 * 1024;
constexpr size_t MAX_RESPONSE_SIZE = 32 * 1024 * 1024;

size_t writeBody(void* data, size_t size, size_t count, void* userData) {
    const size_t bytes = size * count;
    std::string* body = static_cast<std::string*>(userData);
    if (body->size() + bytes > MAX_RESPONSE_SIZE) return 0;
    body->append(static_cast<const char*>(data), bytes);
    return bytes;
}

Response request(const std::string& url, const std::map<std::string, std::string>& headers,
                 const std::string* form, long timeoutSeconds) {
    Response response;
    CURL* curl = curl_easy_init();
    if (!curl) {
        response.error = "Cannot initialize HTTP";
        return response;
    }

    std::string body;
    curl_slist* headerList = nullptr;
    for (const auto& header : headers) {
        const std::string line = header.first + ": " + header.second;
        headerList = curl_slist_append(headerList, line.c_str());
    }

    configure(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headerList);
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeBody);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    if (form) {
        curl_easy_setopt(curl, CURLOPT_POST, 1L);
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, form->data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(form->size()));
    }

    const CURLcode result = curl_easy_perform(curl);
    if (result == CURLE_OK) {
        response.status = 0;
        curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &response.status);
        response.body.swap(body);
    } else {
        response.transportError = static_cast<int>(result);
        response.error = curl_easy_strerror(result);
    }

    curl_slist_free_all(headerList);
    curl_easy_cleanup(curl);
    return response;
}
}

bool init() {
    if (g_socBuffer) return true;
    g_socBuffer = static_cast<uint32_t*>(memalign(0x1000, SOC_BUFFER_SIZE));
    if (!g_socBuffer) return false;
    if (R_FAILED(socInit(g_socBuffer, SOC_BUFFER_SIZE))) {
        free(g_socBuffer);
        g_socBuffer = nullptr;
        return false;
    }
    return curl_global_init(CURL_GLOBAL_DEFAULT) == CURLE_OK;
}

void shutdown() {
    curl_global_cleanup();
    if (g_socBuffer) {
        socExit();
        free(g_socBuffer);
        g_socBuffer = nullptr;
    }
}

void configure(CURL* curl) {
    curl_easy_setopt(curl, CURLOPT_CAINFO, "romfs:/cacert.pem");
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(curl, CURLOPT_MAXREDIRS, 5L);
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT, 15L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, "YandexMusic3DS/0.1");
}

Response get(const std::string& url, const std::map<std::string, std::string>& headers,
             long timeoutSeconds) {
    return request(url, headers, nullptr, timeoutSeconds);
}

Response postForm(const std::string& url, const std::string& form,
                  const std::map<std::string, std::string>& headers) {
    std::map<std::string, std::string> allHeaders = headers;
    allHeaders["Content-Type"] = "application/x-www-form-urlencoded";
    return request(url, allHeaders, &form, 30);
}

Response postJson(const std::string& url, const std::string& json,
                  const std::map<std::string, std::string>& headers) {
    std::map<std::string, std::string> allHeaders = headers;
    allHeaders["Content-Type"] = "application/json";
    return request(url, allHeaders, &json, 30);
}

bool downloadFile(const std::string& url, const std::string& path, long timeoutSeconds) {
    FILE* file = fopen(path.c_str(), "wb");
    if (!file) return false;
    CURL* curl = curl_easy_init();
    if (!curl) {
        fclose(file);
        return false;
    }
    auto writeCallback = [](void* data, size_t size, size_t count, void* userData) -> size_t {
        return fwrite(data, 1, size * count, static_cast<FILE*>(userData));
    };
    configure(curl);
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, file);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, timeoutSeconds);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);
    const CURLcode result = curl_easy_perform(curl);
    const bool success = result == CURLE_OK && fflush(file) == 0;
    fclose(file);
    curl_easy_cleanup(curl);
    if (!success) remove(path.c_str());
    return success;
}

std::string escape(CURL* curl, const std::string& value) {
    char* escaped = curl_easy_escape(curl, value.c_str(), static_cast<int>(value.size()));
    if (!escaped) return {};
    std::string result(escaped);
    curl_free(escaped);
    return result;
}

}
