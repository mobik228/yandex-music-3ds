#pragma once

#include "yandex_api.hpp"

#include <string>
#include <vector>

class OfflineStore {
public:
    std::vector<Track> tracks;

    void load();
    bool contains(const std::string& trackId) const;
    std::string localPath(const std::string& trackId) const;
    bool download(const Track& track, const std::string& url, std::string& error);
    bool remove(const std::string& trackId);

private:
    std::string basePath() const { return "sdmc:/3ds/yandex-music/downloads"; }
    std::string safeId(const std::string& trackId) const;
    std::string audioPath(const std::string& trackId) const;
    std::string metadataPath(const std::string& trackId) const;
    bool saveMetadata(const Track& track);
};
