#include "offline_store.hpp"

#include "cJSON.h"
#include "network.hpp"

#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>

std::string OfflineStore::safeId(const std::string& trackId) const {
    std::string result = trackId;
    for (char& c : result) {
        if (!isalnum(static_cast<unsigned char>(c)) && c != '_' && c != '-') c = '_';
    }
    return result;
}

std::string OfflineStore::audioPath(const std::string& trackId) const {
    return basePath() + "/" + safeId(trackId) + ".mp3";
}

std::string OfflineStore::metadataPath(const std::string& trackId) const {
    return basePath() + "/" + safeId(trackId) + ".json";
}

void OfflineStore::load() {
    tracks.clear();
    DIR* directory = opendir(basePath().c_str());
    if (!directory) return;
    while (dirent* entry = readdir(directory)) {
        const std::string name = entry->d_name;
        if (name.size() < 6 || name.compare(name.size() - 5, 5, ".json") != 0) continue;
        const std::string path = basePath() + "/" + name;
        FILE* file = fopen(path.c_str(), "rb");
        if (!file) continue;
        char buffer[4096];
        const size_t size = fread(buffer, 1, sizeof(buffer) - 1, file);
        fclose(file);
        buffer[size] = 0;
        cJSON* root = cJSON_Parse(buffer);
        if (!root) continue;
        Track track;
        auto text = [&](const char* field) {
            const cJSON* value = cJSON_GetObjectItemCaseSensitive(root, field);
            return cJSON_IsString(value) && value->valuestring ? std::string(value->valuestring) : std::string();
        };
        track.id = text("id");
        track.title = text("title");
        track.artist = text("artist");
        track.artistId = text("artistId");
        track.albumId = text("albumId");
        track.coverUri = text("coverUri");
        track.durationSeconds = static_cast<int>(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "duration")));
        track.liked = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(root, "liked"));
        cJSON_Delete(root);
        FILE* audio = fopen(audioPath(track.id).c_str(), "rb");
        if (audio) {
            fclose(audio);
            if (!track.id.empty() && !track.title.empty()) tracks.push_back(std::move(track));
        }
    }
    closedir(directory);
}

bool OfflineStore::contains(const std::string& trackId) const {
    for (const Track& track : tracks) if (track.id == trackId) return true;
    return false;
}

std::string OfflineStore::localPath(const std::string& trackId) const {
    const std::string path = audioPath(trackId);
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return {};
    fclose(file);
    return path;
}

bool OfflineStore::saveMetadata(const Track& track) {
    cJSON* root = cJSON_CreateObject();
    if (!root) return false;
    cJSON_AddStringToObject(root, "id", track.id.c_str());
    cJSON_AddStringToObject(root, "title", track.title.c_str());
    cJSON_AddStringToObject(root, "artist", track.artist.c_str());
    cJSON_AddStringToObject(root, "artistId", track.artistId.c_str());
    cJSON_AddStringToObject(root, "albumId", track.albumId.c_str());
    cJSON_AddStringToObject(root, "coverUri", track.coverUri.c_str());
    cJSON_AddNumberToObject(root, "duration", track.durationSeconds);
    cJSON_AddBoolToObject(root, "liked", track.liked);
    char* printed = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!printed) return false;
    FILE* file = fopen(metadataPath(track.id).c_str(), "wb");
    if (!file) {
        free(printed);
        return false;
    }
    const size_t length = strlen(printed);
    const size_t written = fwrite(printed, 1, length, file);
    fclose(file);
    free(printed);
    return written == length;
}

bool OfflineStore::download(const Track& track, const std::string& url, std::string& error) {
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/yandex-music", 0777);
    mkdir(basePath().c_str(), 0777);
    if (contains(track.id) && !localPath(track.id).empty()) return true;

    const std::string destination = audioPath(track.id);
    const std::string temporary = destination + ".download";
    if (!Network::downloadFile(url, temporary)) {
        error = "Audio download failed";
        return false;
    }
    rename(destination.c_str(), (destination + ".old").c_str());
    if (rename(temporary.c_str(), destination.c_str()) != 0 || !saveMetadata(track)) {
        error = "Cannot save downloaded track";
        return false;
    }
    remove((destination + ".old").c_str());
    load();
    return true;
}

bool OfflineStore::remove(const std::string& trackId) {
    const bool audioRemoved = std::remove(audioPath(trackId).c_str()) == 0;
    std::remove(metadataPath(trackId).c_str());
    load();
    return audioRemoved;
}
