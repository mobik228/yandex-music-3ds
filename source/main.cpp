#include "audio_player.hpp"
#include "network.hpp"
#include "yandex_api.hpp"

#include <3ds.h>
#include <citro2d.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace {
constexpr u32 BACKGROUND = C2D_Color32(0x12, 0x12, 0x16, 0xff);
constexpr u32 PANEL = C2D_Color32(0x22, 0x22, 0x2a, 0xff);
constexpr u32 ACCENT = C2D_Color32(0xff, 0xcc, 0x00, 0xff);
constexpr u32 TEXT = C2D_Color32(0xff, 0xff, 0xff, 0xff);
constexpr u32 MUTED = C2D_Color32(0xa8, 0xa8, 0xb2, 0xff);
constexpr const char* SESSION_PATH = "sdmc:/3ds/yandex-music/session.dat";
constexpr const char* LANGUAGE_PATH = "sdmc:/3ds/yandex-music/language.txt";

enum class Language { Ru, En };

std::string tr(Language language, const char* russian, const char* english) {
    return language == Language::En ? english : russian;
}

void wipe(std::string& value) {
    if (value.empty()) return;
    volatile char* data = const_cast<char*>(value.data());
    for (size_t i = 0; i < value.size(); ++i) data[i] = 0;
    value.clear();
}

Language loadLanguage() {
    FILE* file = fopen(LANGUAGE_PATH, "rb");
    if (!file) return Language::Ru;
    char buffer[8] = {};
    fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    return std::string(buffer).find("en") == 0 ? Language::En : Language::Ru;
}

void saveLanguage(Language language) {
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/yandex-music", 0777);
    FILE* file = fopen(LANGUAGE_PATH, "wb");
    if (!file) return;
    fputs(language == Language::En ? "en\n" : "ru\n", file);
    fclose(file);
}

struct Ui {
    C3D_RenderTarget* top = nullptr;
    C3D_RenderTarget* bottom = nullptr;
    C2D_TextBuf textBuffer = nullptr;

    bool init() {
        gfxInitDefault();
        C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
        C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
        C2D_Prepare();
        top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
        bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
        textBuffer = C2D_TextBufNew(8192);
        return top && bottom && textBuffer;
    }

    void text(float x, float y, float scale, u32 color, const std::string& value) {
        if (value.empty()) return;
        C2D_Text text;
        C2D_TextParse(&text, textBuffer, value.c_str());
        C2D_TextOptimize(&text);
        C2D_DrawText(&text, C2D_WithColor, x, y, 0.5f, scale, scale, color);
    }

    void begin() {
        C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
        C2D_TextBufClear(textBuffer);
        C2D_TargetClear(top, BACKGROUND);
        C2D_TargetClear(bottom, BACKGROUND);
    }

    void end() {
        C3D_FrameEnd(0);
    }
};

std::string readSession() {
    FILE* file = fopen(SESSION_PATH, "rb");
    if (!file) return {};
    char buffer[257];
    const size_t size = fread(buffer, 1, sizeof(buffer) - 1, file);
    fclose(file);
    std::string token(buffer, size);
    const size_t begin = token.find_first_not_of(" \t\r\n");
    const size_t end = token.find_last_not_of(" \t\r\n");
    return begin == std::string::npos ? std::string() : token.substr(begin, end - begin + 1);
}

void saveSession(const std::string& token) {
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/yandex-music", 0777);
    FILE* file = fopen(SESSION_PATH, "wb");
    if (!file) return;
    fwrite(token.data(), 1, token.size(), file);
    fputc('\n', file);
    fclose(file);
}

std::string inputText(const std::string& initial, const std::string& hint, bool password) {
    char output[256] = {};
    SwkbdState keyboard;
    swkbdInit(&keyboard, SWKBD_TYPE_NORMAL, 2, sizeof(output) - 1);
    swkbdSetHintText(&keyboard, hint.c_str());
    swkbdSetInitialText(&keyboard, initial.c_str());
    if (password) swkbdSetPasswordMode(&keyboard, SWKBD_PASSWORD_HIDE);
    const SwkbdButton button = swkbdInputText(&keyboard, output, sizeof(output));
    std::string result = button == SWKBD_BUTTON_CONFIRM ? output : initial;
    memset(output, 0, sizeof(output));
    return result;
}

std::string formatTime(int seconds) {
    if (seconds < 0) seconds = 0;
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "%d:%02d", seconds / 60, seconds % 60);
    return buffer;
}

void renderAuth(Ui& ui, const std::string& status, Language language) {
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), tr(language, "Яндекс Музыка 3DS", "Yandex Music 3DS"));
    ui.text(12, 49, 0.58f, TEXT, tr(language, "Вход в аккаунт", "Account sign-in"));
    ui.text(12, 88, 0.43f, ACCENT, tr(language, "Через телефон", "Sign in with your phone"));
    ui.text(12, 117, 0.38f, MUTED, tr(language, "Код на ya.ru/device, push и 2FA", "Code at ya.ru/device, push and 2FA"));
    ui.text(12, 158, 0.43f, TEXT, tr(language, "По OAuth-токену", "Using an OAuth token"));
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    C2D_DrawRectSolid(8, 30, 0.2f, 304, 62, PANEL);
    ui.text(16, 42, 0.48f, ACCENT, tr(language, "A / Y — через телефон", "A / Y — with your phone"));
    ui.text(16, 68, 0.34f, MUTED, tr(language, "Рекомендуется, пароль не нужен", "Recommended, no password required"));
    C2D_DrawRectSolid(8, 108, 0.2f, 304, 62, PANEL);
    ui.text(16, 120, 0.48f, TEXT, tr(language, "L — по OAuth-токену", "L — using an OAuth token"));
    ui.text(16, 146, 0.34f, MUTED, tr(language, "Отдельный способ входа", "Alternative sign-in method"));
    ui.text(8, 211, 0.34f, MUTED, tr(language, "SELECT English  B Назад", "SELECT Русский  B Back"));
    ui.end();
}

void renderDeviceLogin(Ui& ui, const DeviceLogin& login, const std::string& status, Language language) {
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), tr(language, "Вход через телефон", "Sign in with your phone"));
    ui.text(12, 48, 0.4f, TEXT, tr(language, "1. Откройте на телефоне или ПК:", "1. Open this page on your phone or PC:"));
    ui.text(12, 77, 0.45f, ACCENT, login.verificationUrl);
    ui.text(12, 112, 0.4f, TEXT, tr(language, "2. Введите этот код:", "2. Enter this code:"));
    ui.text(12, 140, 0.8f, ACCENT, login.userCode);
    ui.text(12, 177, 0.36f, MUTED, tr(language, "Подтверждение push и 2FA поддерживается.", "Push confirmation and 2FA are supported."));
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    ui.text(10, 35, 0.45f, TEXT, tr(language, "Пароль вводить не нужно.", "No password is required."));
    ui.text(10, 70, 0.38f, MUTED, tr(language, "После подтверждения вход", "After confirmation, sign-in"));
    ui.text(10, 92, 0.38f, MUTED, tr(language, "завершится автоматически.", "will complete automatically."));
    ui.text(8, 180, 0.37f, TEXT, tr(language, "B Отмена", "B Cancel"));
    ui.text(8, 207, 0.34f, MUTED, tr(language, "SELECT English", "SELECT Русский"));
    ui.end();
}

void renderTokenLogin(Ui& ui, const std::string& token, const std::string& status, Language language) {
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), tr(language, "Вход по OAuth-токену", "OAuth token sign-in"));
    ui.text(12, 46, 0.4f, TEXT, tr(language, "Откройте на телефоне или ПК:", "Open this page on your phone or PC:"));
    ui.text(12, 73, 0.32f, MUTED, "oauth.yandex.ru/authorize?response_type=token");
    ui.text(12, 91, 0.32f, MUTED, "&client_id=23cabbbdc6cd418abb4b39c32c41195d");
    ui.text(12, 121, 0.38f, TEXT, tr(language, "Разрешите доступ Яндекс Музыке.", "Allow access to Yandex Music."));
    ui.text(12, 147, 0.36f, MUTED, tr(language, "Скопируйте access_token из адресной строки.", "Copy access_token from the address bar."));
    ui.text(12, 180, 0.38f, MUTED, tr(language, "A — ввести токен, X — войти", "A — enter token, X — sign in"));
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    ui.text(10, 12, 0.43f, ACCENT, "OAuth token");
    C2D_DrawRectSolid(8, 40, 0.2f, 304, 58, PANEL);
    ui.text(16, 62, 0.43f, TEXT, std::string(token.size(), '*'));
    ui.text(8, 124, 0.37f, TEXT, tr(language, "A Изменить  X Войти", "A Edit  X Sign in"));
    ui.text(8, 155, 0.37f, MUTED, tr(language, "B Назад  SELECT English", "B Back  SELECT Русский"));
    ui.text(8, 199, 0.34f, MUTED, tr(language, "Токен нельзя никому передавать.", "Never share your token with anyone."));
    ui.end();
}

void renderHome(Ui& ui, const std::string& account, int selected, const std::string& status, Language language) {
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), tr(language, "Яндекс Музыка 3DS", "Yandex Music 3DS"));
    ui.text(12, 48, 0.5f, TEXT, account);
    ui.text(12, 88, 0.62f, ACCENT, tr(language, "Моя волна", "My Wave"));
    ui.text(12, 119, 0.4f, MUTED, tr(language, "Персональные рекомендации с продолжением", "Personal recommendations with automatic continuation"));
    ui.text(12, 165, 0.45f, TEXT, tr(language, "A — открыть раздел", "A — open section"));
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    const std::string names[2] = {tr(language, "Моя волна", "My Wave"), tr(language, "Мне нравится", "Liked tracks")};
    const std::string descriptions[2] = {
        tr(language, "Рекомендации и новые треки", "Recommendations and new tracks"),
        tr(language, "Твои сохранённые треки", "Your saved tracks")
    };
    for (int i = 0; i < 2; ++i) {
        const float y = 32.0f + i * 72.0f;
        C2D_DrawRectSolid(8, y, 0.2f, 304, 60, selected == i ? PANEL : BACKGROUND);
        ui.text(16, y + 7, 0.5f, selected == i ? ACCENT : TEXT, names[i]);
        ui.text(16, y + 33, 0.34f, MUTED, descriptions[i]);
    }
    ui.text(8, 211, 0.34f, MUTED, tr(language, "A Открыть  B Аккаунт", "A Open  B Account"));
    ui.text(8, 226, 0.32f, MUTED, tr(language, "SELECT English  START Выход", "SELECT Русский  START Exit"));
    ui.end();
}

void render(Ui& ui, const std::vector<Track>& tracks, int selected, int scroll,
            int nowPlaying, const std::string& account, const std::string& status,
            AudioPlayer& player, Language language, bool waveMode) {
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), tr(language, "Яндекс Музыка 3DS", "Yandex Music 3DS"));
    ui.text(12, 42, 0.45f, MUTED, account.empty() ? tr(language, "Неофициальный клиент", "Unofficial client") : account);

    if (nowPlaying >= 0 && nowPlaying < static_cast<int>(tracks.size())) {
        const Track& track = tracks[nowPlaying];
        ui.text(12, 72, 0.62f, ACCENT, track.title);
        ui.text(12, 102, 0.5f, TEXT, track.artist);
        const std::string state = player.paused() ? tr(language, "Пауза", "Paused") :
            (player.active() ? tr(language, "Воспроизведение", "Playing") : tr(language, "Загрузка", "Loading"));
        ui.text(12, 132, 0.45f, MUTED, state + "  " + formatTime(player.currentSeconds()) +
            " / " + formatTime(player.durationSeconds()));
        C2D_DrawRectSolid(12, 161, 0.2f, 376, 8, PANEL);
        if (player.durationSeconds() > 0) {
            const float ratio = std::min(1.0f, static_cast<float>(player.currentSeconds()) / player.durationSeconds());
            C2D_DrawRectSolid(12, 161, 0.3f, 376 * ratio, 8, ACCENT);
        }
        ui.text(12, 179, 0.4f, MUTED, tr(language, "Буфер: ", "Buffer: ") +
            std::to_string(player.bufferedBytes() / 1024) + tr(language, " КБ", " KB"));
    } else if (!tracks.empty() && selected < static_cast<int>(tracks.size())) {
        const Track& track = tracks[selected];
        ui.text(12, 72, 0.62f, ACCENT, track.title);
        ui.text(12, 104, 0.5f, TEXT, track.artist);
        ui.text(12, 135, 0.45f, MUTED, formatTime(track.durationSeconds));
        ui.text(12, 171, 0.45f, MUTED, tr(language, "A — начать воспроизведение", "A — start playback"));
    } else {
        ui.text(12, 75, 0.5f, TEXT, tr(language, "Нет треков для отображения", "No tracks to display"));
        ui.text(12, 110, 0.4f, MUTED, tr(language, "B — вход в аккаунт", "B — account sign-in"));
    }
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    const std::string sectionTitle = waveMode ? tr(language, "Моя волна (", "My Wave (") :
        tr(language, "Мне нравится (", "Liked tracks (");
    ui.text(10, 5, 0.45f, ACCENT, sectionTitle + std::to_string(tracks.size()) + ")");
    for (int row = 0; row < 6; ++row) {
        const int index = scroll + row;
        if (index >= static_cast<int>(tracks.size())) break;
        const float y = 29.0f + row * 29.0f;
        if (index == selected) C2D_DrawRectSolid(4, y - 2, 0.2f, 312, 28, PANEL);
        if (index == nowPlaying) C2D_DrawRectSolid(4, y - 2, 0.3f, 3, 28, ACCENT);
        const Track& track = tracks[index];
        ui.text(12, y, 0.43f, index == selected ? ACCENT : TEXT,
                std::to_string(index + 1) + ". " + track.title);
        ui.text(18, y + 13, 0.34f, MUTED, track.artist);
    }
    ui.text(8, 211, 0.35f, MUTED, tr(language, "A Играть  X Пауза  L/R Трек", "A Play  X Pause  L/R Track"));
    ui.text(8, 225, 0.31f, MUTED, tr(language, "Y Обновить B Назад SELECT English START Выход", "Y Refresh B Back SELECT Русский START Exit"));
    ui.end();
}

struct TrackRequest {
    YandexApi* api = nullptr;
    Track track;
    std::string url;
    std::string error;
    std::atomic<bool> done{false};
    bool success = false;
    Thread thread = nullptr;

    static void entry(void* argument) {
        TrackRequest* request = static_cast<TrackRequest*>(argument);
        request->success = request->api->getMp3Url(request->track, request->url, request->error);
        request->done = true;
    }

    bool start(YandexApi& api, const Track& selectedTrack) {
        if (thread) return false;
        this->api = &api;
        track = selectedTrack;
        url.clear();
        error.clear();
        success = false;
        done = false;
        thread = threadCreate(entry, this, 64 * 1024, 0x30, -1, false);
        return thread != nullptr;
    }

    void finish() {
        if (!thread) return;
        threadJoin(thread, U64_MAX);
        threadFree(thread);
        thread = nullptr;
    }
};
}

int main() {
    Ui ui;
    if (!ui.init()) return 1;
    Language language = loadLanguage();
    renderAuth(ui, tr(language, "Запуск: интерфейс", "Startup: interface"), language);
    AudioPlayer player;
    YandexApi api;
    TrackRequest trackRequest;
    bool trackRequestPending = false;
    std::vector<Track> tracks;
    std::string account;
    std::string status = tr(language, "Инициализация...", "Initializing...");
    std::string tokenInput;
    bool authScreen = false;
    bool tokenScreen = false;
    bool deviceScreen = false;
    DeviceLogin deviceLogin;
    uint64_t devicePollAt = 0;
    uint64_t deviceExpiresAt = 0;
    bool deviceFailed = false;
    bool homeScreen = false;
    bool waveMode = false;
    int homeSelected = 0;
    int selected = 0;
    int scroll = 0;
    int nowPlaying = -1;

    renderAuth(ui, tr(language, "Запуск: RomFS", "Startup: RomFS"), language);
    const Result romfsResult = romfsInit();
    const bool romfsReady = R_SUCCEEDED(romfsResult);
    if (!romfsReady) status = tr(language, "Не удалось открыть ресурсы приложения", "Could not open application resources");
    renderAuth(ui, tr(language, "Запуск: сеть", "Startup: network"), language);
    if (!Network::init()) status = tr(language, "Не удалось инициализировать сеть", "Network initialization failed");

    auto refresh = [&]() {
        if (trackRequestPending) {
            status = tr(language, "Дождитесь текущего запроса", "Wait for the current request");
            return;
        }
        if (!romfsReady) {
            authScreen = true;
            status = tr(language, "Ошибка RomFS. Переустановите приложение", "RomFS error. Reinstall the application");
            return;
        }
        player.stop();
        homeScreen = false;
        nowPlaying = -1;
        tracks.clear();
        selected = 0;
        scroll = 0;
        account.clear();
        api.setLanguage(language == Language::En ? "en" : "ru");
        const std::string token = readSession();
        if (token.empty()) {
            authScreen = true;
            tokenScreen = false;
            deviceScreen = false;
            status = tr(language, "Войдите в аккаунт Яндекса", "Sign in to your Yandex account");
            return;
        }
        authScreen = false;
        tokenScreen = false;
        deviceScreen = false;
        status = tr(language, "Подключение к Яндекс Музыке...", "Connecting to Yandex Music...");
        render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
        std::string error;
        if (!api.init(token, error)) {
            status = error;
            return;
        }
        account = api.accountName();
        homeScreen = true;
        homeSelected = 0;
        waveMode = false;
        status = tr(language, "Выберите раздел", "Choose a section");
    };

    auto performTokenLogin = [&]() {
        if (tokenInput.empty()) {
            status = tr(language, "Введите OAuth-токен", "Enter your OAuth token");
            return;
        }
        saveSession(tokenInput);
        wipe(tokenInput);
        tokenScreen = false;
        refresh();
    };

    auto startDeviceLogin = [&]() {
        deviceScreen = true;
        deviceFailed = false;
        deviceLogin = DeviceLogin();
        status = tr(language, "Запрос кода у Яндекса...", "Requesting a code from Yandex...");
        renderDeviceLogin(ui, deviceLogin, status, language);
        std::string error;
        if (!api.startDeviceLogin(deviceLogin, error)) {
            deviceFailed = true;
            status = error;
            return;
        }
        devicePollAt = osGetTime() + static_cast<uint64_t>(deviceLogin.interval) * 1000;
        deviceExpiresAt = osGetTime() + static_cast<uint64_t>(deviceLogin.expiresIn) * 1000;
        status = tr(language, "Ожидание подтверждения...", "Waiting for confirmation...");
    };

    auto openSection = [&](int section) {
        if (trackRequestPending) {
            status = tr(language, "Дождитесь текущего запроса", "Wait for the current request");
            return;
        }
        player.stop();
        homeScreen = false;
        waveMode = section == 0;
        nowPlaying = -1;
        tracks.clear();
        selected = 0;
        scroll = 0;
        status = waveMode ? tr(language, "Запуск «Моей волны»...", "Starting My Wave...") :
            tr(language, "Загрузка списка «Мне нравится»...", "Loading liked tracks...");
        render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
        std::string error;
        bool success = false;
        if (waveMode) {
            success = api.loadWaveTracks({}, tracks, error);
        } else {
            success = api.loadLikedTracks(tracks, error);
        }
        if (!success) {
            status = error;
            return;
        }
        status = tracks.empty() ? tr(language, "В этом разделе пока нет треков", "No tracks in this section yet") :
            tr(language, "Готово", "Ready");
    };

    auto playTrack = [&](int index) {
        if (index < 0 || index >= static_cast<int>(tracks.size())) return;
        if (trackRequestPending) {
            status = tr(language, "Уже получаю ссылку на трек...", "Already requesting a track link...");
            return;
        }
        player.stop();
        nowPlaying = index;
        selected = index;
        status = tr(language, "Получение MP3-ссылки...", "Getting MP3 link...");
        if (!trackRequest.start(api, tracks[index])) {
            status = tr(language, "Не удалось создать сетевой поток", "Could not create network thread");
            nowPlaying = -1;
            return;
        }
        trackRequestPending = true;
    };

    auto advanceTrack = [&]() {
        const int next = nowPlaying + 1;
        if (next < static_cast<int>(tracks.size())) {
            playTrack(next);
            return;
        }
        if (!waveMode || tracks.empty()) {
            nowPlaying = -1;
            status = tr(language, "Конец списка", "End of list");
            return;
        }

        std::vector<std::string> queue;
        for (const Track& track : tracks) {
            queue.push_back(track.albumId.empty() ? track.id : track.id + ":" + track.albumId);
        }
        std::vector<Track> nextBatch;
        std::string error;
        status = tr(language, "Загрузка следующих треков Волны...", "Loading the next My Wave tracks...");
        render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
        if (api.loadWaveTracks(queue, nextBatch, error) && !nextBatch.empty()) {
            tracks.swap(nextBatch);
            nowPlaying = -1;
            selected = 0;
            scroll = 0;
            playTrack(0);
        } else {
            nowPlaying = -1;
            status = error.empty() ? tr(language, "Волна временно завершена", "My Wave is temporarily finished") : error;
        }
    };

    refresh();
    while (aptMainLoop()) {
        hidScanInput();
        const u32 down = hidKeysDown();
        const u32 repeat = hidKeysDownRepeat();
        if (down & KEY_START) break;

        if (down & KEY_SELECT) {
            language = language == Language::Ru ? Language::En : Language::Ru;
            saveLanguage(language);
            if (deviceScreen) {
            } else if (tokenScreen) {
                status = tr(language, "Введите токен из браузера", "Enter the token shown by your browser");
            } else if (authScreen) {
                status = tr(language, "Войдите в аккаунт Яндекса", "Sign in to your Yandex account");
            } else {
                refresh();
            }
        }

        if (deviceScreen) {
            if (down & KEY_B) {
                deviceScreen = false;
                deviceLogin = DeviceLogin();
                status = tr(language, "Войдите в аккаунт Яндекса", "Sign in to your Yandex account");
            }
            const uint64_t now = osGetTime();
            if (!deviceFailed && now >= deviceExpiresAt) {
                deviceFailed = true;
                status = tr(language, "Код истёк. Нажмите B и попробуйте снова", "Code expired. Press B and try again");
            }
            if (!deviceFailed && now >= devicePollAt) {
                devicePollAt = now + static_cast<uint64_t>(deviceLogin.interval) * 1000;
                std::string token;
                std::string error;
                bool pending = false;
                if (!api.pollDeviceLogin(deviceLogin, token, pending, error)) {
                    deviceFailed = true;
                    status = error;
                } else if (!pending) {
                    saveSession(token);
                    wipe(token);
                    deviceScreen = false;
                    refresh();
                }
            }
        } else if (tokenScreen) {
            if (down & KEY_A) {
                wipe(tokenInput);
                tokenInput = inputText(tokenInput, "OAuth token", true);
            }
            if (down & KEY_X) performTokenLogin();
            if (down & KEY_B) {
                wipe(tokenInput);
                tokenScreen = false;
                status = tr(language, "Войдите в аккаунт Яндекса", "Sign in to your Yandex account");
            }
        } else if (authScreen) {
            if (down & (KEY_A | KEY_Y)) startDeviceLogin();
            if (down & KEY_L) {
                tokenScreen = true;
                status = tr(language, "Введите токен из браузера", "Enter the token shown by your browser");
            }
            if ((down & KEY_B) && !readSession().empty()) refresh();
        } else if (homeScreen) {
            if (repeat & (KEY_DDOWN | KEY_CPAD_DOWN)) homeSelected = std::min(homeSelected + 1, 1);
            if (repeat & (KEY_DUP | KEY_CPAD_UP)) homeSelected = std::max(homeSelected - 1, 0);
            if (down & KEY_A) openSection(homeSelected);
            if (down & KEY_Y) refresh();
            if (down & KEY_B) {
                homeScreen = false;
                authScreen = true;
                status = tr(language, "Войдите в аккаунт Яндекса", "Sign in to your Yandex account");
            }
        } else {
            if (!tracks.empty()) {
                if (repeat & (KEY_DDOWN | KEY_CPAD_DOWN)) {
                    selected = std::min(selected + 1, static_cast<int>(tracks.size()) - 1);
                }
                if (repeat & (KEY_DUP | KEY_CPAD_UP)) selected = std::max(selected - 1, 0);
                if (repeat & (KEY_DRIGHT | KEY_CPAD_RIGHT)) {
                    selected = std::min(selected + 6, static_cast<int>(tracks.size()) - 1);
                }
                if (repeat & (KEY_DLEFT | KEY_CPAD_LEFT)) selected = std::max(selected - 6, 0);
                if (selected < scroll) scroll = selected;
                if (selected >= scroll + 6) scroll = selected - 5;

                if (down & KEY_A) playTrack(selected);
                if (down & KEY_X) player.togglePause();
                if (down & KEY_L) playTrack((nowPlaying >= 0 ? nowPlaying : selected) - 1);
                if (down & KEY_R) {
                    if (nowPlaying >= 0) advanceTrack();
                    else playTrack(selected + 1);
                }
            }
            if (down & KEY_Y) openSection(waveMode ? 0 : 1);
            if ((down & KEY_B) && !trackRequestPending) {
                player.stop();
                nowPlaying = -1;
                tracks.clear();
                homeScreen = true;
                waveMode = false;
                status = tr(language, "Выберите раздел", "Choose a section");
            }

            if (nowPlaying >= 0 && !player.active()) {
                if (player.finished()) {
                    advanceTrack();
                } else if (player.failed()) {
                    status = tr(language, "Ошибка потока или декодера MP3, код: ", "Stream or MP3 decoder error, code: ") +
                        std::to_string(player.errorCode());
                }
            }
        }

        if (trackRequestPending && trackRequest.done.load()) {
            trackRequestPending = false;
            trackRequest.finish();
            if (!trackRequest.success) {
                status = trackRequest.error;
                nowPlaying = -1;
            } else {
                status = tr(language, "Запуск аудио...", "Starting audio...");
                render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
                if (!player.init()) {
                    status = tr(language, "Не удалось инициализировать аудио", "Audio initialization failed");
                    nowPlaying = -1;
                } else if (!player.play(trackRequest.url, trackRequest.track.durationSeconds)) {
                    status = tr(language, "Не удалось запустить плеер", "Could not start player");
                    nowPlaying = -1;
                } else {
                    status = tr(language, "Потоковое воспроизведение MP3", "Streaming MP3");
                }
            }
        }

        if (deviceScreen) {
            renderDeviceLogin(ui, deviceLogin, status, language);
        } else if (tokenScreen) {
            renderTokenLogin(ui, tokenInput, status, language);
        } else if (authScreen) {
            renderAuth(ui, status, language);
        } else if (homeScreen) {
            renderHome(ui, account, homeSelected, status, language);
        } else {
            render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
        }
    }

    wipe(tokenInput);
    trackRequest.finish();
    player.stop();
    Network::shutdown();
    if (romfsReady) romfsExit();
    C2D_TextBufDelete(ui.textBuffer);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
