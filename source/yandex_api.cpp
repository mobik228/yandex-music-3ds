#include "yandex_api.hpp"

#include <3ds.h>

#include "cJSON.h"
#include "network.hpp"

#include <mbedtls/base64.h>
#include <mbedtls/md.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <map>
#include <utility>

namespace {
constexpr const char* API_BASE = "https://api.music.yandex.net";
constexpr const char* SIGN_KEY = "kzqU4XhfCaY6B6JTHODeq5";
constexpr const char* DESKTOP_CLIENT = "YandexMusicDesktopAppWindows/5.95.0";
constexpr const char* ANDROID_CLIENT = "YandexMusicAndroid/24026621";
constexpr const char* V2_SIGN_KEY = "p93jhgh689SBReK6ghtw62";
constexpr const char* OAUTH_CLIENT_ID = "23cabbbdc6cd418abb4b39c32c41195d";
constexpr const char* OAUTH_CLIENT_SECRET = "53bc75238f0c4d08a118e51fe9203300";

void wipe(std::string& value) {
    if (value.empty()) return;
    volatile char* data = const_cast<char*>(value.data());
    for (size_t i = 0; i < value.size(); ++i) data[i] = 0;
    value.clear();
}

const cJSON* payload(const cJSON* root) {
    const cJSON* result = cJSON_GetObjectItemCaseSensitive(root, "result");
    return cJSON_IsObject(result) || cJSON_IsArray(result) ? result : root;
}

std::string stringField(const cJSON* object, const char* name) {
    const cJSON* value = cJSON_GetObjectItemCaseSensitive(object, name);
    if (cJSON_IsString(value) && value->valuestring) return value->valuestring;
    if (cJSON_IsNumber(value)) {
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%.0f", value->valuedouble);
        return buffer;
    }
    return {};
}

std::string responseError(const Network::Response& response) {
    if (!response.error.empty()) return "Network: " + response.error;
    cJSON* root = cJSON_Parse(response.body.c_str());
    std::string message;
    if (root) {
        message = stringField(root, "error_description");
        const cJSON* error = cJSON_GetObjectItemCaseSensitive(root, "error");
        if (cJSON_IsObject(error)) {
            if (message.empty()) message = stringField(error, "message");
            if (message.empty()) message = stringField(error, "description");
        } else if (message.empty()) {
            message = stringField(root, "error");
        }
        if (message.empty()) message = stringField(root, "message");
        cJSON_Delete(root);
    }
    if (message.empty()) message = "HTTP " + std::to_string(response.status);
    return message;
}

bool makeSignature(const std::string& message, const char* key, std::string& signature) {
    unsigned char hash[32];
    const mbedtls_md_info_t* info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
    if (!info || mbedtls_md_hmac(info, reinterpret_cast<const unsigned char*>(key),
                                 strlen(key), reinterpret_cast<const unsigned char*>(message.data()),
                                 message.size(), hash) != 0) {
        return false;
    }

    unsigned char encoded[64];
    size_t encodedSize = 0;
    if (mbedtls_base64_encode(encoded, sizeof(encoded), &encodedSize, hash, sizeof(hash)) != 0) return false;
    signature.assign(reinterpret_cast<char*>(encoded), encodedSize);
    if (!signature.empty() && signature.back() == '=') signature.pop_back();
    return true;
}

Track parseTrack(const cJSON* value) {
    Track track;
    track.id = stringField(value, "id");
    track.title = stringField(value, "title");
    track.durationSeconds = static_cast<int>(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(value, "durationMs")) / 1000.0);
    track.coverUri = stringField(value, "coverUri");
    if (track.coverUri.empty()) track.coverUri = stringField(value, "ogImage");
    const cJSON* albums = cJSON_GetObjectItemCaseSensitive(value, "albums");
    if (cJSON_IsArray(albums) && cJSON_GetArraySize(albums) > 0) {
        track.albumId = stringField(cJSON_GetArrayItem(albums, 0), "id");
    }

    const cJSON* artists = cJSON_GetObjectItemCaseSensitive(value, "artists");
    const cJSON* artist = nullptr;
    cJSON_ArrayForEach(artist, artists) {
        const std::string name = stringField(artist, "name");
        if (name.empty()) continue;
        if (!track.artist.empty()) track.artist += ", ";
        if (track.artistId.empty()) track.artistId = stringField(artist, "id");
        track.artist += name;
    }
    return track;
}

Album parseAlbum(const cJSON* value) {
    Album album;
    album.id = stringField(value, "id");
    album.title = stringField(value, "title");
    album.coverUri = stringField(value, "coverUri");
    if (album.coverUri.empty()) album.coverUri = stringField(value, "ogImage");
    album.year = static_cast<int>(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(value, "year")));
    const cJSON* artists = cJSON_GetObjectItemCaseSensitive(value, "artists");
    const cJSON* artist = nullptr;
    cJSON_ArrayForEach(artist, artists) {
        const std::string name = stringField(artist, "name");
        if (name.empty()) continue;
        if (!album.artist.empty()) album.artist += ", ";
        if (album.artistId.empty()) album.artistId = stringField(artist, "id");
        album.artist += name;
    }
    return album;
}
}

bool YandexApi::startDeviceLogin(DeviceLogin& login, std::string& error) {
    char deviceId[17];
    snprintf(deviceId, sizeof(deviceId), "%08x%08x", static_cast<unsigned int>(time(nullptr)),
             static_cast<unsigned int>(svcGetSystemTick()));
    const std::string form = std::string("client_id=") + OAUTH_CLIENT_ID + "&device_id=" + deviceId +
        "&device_name=Nintendo%203DS";
    const Network::Response response = Network::postForm("https://oauth.yandex.ru/device/code", form);
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid device authorization response";
        return false;
    }
    login.deviceCode = stringField(root, "device_code");
    login.userCode = stringField(root, "user_code");
    login.verificationUrl = stringField(root, "verification_url");
    const double interval = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "interval"));
    const double expiresIn = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(root, "expires_in"));
    if (interval > 0) login.interval = static_cast<int>(interval);
    if (expiresIn > 0) login.expiresIn = static_cast<int>(expiresIn);
    cJSON_Delete(root);

    if (login.deviceCode.empty() || login.userCode.empty() || login.verificationUrl.empty()) {
        error = "Device authorization data is incomplete";
        return false;
    }
    return true;
}

bool YandexApi::pollDeviceLogin(const DeviceLogin& login, std::string& token, bool& pending, std::string& error) {
    pending = false;
    CURL* curl = curl_easy_init();
    if (!curl) {
        error = "Cannot initialize HTTP";
        return false;
    }
    const std::string escapedCode = Network::escape(curl, login.deviceCode);
    curl_easy_cleanup(curl);
    const std::string form = std::string("grant_type=device_code&code=") + escapedCode +
        "&client_id=" + OAUTH_CLIENT_ID + "&client_secret=" + OAUTH_CLIENT_SECRET;
    Network::Response response = Network::postForm("https://oauth.yandex.ru/token", form);
    if (!response.ok()) {
        cJSON* root = cJSON_Parse(response.body.c_str());
        const std::string code = stringField(root, "error");
        if (root) cJSON_Delete(root);
        if (code == "authorization_pending" || code == "slow_down") {
            pending = true;
            return true;
        }
        error = responseError(response);
        return false;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    token = stringField(root, "access_token");
    cJSON_Delete(root);
    wipe(response.body);
    if (token.empty()) {
        error = "OAuth access token is missing";
        return false;
    }
    return true;
}

bool YandexApi::init(const std::string& token, std::string& error) {
    m_token = token;
    m_accountUid.clear();
    m_accountName.clear();
    m_waveSessionId.clear();

    const Network::Response response = Network::get(std::string(API_BASE) + "/account/status", {
        {"Authorization", "OAuth " + m_token},
        {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid account response";
        return false;
    }
    const cJSON* data = payload(root);
    const cJSON* account = cJSON_GetObjectItemCaseSensitive(data, "account");
    m_accountUid = stringField(account, "uid");
    m_accountName = stringField(account, "displayName");
    if (m_accountName.empty()) m_accountName = stringField(account, "login");
    cJSON_Delete(root);

    if (m_accountUid.empty()) {
        error = "Account UID is missing";
        return false;
    }
    return true;
}

bool YandexApi::loadLikedTracks(std::vector<Track>& tracks, std::string& error) {
    if (m_accountUid.empty()) {
        error = "Client is not authenticated";
        return false;
    }

    const Network::Response response = Network::get(
        std::string(API_BASE) + "/users/" + m_accountUid + "/likes/tracks",
        {{"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language}}
    );
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid tracks response";
        return false;
    }

    const cJSON* data = payload(root);
    const cJSON* library = cJSON_GetObjectItemCaseSensitive(data, "library");
    const cJSON* items = cJSON_GetObjectItemCaseSensitive(library, "tracks");
    if (!cJSON_IsArray(items)) {
        cJSON_Delete(root);
        error = "Liked tracks are missing";
        return false;
    }

    std::vector<std::string> ids;
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, items) {
        const cJSON* fullTrack = cJSON_GetObjectItemCaseSensitive(item, "track");
        const cJSON* source = cJSON_IsObject(fullTrack) ? fullTrack : item;
        const std::string id = stringField(source, "id");
        if (id.empty()) continue;
        const std::string albumId = stringField(item, "albumId");
        ids.push_back(albumId.empty() ? id : id + ":" + albumId);
    }
    cJSON_Delete(root);

    std::vector<Track> loaded;
    if (ids.empty()) {
        tracks.clear();
        return true;
    }

    constexpr size_t BATCH_SIZE = 100;
    for (size_t offset = 0; offset < ids.size(); offset += BATCH_SIZE) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            error = "Cannot initialize HTTP";
            return false;
        }
        std::string form;
        const size_t end = std::min(offset + BATCH_SIZE, ids.size());
        for (size_t i = offset; i < end; ++i) {
            if (!form.empty()) form += '&';
            form += "track-ids=" + Network::escape(curl, ids[i]);
        }
        curl_easy_cleanup(curl);
        form += "&with-positions=true";

        const Network::Response details = Network::postForm(std::string(API_BASE) + "/tracks", form, {
            {"Authorization", "OAuth " + m_token},
            {"Accept-Language", m_language},
        });
        if (!details.ok()) {
            error = responseError(details);
            return false;
        }

        root = cJSON_Parse(details.body.c_str());
        if (!root) {
            error = "Invalid track details response";
            return false;
        }
        const cJSON* detail = nullptr;
        cJSON_ArrayForEach(detail, payload(root)) {
            Track track = parseTrack(detail);
            const cJSON* available = cJSON_GetObjectItemCaseSensitive(detail, "available");
            if (!track.id.empty() && !track.title.empty() && !cJSON_IsFalse(available)) {
                track.liked = true;
                loaded.push_back(std::move(track));
            }
        }
        cJSON_Delete(root);
    }
    tracks.swap(loaded);
    return true;
}

bool YandexApi::loadTrackDetails(const std::vector<std::string>& ids, std::vector<Track>& tracks, std::string& error) {
    std::vector<Track> loaded;
    constexpr size_t BATCH_SIZE = 100;
    for (size_t offset = 0; offset < ids.size(); offset += BATCH_SIZE) {
        CURL* curl = curl_easy_init();
        if (!curl) {
            error = "Cannot initialize HTTP";
            return false;
        }
        std::string form;
        const size_t end = std::min(offset + BATCH_SIZE, ids.size());
        for (size_t i = offset; i < end; ++i) {
            if (!form.empty()) form += '&';
            form += "track-ids=" + Network::escape(curl, ids[i]);
        }
        curl_easy_cleanup(curl);
        form += "&with-positions=true";
        const Network::Response response = Network::postForm(std::string(API_BASE) + "/tracks", form, {
            {"Authorization", "OAuth " + m_token},
            {"Accept-Language", m_language},
        });
        if (!response.ok()) {
            error = responseError(response);
            return false;
        }
        cJSON* root = cJSON_Parse(response.body.c_str());
        if (!root) {
            error = "Invalid track details response";
            return false;
        }
        const cJSON* value = nullptr;
        cJSON_ArrayForEach(value, payload(root)) {
            Track track = parseTrack(value);
            if (!track.id.empty() && !track.title.empty() &&
                !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(value, "available"))) {
                loaded.push_back(std::move(track));
            }
        }
        cJSON_Delete(root);
    }
    tracks.swap(loaded);
    return true;
}

bool YandexApi::loadWaveTracks(const std::vector<std::string>& queue, std::vector<Track>& tracks, std::string& error) {
    if (m_accountUid.empty()) {
        error = "Client is not authenticated";
        return false;
    }

    const bool newSession = m_waveSessionId.empty();
    std::string url = std::string(API_BASE) + "/rotor/session/";
    cJSON* body = cJSON_CreateObject();
    if (!body) {
        error = "Out of memory";
        return false;
    }
    if (newSession) {
        url += "new";
        cJSON_AddBoolToObject(body, "includeTracksInResponse", true);
        cJSON_AddBoolToObject(body, "includeWaveModel", false);
        cJSON_AddBoolToObject(body, "interactive", true);
        cJSON* seeds = cJSON_CreateArray();
        cJSON_AddItemToArray(seeds, cJSON_CreateString("user:onyourwave"));
        cJSON_AddItemToObject(body, "seeds", seeds);
    } else {
        url += m_waveSessionId + "/tracks";
        cJSON_AddItemToObject(body, "feedbacks", cJSON_CreateArray());
        cJSON* items = cJSON_CreateArray();
        for (const std::string& id : queue) {
            cJSON_AddItemToArray(items, cJSON_CreateString(id.c_str()));
        }
        cJSON_AddItemToObject(body, "queue", items);
    }

    char* printed = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (!printed) {
        error = "Out of memory";
        return false;
    }
    const Network::Response response = Network::postJson(url, printed, {
        {"Authorization", "OAuth " + m_token},
        {"Accept-Language", m_language},
    });
    free(printed);
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }

    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid wave response";
        return false;
    }
    const cJSON* data = payload(root);
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(data, "unknownSession"))) {
        m_waveSessionId.clear();
        cJSON_Delete(root);
        error = "Wave session expired; try again";
        return false;
    }
    const std::string sessionId = stringField(data, "radioSessionId");
    if (!sessionId.empty()) m_waveSessionId = sessionId;
    const cJSON* sequence = cJSON_GetObjectItemCaseSensitive(data, "sequence");
    if (!cJSON_IsArray(sequence)) {
        cJSON_Delete(root);
        error = "Wave tracks are missing";
        return false;
    }

    std::vector<Track> loaded;
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, sequence) {
        const cJSON* value = cJSON_GetObjectItemCaseSensitive(item, "track");
        if (!cJSON_IsObject(value)) continue;
        Track track = parseTrack(value);
        const cJSON* available = cJSON_GetObjectItemCaseSensitive(value, "available");
        if (!track.id.empty() && !track.title.empty() && !cJSON_IsFalse(available)) {
            loaded.push_back(std::move(track));
        }
    }
    cJSON_Delete(root);
    tracks.swap(loaded);
    return true;
}

bool YandexApi::searchTracks(const std::string& query, std::vector<Track>& tracks, std::string& error) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        error = "Cannot initialize HTTP";
        return false;
    }
    const std::string escapedQuery = Network::escape(curl, query);
    curl_easy_cleanup(curl);
    const Network::Response response = Network::get(std::string(API_BASE) +
        "/search?text=" + escapedQuery + "&type=track&page=0&pageSize=100", {
        {"Authorization", "OAuth " + m_token},
        {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid search response";
        return false;
    }
    const cJSON* group = cJSON_GetObjectItemCaseSensitive(payload(root), "tracks");
    const cJSON* results = cJSON_GetObjectItemCaseSensitive(group, "results");
    std::vector<Track> loaded;
    const cJSON* value = nullptr;
    cJSON_ArrayForEach(value, results) {
        Track track = parseTrack(value);
        if (!track.id.empty() && !track.title.empty() &&
            !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(value, "available"))) {
            loaded.push_back(std::move(track));
        }
    }
    cJSON_Delete(root);
    tracks.swap(loaded);
    return true;
}

bool YandexApi::loadPlaylists(std::vector<Playlist>& playlists, std::string& error) {
    const Network::Response response = Network::get(std::string(API_BASE) + "/users/" + m_accountUid + "/playlists/list", {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid playlists response";
        return false;
    }
    std::vector<Playlist> loaded;
    const cJSON* value = nullptr;
    cJSON_ArrayForEach(value, payload(root)) {
        Playlist playlist;
        playlist.uid = stringField(value, "uid");
        playlist.kind = stringField(value, "kind");
        playlist.title = stringField(value, "title");
        playlist.trackCount = static_cast<int>(cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(value, "trackCount")));
        if (playlist.uid.empty()) playlist.uid = m_accountUid;
        if (!playlist.kind.empty() && !playlist.title.empty()) loaded.push_back(std::move(playlist));
    }
    cJSON_Delete(root);
    playlists.swap(loaded);
    return true;
}

bool YandexApi::loadPlaylistTracks(const Playlist& playlist, std::vector<Track>& tracks, std::string& error) {
    const Network::Response response = Network::get(std::string(API_BASE) + "/users/" + playlist.uid +
        "/playlists/" + playlist.kind, {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid playlist response";
        return false;
    }
    const cJSON* items = cJSON_GetObjectItemCaseSensitive(payload(root), "tracks");
    std::vector<std::string> ids;
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, items) {
        const cJSON* fullTrack = cJSON_GetObjectItemCaseSensitive(item, "track");
        const cJSON* source = cJSON_IsObject(fullTrack) ? fullTrack : item;
        const std::string id = stringField(source, "id");
        if (id.empty()) continue;
        std::string albumId = stringField(item, "albumId");
        if (albumId.empty()) {
            const cJSON* albums = cJSON_GetObjectItemCaseSensitive(source, "albums");
            if (cJSON_IsArray(albums) && cJSON_GetArraySize(albums) > 0) {
                albumId = stringField(cJSON_GetArrayItem(albums, 0), "id");
            }
        }
        ids.push_back(albumId.empty() ? id : id + ":" + albumId);
    }
    cJSON_Delete(root);
    return loadTrackDetails(ids, tracks, error);
}

bool YandexApi::loadLikedAlbums(std::vector<Album>& albums, std::string& error) {
    const Network::Response response = Network::get(std::string(API_BASE) + "/users/" + m_accountUid +
        "/likes/albums?rich=true", {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid albums response";
        return false;
    }
    std::vector<Album> loaded;
    const cJSON* item = nullptr;
    cJSON_ArrayForEach(item, payload(root)) {
        const cJSON* value = cJSON_GetObjectItemCaseSensitive(item, "album");
        if (!cJSON_IsObject(value)) value = item;
        Album album = parseAlbum(value);
        if (!album.id.empty() && !album.title.empty()) loaded.push_back(std::move(album));
    }
    cJSON_Delete(root);
    albums.swap(loaded);
    return true;
}

bool YandexApi::loadAlbumTracks(const std::string& albumId, std::vector<Track>& tracks, std::string& error) {
    const Network::Response response = Network::get(std::string(API_BASE) + "/albums/" + albumId + "/with-tracks", {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid album response";
        return false;
    }
    const cJSON* volumes = cJSON_GetObjectItemCaseSensitive(payload(root), "volumes");
    std::vector<Track> loaded;
    const cJSON* volume = nullptr;
    cJSON_ArrayForEach(volume, volumes) {
        const cJSON* value = nullptr;
        cJSON_ArrayForEach(value, volume) {
            Track track = parseTrack(value);
            if (!track.id.empty() && !track.title.empty() &&
                !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(value, "available"))) {
                loaded.push_back(std::move(track));
            }
        }
    }
    cJSON_Delete(root);
    tracks.swap(loaded);
    return true;
}

bool YandexApi::loadArtist(const std::string& artistId, ArtistInfo& artist, std::string& error) {
    const Network::Response response = Network::get(std::string(API_BASE) + "/artists/" + artistId, {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    cJSON* root = cJSON_Parse(response.body.c_str());
    if (!root) {
        error = "Invalid artist response";
        return false;
    }
    const cJSON* data = payload(root);
    artist.id = artistId;
    artist.name = stringField(data, "name");
    artist.popularTracks.clear();
    artist.albums.clear();
    const cJSON* track = nullptr;
    cJSON_ArrayForEach(track, cJSON_GetObjectItemCaseSensitive(data, "popularTracks")) {
        Track value = parseTrack(track);
        if (!value.id.empty() && !value.title.empty()) artist.popularTracks.push_back(std::move(value));
    }
    const cJSON* album = nullptr;
    cJSON_ArrayForEach(album, cJSON_GetObjectItemCaseSensitive(data, "albums")) {
        Album value = parseAlbum(album);
        if (!value.id.empty() && !value.title.empty()) artist.albums.push_back(std::move(value));
    }
    cJSON_Delete(root);
    return true;
}

bool YandexApi::setTrackLiked(const Track& track, bool liked, std::string& error) {
    CURL* curl = curl_easy_init();
    if (!curl) {
        error = "Cannot initialize HTTP";
        return false;
    }
    const std::string escapedId = Network::escape(curl, track.id);
    curl_easy_cleanup(curl);
    const Network::Response response = Network::postForm(std::string(API_BASE) + "/users/" + m_accountUid +
        (liked ? "/likes/tracks/add-multiple" : "/likes/tracks/remove"), "track-ids=" + escapedId, {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    return true;
}

bool YandexApi::setWaveSettings(const WaveSettings& settings, std::string& error) {
    cJSON* body = cJSON_CreateObject();
    if (!body) {
        error = "Out of memory";
        return false;
    }
    cJSON_AddStringToObject(body, "moodEnergy", settings.moodEnergy.c_str());
    cJSON_AddStringToObject(body, "diversity", settings.diversity.c_str());
    cJSON_AddStringToObject(body, "language", settings.language.c_str());
    cJSON_AddStringToObject(body, "type", "rotor");
    char* printed = cJSON_PrintUnformatted(body);
    cJSON_Delete(body);
    if (!printed) {
        error = "Out of memory";
        return false;
    }
    const Network::Response response = Network::postJson(
        std::string(API_BASE) + "/rotor/station/user:onyourwave/settings3", printed, {
        {"Authorization", "OAuth " + m_token}, {"Accept-Language", m_language},
    });
    free(printed);
    if (!response.ok()) {
        error = responseError(response);
        return false;
    }
    m_waveSessionId.clear();
    return true;
}

bool YandexApi::getMp3Url(const Track& track, std::string& url, std::string& error) {
    const char* endpoints[] = {"resources/v2/file-info", "get-file-info"};
    const char* keys[] = {V2_SIGN_KEY, SIGN_KEY};
    const char* clients[] = {ANDROID_CLIENT, DESKTOP_CLIENT};
    url.clear();

    for (size_t attempt = 0; attempt < 2; ++attempt) {
        const long long timestamp = static_cast<long long>(time(nullptr));
        const std::string message = std::to_string(timestamp) + track.id + "nqmp3raw";
        std::string signature;
        if (!makeSignature(message, keys[attempt], signature)) {
            error = "Cannot sign request";
            continue;
        }

        CURL* curl = curl_easy_init();
        if (!curl) {
            error = "Cannot initialize HTTP";
            continue;
        }
        const std::string escapedId = Network::escape(curl, track.id);
        const std::string escapedSign = Network::escape(curl, signature);
        curl_easy_cleanup(curl);

        const std::string requestUrl = std::string(API_BASE) + "/" + endpoints[attempt] +
            "?ts=" + std::to_string(timestamp) + "&trackId=" + escapedId +
            "&quality=nq&codecs=mp3&transports=raw&sign=" + escapedSign;
        const Network::Response response = Network::get(requestUrl, {
            {"Authorization", "OAuth " + m_token},
            {"Accept-Language", m_language},
            {"X-Yandex-Music-Client", clients[attempt]},
        });
        if (!response.ok()) {
            error = responseError(response);
            continue;
        }

        cJSON* root = cJSON_Parse(response.body.c_str());
        if (!root) {
            error = "Invalid file response";
            continue;
        }
        const cJSON* data = payload(root);
        const cJSON* info = cJSON_GetObjectItemCaseSensitive(data, "downloadInfo");
        if (!cJSON_IsObject(info)) info = data;
        const std::string codec = stringField(info, "codec");
        const std::string transport = stringField(info, "transport");
        url = stringField(info, "url");
        if (url.empty()) {
            const cJSON* urls = cJSON_GetObjectItemCaseSensitive(info, "urls");
            if (cJSON_IsArray(urls) && cJSON_GetArraySize(urls) > 0) {
                const cJSON* first = cJSON_GetArrayItem(urls, 0);
                if (cJSON_IsString(first) && first->valuestring) url = first->valuestring;
            }
        }
        cJSON_Delete(root);

        if (codec == "mp3" && transport == "raw" && !url.empty()) return true;
        url.clear();
        error = "MP3 stream is unavailable (subscription may be required)";
    }
    return false;
}
