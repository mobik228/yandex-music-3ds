#pragma once

#include <curl/curl.h>
#include <map>
#include <string>

namespace Network {

struct Response {
    long status = 0;
    int transportError = 0;
    std::string body;
    std::string error;

    bool ok() const { return status >= 200 && status < 300 && error.empty(); }
};

bool init();
void shutdown();
void configure(CURL* curl);
Response get(const std::string& url, const std::map<std::string, std::string>& headers = {},
             long timeoutSeconds = 30);
Response postForm(const std::string& url, const std::string& form,
                  const std::map<std::string, std::string>& headers = {});
Response postJson(const std::string& url, const std::string& json,
                  const std::map<std::string, std::string>& headers = {});
bool downloadFile(const std::string& url, const std::string& path, long timeoutSeconds = 180);
std::string escape(CURL* curl, const std::string& value);

}
