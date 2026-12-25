#include "audio_player.hpp"

#include "network.hpp"

#include <mpg123.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

AudioPlayer::AudioPlayer() {
    LightLock_Init(&m_lock);
}

AudioPlayer::~AudioPlayer() {
    stop();
    if (m_buffer) {
        free(m_buffer);
        m_buffer = nullptr;
    }
    if (m_initialized) {
        mpg123_exit();
        ndspExit();
    }
}

bool AudioPlayer::init() {
    if (m_initialized) return true;
    m_buffer = static_cast<uint8_t*>(malloc(BUFFER_SIZE));
    if (!m_buffer) return false;
    if (mpg123_init() != MPG123_OK || R_FAILED(ndspInit())) return false;

    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    ndspChnReset(0);
    ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
    ndspChnSetRate(0, 44100.0f);
    ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
    float mix[12] = {};
    mix[0] = 1.0f;
    mix[1] = 1.0f;
    ndspChnSetMix(0, mix);
    m_initialized = true;
    return true;
}

size_t AudioPlayer::writeStream(const uint8_t* data, size_t size) {
    size_t written = 0;
    while (written < size && !m_stop.load()) {
        LightLock_Lock(&m_lock);
        if (m_available == BUFFER_SIZE) {
            LightLock_Unlock(&m_lock);
            svcSleepThread(10'000'000);
            continue;
        }
        const size_t contiguous = std::min(BUFFER_SIZE - m_writePos, BUFFER_SIZE - m_available);
        const size_t bytes = std::min(contiguous, size - written);
        memcpy(m_buffer + m_writePos, data + written, bytes);
        m_writePos = (m_writePos + bytes) % BUFFER_SIZE;
        m_available += bytes;
        LightLock_Unlock(&m_lock);
        written += bytes;
        m_totalDownloaded += bytes;
    }
    return written;
}

size_t AudioPlayer::readStream(uint8_t* data, size_t size) {
    while (!m_stop.load()) {
        LightLock_Lock(&m_lock);
        if (m_available > 0) {
            const size_t bytes = std::min(std::min(size, m_available), BUFFER_SIZE - m_readPos);
            memcpy(data, m_buffer + m_readPos, bytes);
            m_readPos = (m_readPos + bytes) % BUFFER_SIZE;
            m_available -= bytes;
            LightLock_Unlock(&m_lock);
            return bytes;
        }
        const bool done = m_downloadDone.load();
        LightLock_Unlock(&m_lock);
        if (done) return 0;
        svcSleepThread(5'000'000);
    }
    return 0;
}

void AudioPlayer::downloadEntry(void* argument) {
    static_cast<AudioPlayer*>(argument)->downloadLoop();
}

void AudioPlayer::downloadLoop() {
    CURL* curl = curl_easy_init();
    if (!curl) {
        m_errorCode = -1;
        m_failed = true;
        m_downloadDone = true;
        return;
    }

    auto writeCallback = [](void* data, size_t size, size_t count, void* userData) -> size_t {
        AudioPlayer* player = static_cast<AudioPlayer*>(userData);
        return player->writeStream(static_cast<const uint8_t*>(data), size * count);
    };
    auto progressCallback = [](void* userData, curl_off_t, curl_off_t, curl_off_t, curl_off_t) -> int {
        return static_cast<AudioPlayer*>(userData)->m_stop.load() ? 1 : 0;
    };

    Network::configure(curl);
    curl_easy_setopt(curl, CURLOPT_URL, m_url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, this);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, progressCallback);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, this);
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT, 0L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_LIMIT, 1000L);
    curl_easy_setopt(curl, CURLOPT_LOW_SPEED_TIME, 20L);
    curl_easy_setopt(curl, CURLOPT_FAILONERROR, 1L);

    const CURLcode result = curl_easy_perform(curl);
    if (result != CURLE_OK && !m_stop.load()) {
        m_errorCode = static_cast<int>(result);
        m_failed = true;
    }
    curl_easy_cleanup(curl);
    m_downloadDone = true;
}

void AudioPlayer::decodeEntry(void* argument) {
    static_cast<AudioPlayer*>(argument)->decodeLoop();
}

void AudioPlayer::decodeLoop() {
    int error = MPG123_OK;
    mpg123_handle* mpg = mpg123_new(nullptr, &error);
    if (!mpg || mpg123_open_feed(mpg) != MPG123_OK) {
        if (mpg) mpg123_delete(mpg);
        m_errorCode = -2;
        m_failed = true;
        m_active = false;
        return;
    }

    constexpr size_t WAVE_BYTES = FRAMES_PER_BUFFER * sizeof(int16_t) * 2;
    int16_t* pcm = static_cast<int16_t*>(linearAlloc(WAVE_BYTES * WAVE_BUFFER_COUNT));
    if (!pcm) {
        mpg123_delete(mpg);
        m_errorCode = -3;
        m_failed = true;
        m_active = false;
        return;
    }

    ndspWaveBuf wave[WAVE_BUFFER_COUNT] = {};
    for (size_t i = 0; i < WAVE_BUFFER_COUNT; ++i) {
        wave[i].data_pcm16 = pcm + i * FRAMES_PER_BUFFER * 2;
        wave[i].status = NDSP_WBUF_DONE;
    }

    size_t currentBuffer = 0;
    uint64_t framesDecoded = 0;
    long sampleRate = 44100;
    int channels = 2;
    bool formatSet = false;
    bool ended = false;
    uint8_t feedBuffer[16384];

    while (m_totalDownloaded.load() < 32 * 1024 && !m_downloadDone.load() && !m_stop.load()) {
        svcSleepThread(10'000'000);
    }

    while (!m_stop.load()) {
        if (wave[currentBuffer].status != NDSP_WBUF_DONE) {
            svcSleepThread(2'000'000);
            continue;
        }

        size_t bytesDone = 0;
        const int readResult = mpg123_read(mpg, reinterpret_cast<unsigned char*>(wave[currentBuffer].data_pcm16),
                                           WAVE_BYTES, &bytesDone);
        if (readResult == MPG123_NEW_FORMAT || !formatSet) {
            int encoding = 0;
            if (mpg123_getformat(mpg, &sampleRate, &channels, &encoding) == MPG123_OK &&
                (encoding & MPG123_ENC_SIGNED_16)) {
                ndspChnSetRate(0, static_cast<float>(sampleRate));
                ndspChnSetFormat(0, channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
                formatSet = true;
            }
        }

        if (bytesDone > 0 && formatSet) {
            const size_t frames = bytesDone / (sizeof(int16_t) * channels);
            wave[currentBuffer].nsamples = frames;
            DSP_FlushDataCache(wave[currentBuffer].data_pcm16, bytesDone);
            ndspChnWaveBufAdd(0, &wave[currentBuffer]);
            currentBuffer = (currentBuffer + 1) % WAVE_BUFFER_COUNT;
            framesDecoded += frames;
            m_currentSeconds = static_cast<int>(framesDecoded / sampleRate);
        }

        if (readResult == MPG123_NEED_MORE) {
            const size_t bytes = readStream(feedBuffer, sizeof(feedBuffer));
            if (bytes > 0) {
                mpg123_feed(mpg, feedBuffer, bytes);
            } else if (m_downloadDone.load() || m_stop.load()) {
                ended = !m_stop.load() && !m_failed.load();
                break;
            }
        } else if (readResult == MPG123_DONE) {
            ended = true;
            break;
        } else if (readResult != MPG123_OK && readResult != MPG123_NEW_FORMAT && bytesDone == 0) {
            m_errorCode = 1000 + readResult;
            m_failed = true;
            break;
        }
    }

    while (!m_stop.load()) {
        bool busy = false;
        for (const ndspWaveBuf& buffer : wave) {
            if (buffer.status != NDSP_WBUF_DONE) {
                busy = true;
                break;
            }
        }
        if (!busy) break;
        svcSleepThread(10'000'000);
    }

    ndspChnReset(0);
    linearFree(pcm);
    mpg123_close(mpg);
    mpg123_delete(mpg);
    m_finished = ended;
    m_active = false;
}

bool AudioPlayer::play(const std::string& url, int durationSeconds) {
    if (!m_initialized) return false;
    stop();
    m_url = url;
    m_durationSeconds = durationSeconds;
    m_currentSeconds = 0;
    m_totalDownloaded = 0;
    m_downloadDone = false;
    m_finished = false;
    m_failed = false;
    m_errorCode = 0;
    m_paused = false;
    m_stop = false;
    m_readPos = 0;
    m_writePos = 0;
    m_available = 0;
    m_active = true;

    m_downloadThread = threadCreate(downloadEntry, this, 64 * 1024, 0x32, -1, false);
    m_decodeThread = threadCreate(decodeEntry, this, 64 * 1024, 0x2a, -1, false);
    if (!m_downloadThread || !m_decodeThread) {
        stop();
        return false;
    }
    return true;
}

void AudioPlayer::togglePause() {
    if (!m_active.load()) return;
    m_paused = !m_paused.load();
    ndspChnSetPaused(0, m_paused.load());
}

void AudioPlayer::stop() {
    if (!m_initialized) return;
    m_stop = true;
    m_paused = false;
    if (m_downloadThread) {
        threadJoin(m_downloadThread, U64_MAX);
        threadFree(m_downloadThread);
        m_downloadThread = nullptr;
    }
    if (m_decodeThread) {
        threadJoin(m_decodeThread, U64_MAX);
        threadFree(m_decodeThread);
        m_decodeThread = nullptr;
    }
    ndspChnReset(0);
    m_active = false;
}
