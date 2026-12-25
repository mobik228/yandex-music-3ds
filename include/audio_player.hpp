#pragma once

#include <3ds.h>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();

    bool init();
    bool play(const std::string& url, int durationSeconds);
    void stop();
    void togglePause();

    bool active() const { return m_active.load(); }
    bool finished() const { return m_finished.load(); }
    bool failed() const { return m_failed.load(); }
    bool paused() const { return m_paused.load(); }
    int errorCode() const { return m_errorCode.load(); }
    int currentSeconds() const { return m_currentSeconds.load(); }
    int durationSeconds() const { return m_durationSeconds.load(); }
    size_t bufferedBytes() const { return m_totalDownloaded.load(); }

private:
    static constexpr size_t BUFFER_SIZE = 512 * 1024;
    static constexpr size_t WAVE_BUFFER_COUNT = 4;
    static constexpr size_t FRAMES_PER_BUFFER = 4096;

    std::string m_url;
    bool m_initialized = false;
    uint8_t* m_buffer = nullptr;
    size_t m_readPos = 0;
    size_t m_writePos = 0;
    size_t m_available = 0;
    LightLock m_lock;
    Thread m_downloadThread = nullptr;
    Thread m_decodeThread = nullptr;

    std::atomic<bool> m_stop{false};
    std::atomic<bool> m_active{false};
    std::atomic<bool> m_finished{false};
    std::atomic<bool> m_failed{false};
    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_downloadDone{false};
    std::atomic<int> m_errorCode{0};
    std::atomic<size_t> m_totalDownloaded{0};
    std::atomic<int> m_currentSeconds{0};
    std::atomic<int> m_durationSeconds{0};

    static void downloadEntry(void* argument);
    static void decodeEntry(void* argument);
    void downloadLoop();
    void decodeLoop();
    size_t writeStream(const uint8_t* data, size_t size);
    size_t readStream(uint8_t* data, size_t size);
};
