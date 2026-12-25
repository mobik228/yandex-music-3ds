#pragma once

#include <string>
#include <vector>

struct Track {
    std::string id;
    std::string title;
    std::string artist;
    int durationSeconds = 0;
};

class YandexApi {
public:
    bool login(const std::string& username, const std::string& password, std::string& token, std::string& error);
    bool init(const std::string& token, std::string& error);
    bool loadLikedTracks(std::vector<Track>& tracks, std::string& error);
    bool getMp3Url(const Track& track, std::string& url, std::string& error);
    void setLanguage(const std::string& language) { m_language = language == "en" ? "en" : "ru"; }
    const std::string& accountName() const { return m_accountName; }

private:
    std::string m_token;
    std::string m_accountUid;
    std::string m_accountName;
    std::string m_language = "ru";
};
