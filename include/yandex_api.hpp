#pragma once

#include <string>
#include <vector>

struct Track {
    std::string id;
    std::string title;
    std::string artist;
    std::string artistId;
    std::string albumId;
    std::string coverUri;
    int durationSeconds = 0;
    bool liked = false;
};

struct Playlist {
    std::string uid;
    std::string kind;
    std::string title;
    int trackCount = 0;
};

struct Album {
    std::string id;
    std::string title;
    std::string artist;
    std::string artistId;
    std::string coverUri;
    int year = 0;
};

struct ArtistInfo {
    std::string id;
    std::string name;
    std::vector<Track> popularTracks;
    std::vector<Album> albums;
};

struct WaveSettings {
    std::string moodEnergy = "all";
    std::string diversity = "default";
    std::string language = "any";
};

struct DeviceLogin {
    std::string deviceCode;
    std::string userCode;
    std::string verificationUrl;
    int interval = 5;
    int expiresIn = 300;
};

class YandexApi {
public:
    bool startDeviceLogin(DeviceLogin& login, std::string& error);
    bool pollDeviceLogin(const DeviceLogin& login, std::string& token, bool& pending, std::string& error);
    bool init(const std::string& token, std::string& error);
    bool loadLikedTracks(std::vector<Track>& tracks, std::string& error);
    bool loadWaveTracks(const std::vector<std::string>& queue, std::vector<Track>& tracks, std::string& error);
    bool searchTracks(const std::string& query, std::vector<Track>& tracks, std::string& error);
    bool loadPlaylists(std::vector<Playlist>& playlists, std::string& error);
    bool loadPlaylistTracks(const Playlist& playlist, std::vector<Track>& tracks, std::string& error);
    bool loadLikedAlbums(std::vector<Album>& albums, std::string& error);
    bool loadAlbumTracks(const std::string& albumId, std::vector<Track>& tracks, std::string& error);
    bool loadArtist(const std::string& artistId, ArtistInfo& artist, std::string& error);
    bool setTrackLiked(const Track& track, bool liked, std::string& error);
    bool setWaveSettings(const WaveSettings& settings, std::string& error);
    bool getMp3Url(const Track& track, std::string& url, std::string& error);
    void setLanguage(const std::string& language) { m_language = language == "en" ? "en" : "ru"; }
    const std::string& accountName() const { return m_accountName; }
    const std::string& accountUid() const { return m_accountUid; }

private:
    bool loadTrackDetails(const std::vector<std::string>& ids, std::vector<Track>& tracks, std::string& error);

    std::string m_token;
    std::string m_accountUid;
    std::string m_accountName;
    std::string m_language = "ru";
    std::string m_waveSessionId;
};
