#include "audio_player.hpp"
#include "cover_image.hpp"
#include "network.hpp"
#include "offline_store.hpp"
#include "yandex_api.hpp"

#include <3ds.h>
#include <citro2d.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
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
std::string g_listTitle;
OfflineStore g_offline;
bool g_offlineView = false;

enum class Language { Ru, En };
enum class LibraryView { None, Playlists, Albums, Artist, WaveSettings, Downloads, Help };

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

class CoverCache {
public:
    const CoverImage* get(const Track& track) {
        if (m_thread && m_done.load()) finish();
        const std::string key = track.id.empty() ? track.coverUri : track.id;
        if (key.empty()) return nullptr;
        auto found = m_items.find(key);
        if (found != m_items.end()) return found->second.get();
        if (m_thread) return nullptr;

        std::unique_ptr<CoverImage> image(new CoverImage());
        CoverImage* result = image.get();
        m_items[key] = std::move(image);
        m_order.push_back(key);
        if (m_order.size() > 8) {
            m_items.erase(m_order.front());
            m_order.erase(m_order.begin());
        }
        m_taskTrack = track;
        m_taskImage = result;
        m_done = false;
        m_thread = threadCreate(loadEntry, this, 64 * 1024, 0x31, -1, false);
        return result;
    }

    void clear() {
        finish();
        m_items.clear();
        m_order.clear();
    }

private:
    static void loadEntry(void* argument) {
        CoverCache* cache = static_cast<CoverCache*>(argument);
        cache->m_taskImage->load(cache->m_taskTrack);
        cache->m_done = true;
    }

    void finish() {
        if (!m_thread) return;
        threadJoin(m_thread, U64_MAX);
        threadFree(m_thread);
        m_thread = nullptr;
    }

    std::map<std::string, std::unique_ptr<CoverImage>> m_items;
    std::vector<std::string> m_order;
    Track m_taskTrack;
    CoverImage* m_taskImage = nullptr;
    Thread m_thread = nullptr;
    std::atomic<bool> m_done{false};
};

CoverCache g_covers;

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
    ui.text(8, 211, 0.34f, MUTED, tr(language, "SELECT English  B Загрузки/Назад", "SELECT Русский  B Downloads/Back"));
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
    const std::string names[8] = {
        tr(language, "Моя волна", "My Wave"), tr(language, "Мне нравится", "Liked tracks"),
        tr(language, "Поиск", "Search"), tr(language, "Плейлисты", "Playlists"),
        tr(language, "Альбомы", "Albums"), tr(language, "Загрузки", "Downloads"),
        tr(language, "Настройки Волны", "My Wave settings"),
        tr(language, "Справка", "Help")
    };
    const std::string descriptions[8] = {
        tr(language, "Персональные рекомендации с продолжением", "Personal recommendations with continuation"),
        tr(language, "Все сохранённые треки", "All saved tracks"),
        tr(language, "Поиск по каталогу Яндекс Музыки", "Search the Yandex Music catalog"),
        tr(language, "Ваши плейлисты", "Your playlists"),
        tr(language, "Понравившиеся альбомы и исполнители", "Liked albums and artist pages"),
        tr(language, "Музыка на SD-карте без интернета", "Music on SD card without internet"),
        tr(language, "Настроение, разнообразие и язык", "Mood, diversity and language"),
        tr(language, "Все функции и управление по экранам", "All features and controls by screen")
    };
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), tr(language, "Яндекс Музыка 3DS", "Yandex Music 3DS"));
    ui.text(12, 48, 0.5f, TEXT, account);
    ui.text(12, 88, 0.62f, ACCENT, names[selected]);
    ui.text(12, 119, 0.4f, MUTED, descriptions[selected]);
    ui.text(12, 165, 0.45f, TEXT, tr(language, "A — открыть раздел", "A — open section"));
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    for (int i = 0; i < 8; ++i) {
        const float y = 12.0f + i * 24.0f;
        if (i == selected) C2D_DrawRectSolid(4, y - 2, 0.2f, 312, 24, PANEL);
        ui.text(12, y, 0.42f, i == selected ? ACCENT : TEXT, names[i]);
    }
    ui.text(8, 211, 0.34f, MUTED, tr(language, "A Открыть  B Аккаунт", "A Open  B Account"));
    ui.text(8, 226, 0.32f, MUTED, tr(language, "SELECT English  START Выход", "SELECT Русский  START Exit"));
    ui.end();
}

void renderItems(Ui& ui, const std::string& title, const std::vector<std::string>& names,
                 const std::vector<std::string>& subtitles, int selected, int scroll,
                 const std::string& status, Language language, const std::string& footer) {
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.55f, C2D_Color32(0, 0, 0, 0xff), title);
    if (selected >= 0 && selected < static_cast<int>(names.size())) {
        ui.text(12, 66, 0.62f, ACCENT, names[selected]);
        if (selected < static_cast<int>(subtitles.size())) ui.text(12, 104, 0.43f, TEXT, subtitles[selected]);
    }
    ui.text(12, 171, 0.43f, MUTED, tr(language, "A — открыть, B — назад", "A — open, B — back"));
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    for (int row = 0; row < 6; ++row) {
        const int index = scroll + row;
        if (index >= static_cast<int>(names.size())) break;
        const float y = 15.0f + row * 31.0f;
        if (index == selected) C2D_DrawRectSolid(4, y - 2, 0.2f, 312, 30, PANEL);
        ui.text(12, y, 0.42f, index == selected ? ACCENT : TEXT, names[index]);
        if (index < static_cast<int>(subtitles.size())) ui.text(16, y + 15, 0.32f, MUTED, subtitles[index]);
    }
    ui.text(8, 222, 0.34f, MUTED, footer);
    ui.end();
}

void renderHelp(Ui& ui, int page, const std::string& status, Language language) {
    static const char* russianTop[3] = {
        "A — играть / пауза\nY — поставить или снять лайк\nDL касанием — скачать трек\nB — остановить и вернуться\n↑↓ / ←→ — выбор трека",
        "A / Y — вход через телефон\nL — вход по OAuth-токену\nB — загрузки или назад\nSELECT — русский / английский\nSTART — выход",
        "A — открыть раздел\nY — обновить список\nX — исполнитель / удалить загрузку\nB — назад\nL / R — вкладки исполнителя"
    };
    static const char* englishTop[3] = {
        "A — play / pause\nY — like or unlike the track\nTouch DL — download track\nB — stop and go back\nArrows — select tracks",
        "A / Y — phone sign-in\nL — OAuth token sign-in\nB — downloads or back\nSELECT — Russian / English\nSTART — exit",
        "A — open section\nY — refresh list\nX — artist / delete download\nB — back\nL / R — artist tabs"
    };
    static const char* russianBottom[3] = {
        "↑ / ↓ — на один трек\n← / → — на шесть треков\n\nВо время загрузки DL музыка\nпродолжает играть.",
        "Телефон: открой ya.ru/device\nи введи код с экрана.\n\nЗагрузки доступны без входа.",
        "В настройках Волны:\n← / → — изменить значение\nA — сохранить\n\nB — назад"
    };
    static const char* englishBottom[3] = {
        "Up / down — one track\nLeft / right — six tracks\n\nDuring DL downloads, music\nkeeps playing.",
        "Phone: open ya.ru/device\nand enter the shown code.\n\nDownloads work without sign-in.",
        "In My Wave settings:\nLeft / right — change value\nA — save\n\nB — back"
    };
    const std::string titles[3] = {tr(language, "Воспроизведение", "Playback"), tr(language, "Авторизация", "Sign-in"), tr(language, "Разделы", "Library screens")};
    ui.begin();
    C2D_SceneBegin(ui.top);
    C2D_DrawRectSolid(0, 0, 0.2f, 400, 32, ACCENT);
    ui.text(12, 5, 0.5f, C2D_Color32(0, 0, 0, 0xff), titles[page] + " " + std::to_string(page + 1) + "/3");
    ui.text(14, 49, 0.43f, TEXT, language == Language::Ru ? russianTop[page] : englishTop[page]);
    ui.text(12, 213, 0.4f, MUTED, status);
    C2D_SceneBegin(ui.bottom);
    ui.text(12, 24, 0.42f, TEXT, language == Language::Ru ? russianBottom[page] : englishBottom[page]);
    ui.text(8, 217, 0.35f, MUTED, tr(language, "L/R Страница  B Назад", "L/R Page  B Back"));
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
        const CoverImage* cover = g_covers.get(track);
        if (cover && cover->available()) cover->draw(12, 58);
        const float textX = cover && cover->available() ? 152.0f : 12.0f;
        ui.text(textX, 62, 0.55f, ACCENT, track.title);
        ui.text(textX, 91, 0.45f, TEXT, track.artist);
        const std::string state = player.paused() ? tr(language, "Пауза", "Paused") :
            (player.active() ? tr(language, "Воспроизведение", "Playing") : tr(language, "Загрузка", "Loading"));
        ui.text(textX, 122, 0.4f, MUTED, state + "  " + formatTime(player.currentSeconds()) +
            " / " + formatTime(player.durationSeconds()));
        ui.text(textX, 148, 0.36f, track.liked ? ACCENT : MUTED,
            track.liked ? tr(language, "В «Мне нравится»", "Liked") : tr(language, "Не отмечено", "Not liked"));
        C2D_DrawRectSolid(12, 190, 0.2f, 376, 8, PANEL);
        if (player.durationSeconds() > 0) {
            const float ratio = std::min(1.0f, static_cast<float>(player.currentSeconds()) / player.durationSeconds());
            C2D_DrawRectSolid(12, 190, 0.3f, 376 * ratio, 8, ACCENT);
        }
        ui.text(12, 204, 0.34f, MUTED, tr(language, "Буфер: ", "Buffer: ") +
            std::to_string(player.bufferedBytes() / 1024) + tr(language, " КБ", " KB"));
    } else if (!tracks.empty() && selected < static_cast<int>(tracks.size())) {
        const Track& track = tracks[selected];
        const CoverImage* cover = g_covers.get(track);
        if (cover && cover->available()) cover->draw(12, 58);
        const float textX = cover && cover->available() ? 152.0f : 12.0f;
        ui.text(textX, 62, 0.55f, ACCENT, track.title);
        ui.text(textX, 94, 0.45f, TEXT, track.artist);
        ui.text(textX, 125, 0.43f, MUTED, formatTime(track.durationSeconds));
        ui.text(textX, 158, 0.4f, MUTED, tr(language, "A — начать воспроизведение", "A — start playback"));
    } else {
        ui.text(12, 75, 0.5f, TEXT, tr(language, "Нет треков для отображения", "No tracks to display"));
        ui.text(12, 110, 0.4f, MUTED, tr(language, "B — вход в аккаунт", "B — account sign-in"));
    }
    ui.text(12, 213, 0.4f, MUTED, status);

    C2D_SceneBegin(ui.bottom);
    const std::string sectionTitle = !g_listTitle.empty() ? g_listTitle + " (" : waveMode ?
        tr(language, "Моя волна (", "My Wave (") : tr(language, "Мне нравится (", "Liked tracks (");
    ui.text(10, 5, 0.45f, ACCENT, sectionTitle + std::to_string(tracks.size()) + ")");
    if (nowPlaying >= 0 && !g_offlineView) ui.text(282, 5, 0.38f, ACCENT, "DL");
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
    ui.text(8, 211, 0.35f, MUTED, tr(language, "A Играть/Пауза  Y Лайк  DL Скачать", "A Play/Pause  Y Like  DL Download"));
    const std::string controls = g_offlineView ? tr(language, "A Играть X Удалить B Назад START Выход", "A Play X Delete B Back START Exit") :
        tr(language, "Y Обновить B Назад SELECT English START Выход", "Y Refresh B Back SELECT Русский START Exit");
    ui.text(8, 225, 0.31f, MUTED, controls);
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

struct DownloadRequest {
    YandexApi* api = nullptr;
    Track track;
    std::string error;
    std::atomic<bool> done{false};
    bool success = false;
    Thread thread = nullptr;

    static void entry(void* argument) {
        DownloadRequest* request = static_cast<DownloadRequest*>(argument);
        std::string url;
        if (request->api->getMp3Url(request->track, url, request->error)) {
            request->success = g_offline.download(request->track, url, request->error);
        }
        request->done = true;
    }

    bool start(YandexApi& api, const Track& selectedTrack) {
        if (thread) return false;
        this->api = &api;
        track = selectedTrack;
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
    DownloadRequest downloadRequest;
    bool trackRequestPending = false;
    bool downloadPending = false;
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
    LibraryView libraryView = LibraryView::None;
    LibraryView trackReturnView = LibraryView::None;
    std::vector<Playlist> playlists;
    std::vector<Album> albums;
    ArtistInfo artistInfo;
    WaveSettings waveSettings;
    bool artistAlbumsTab = false;
    int librarySelected = 0;
    int libraryScroll = 0;
    int helpPage = 0;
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

    g_offline.load();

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
        libraryView = LibraryView::None;
        trackReturnView = LibraryView::None;
        g_offlineView = false;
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

    auto prepareTracks = [&](const std::string& title, LibraryView returnView) {
        player.stop();
        homeScreen = false;
        g_offlineView = false;
        libraryView = LibraryView::None;
        trackReturnView = returnView;
        waveMode = false;
        nowPlaying = -1;
        tracks.clear();
        selected = 0;
        scroll = 0;
        g_listTitle = title;
        status = tr(language, "Загрузка треков...", "Loading tracks...");
        render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
    };

    auto openPlaylists = [&]() {
        homeScreen = false;
        libraryView = LibraryView::Playlists;
        librarySelected = 0;
        libraryScroll = 0;
        status = tr(language, "Загрузка плейлистов...", "Loading playlists...");
        renderItems(ui, tr(language, "Плейлисты", "Playlists"), {}, {}, 0, 0, status, language, "B Back");
        std::string error;
        if (!api.loadPlaylists(playlists, error)) status = error;
        else status = tr(language, "Готово", "Ready");
    };

    auto openAlbums = [&]() {
        homeScreen = false;
        libraryView = LibraryView::Albums;
        librarySelected = 0;
        libraryScroll = 0;
        status = tr(language, "Загрузка альбомов...", "Loading albums...");
        renderItems(ui, tr(language, "Альбомы", "Albums"), {}, {}, 0, 0, status, language, "B Back");
        std::string error;
        if (!api.loadLikedAlbums(albums, error)) status = error;
        else status = tr(language, "Готово", "Ready");
    };

    auto openArtist = [&](const std::string& artistId) {
        homeScreen = false;
        libraryView = LibraryView::Artist;
        librarySelected = 0;
        libraryScroll = 0;
        artistAlbumsTab = false;
        status = tr(language, "Загрузка исполнителя...", "Loading artist...");
        renderItems(ui, tr(language, "Исполнитель", "Artist"), {}, {}, 0, 0, status, language, "B Back");
        std::string error;
        if (!api.loadArtist(artistId, artistInfo, error)) status = error;
        else status = tr(language, "Готово", "Ready");
    };

    auto openWaveSettings = [&]() {
        homeScreen = false;
        libraryView = LibraryView::WaveSettings;
        librarySelected = 0;
        status = tr(language, "A — сохранить настройки", "A — save settings");
    };

    auto openHelp = [&]() {
        homeScreen = false;
        libraryView = LibraryView::Help;
        librarySelected = 0;
        status = tr(language, "L/R — страницы справки", "L/R — help pages");
    };

    auto openSearch = [&]() {
        const std::string query = inputText("", tr(language, "Поиск треков", "Search tracks"), false);
        if (query.empty()) return;
        prepareTracks(tr(language, "Поиск: ", "Search: ") + query, LibraryView::None);
        std::string error;
        if (!api.searchTracks(query, tracks, error)) status = error;
        else status = tracks.empty() ? tr(language, "Ничего не найдено", "Nothing found") : tr(language, "Готово", "Ready");
    };

    auto openDownloads = [&]() {
        player.stop();
        g_offline.load();
        g_offlineView = true;
        authScreen = false;
        tokenScreen = false;
        deviceScreen = false;
        homeScreen = false;
        libraryView = LibraryView::Downloads;
        trackReturnView = LibraryView::None;
        waveMode = false;
        nowPlaying = -1;
        tracks = g_offline.tracks;
        selected = 0;
        scroll = 0;
        g_listTitle = tr(language, "Загрузки", "Downloads");
        status = tracks.empty() ? tr(language, "Нет скачанных треков", "No downloaded tracks") : tr(language, "Офлайн-режим", "Offline mode");
    };

    auto openSection = [&](int section) {
        if (trackRequestPending) {
            status = tr(language, "Дождитесь текущего запроса", "Wait for the current request");
            return;
        }
        player.stop();
        homeScreen = false;
        g_offlineView = false;
        libraryView = LibraryView::None;
        trackReturnView = LibraryView::None;
        g_listTitle.clear();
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

    auto openPlaylist = [&](const Playlist& playlist) {
        prepareTracks(playlist.title, LibraryView::Playlists);
        std::string error;
        if (!api.loadPlaylistTracks(playlist, tracks, error)) status = error;
        else status = tracks.empty() ? tr(language, "Плейлист пуст", "Playlist is empty") : tr(language, "Готово", "Ready");
    };

    auto openAlbum = [&](const Album& album, LibraryView returnView) {
        prepareTracks(album.title, returnView);
        std::string error;
        if (!api.loadAlbumTracks(album.id, tracks, error)) status = error;
        else status = tracks.empty() ? tr(language, "Альбом пуст", "Album is empty") : tr(language, "Готово", "Ready");
    };

    auto openArtistTracks = [&]() {
        tracks = artistInfo.popularTracks;
        player.stop();
        homeScreen = false;
        g_offlineView = false;
        libraryView = LibraryView::None;
        trackReturnView = LibraryView::Artist;
        waveMode = false;
        nowPlaying = -1;
        selected = 0;
        scroll = 0;
        g_listTitle = artistInfo.name;
        status = tracks.empty() ? tr(language, "Нет популярных треков", "No popular tracks") : tr(language, "Готово", "Ready");
    };

    auto playTrack = [&](int index) {
        if (index < 0 || index >= static_cast<int>(tracks.size())) return;
        if (trackRequestPending) {
            status = tr(language, "Уже получаю ссылку на трек...", "Already requesting a track link...");
            return;
        }
        const std::string localPath = g_offline.localPath(tracks[index].id);
        if (!localPath.empty()) {
            player.stop();
            nowPlaying = index;
            selected = index;
            status = tr(language, "Локальное воспроизведение", "Local playback");
            if (!player.init() || !player.play(localPath, tracks[index].durationSeconds)) {
                status = tr(language, "Не удалось открыть локальный трек", "Could not open local track");
                nowPlaying = -1;
            }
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
        bool downloadTouch = false;
        if (down & KEY_TOUCH) {
            touchPosition touch;
            hidTouchRead(&touch);
            downloadTouch = touch.px >= 270 && touch.py <= 28;
        }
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
            if (down & KEY_B) {
                if (!readSession().empty()) refresh();
                else openDownloads();
            }
        } else if (libraryView != LibraryView::None) {
            int count = 0;
            if (libraryView == LibraryView::Playlists) count = static_cast<int>(playlists.size());
            else if (libraryView == LibraryView::Albums) count = static_cast<int>(albums.size());
            else if (libraryView == LibraryView::Artist) {
                count = static_cast<int>(artistAlbumsTab ? artistInfo.albums.size() : artistInfo.popularTracks.size());
            } else if (libraryView == LibraryView::WaveSettings) count = 3;
            else if (libraryView == LibraryView::Downloads) count = static_cast<int>(tracks.size());
            if (count > 0) {
                if (repeat & (KEY_DDOWN | KEY_CPAD_DOWN)) librarySelected = std::min(librarySelected + 1, count - 1);
                if (repeat & (KEY_DUP | KEY_CPAD_UP)) librarySelected = std::max(librarySelected - 1, 0);
                if (librarySelected < libraryScroll) libraryScroll = librarySelected;
                if (librarySelected >= libraryScroll + 6) libraryScroll = librarySelected - 5;
            }
            if (libraryView == LibraryView::WaveSettings && (down & (KEY_DLEFT | KEY_DRIGHT))) {
                const bool next = (down & KEY_DRIGHT) != 0;
                if (librarySelected == 0) {
                    static const char* values[] = {"all", "fun", "active", "calm", "sad"};
                    int index = 0;
                    for (int i = 0; i < 5; ++i) if (waveSettings.moodEnergy == values[i]) index = i;
                    waveSettings.moodEnergy = values[(index + (next ? 1 : 4)) % 5];
                } else if (librarySelected == 1) {
                    static const char* values[] = {"default", "favorite", "popular", "discover"};
                    int index = 0;
                    for (int i = 0; i < 4; ++i) if (waveSettings.diversity == values[i]) index = i;
                    waveSettings.diversity = values[(index + (next ? 1 : 3)) % 4];
                } else {
                    static const char* values[] = {"any", "russian", "not-russian"};
                    int index = 0;
                    for (int i = 0; i < 3; ++i) if (waveSettings.language == values[i]) index = i;
                    waveSettings.language = values[(index + (next ? 1 : 2)) % 3];
                }
            }
            if (down & KEY_A) {
                if (libraryView == LibraryView::Playlists && !playlists.empty()) openPlaylist(playlists[librarySelected]);
                else if (libraryView == LibraryView::Albums && !albums.empty()) openAlbum(albums[librarySelected], LibraryView::Albums);
                else if (libraryView == LibraryView::Artist) {
                    if (artistAlbumsTab && !artistInfo.albums.empty()) openAlbum(artistInfo.albums[librarySelected], LibraryView::Artist);
                    else if (!artistAlbumsTab) openArtistTracks();
                } else if (libraryView == LibraryView::Downloads && !tracks.empty()) {
                    playTrack(librarySelected);
                } else if (libraryView == LibraryView::WaveSettings) {
                    status = tr(language, "Сохранение настроек...", "Saving settings...");
                    std::string error;
                    if (api.setWaveSettings(waveSettings, error)) {
                        status = tr(language, "Настройки сохранены", "Settings saved");
                        homeScreen = true;
                        libraryView = LibraryView::None;
                    } else status = error;
                }
            }
            if (down & KEY_X) {
                if (libraryView == LibraryView::Albums && !albums.empty() &&
                    !albums[librarySelected].artistId.empty()) {
                    openArtist(albums[librarySelected].artistId);
                } else if (libraryView == LibraryView::Downloads && !tracks.empty() && !downloadPending) {
                    player.stop();
                    nowPlaying = -1;
                    if (g_offline.remove(tracks[librarySelected].id)) {
                        status = tr(language, "Загрузка удалена", "Download deleted");
                        tracks = g_offline.tracks;
                        librarySelected = std::max(0, std::min(librarySelected, static_cast<int>(tracks.size()) - 1));
                    } else status = tr(language, "Не удалось удалить загрузку", "Could not delete download");
                }
            }
            if (down & (KEY_L | KEY_R)) {
                if (libraryView == LibraryView::Artist) {
                    artistAlbumsTab = !artistAlbumsTab;
                    librarySelected = 0;
                    libraryScroll = 0;
                } else if (libraryView == LibraryView::Help) {
                    helpPage = (helpPage + ((down & KEY_R) ? 1 : 2)) % 3;
                }
            }
            if (down & KEY_Y) {
                if (libraryView == LibraryView::Playlists) openPlaylists();
                else if (libraryView == LibraryView::Albums) openAlbums();
            }
            if (down & KEY_B) {
                libraryView = LibraryView::None;
                homeScreen = true;
                status = tr(language, "Выберите раздел", "Choose a section");
            }
        } else if (homeScreen) {
            if (repeat & (KEY_DDOWN | KEY_CPAD_DOWN)) homeSelected = std::min(homeSelected + 1, 7);
            if (repeat & (KEY_DUP | KEY_CPAD_UP)) homeSelected = std::max(homeSelected - 1, 0);
            if (down & KEY_A) {
                if (homeSelected <= 1) openSection(homeSelected);
                else if (homeSelected == 2) openSearch();
                else if (homeSelected == 3) openPlaylists();
                else if (homeSelected == 4) openAlbums();
                else if (homeSelected == 5) openDownloads();
                else if (homeSelected == 6) openWaveSettings();
                else openHelp();
            }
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

                if (down & KEY_A) {
                    if (selected == nowPlaying && player.active()) player.togglePause();
                    else playTrack(selected);
                }
                if (down & KEY_X) player.togglePause();
            }
            if (((down & KEY_ZR) || downloadTouch) && !g_offlineView && nowPlaying >= 0 &&
                nowPlaying < static_cast<int>(tracks.size()) && player.active()) {
                const Track& track = tracks[nowPlaying];
                if (g_offline.contains(track.id)) {
                    status = tr(language, "Трек уже скачан", "Track is already downloaded");
                } else if (downloadPending) {
                    status = tr(language, "Загрузка уже выполняется", "Download is already running");
                } else if (downloadRequest.start(api, track)) {
                    downloadPending = true;
                    status = tr(language, "Загрузка трека на SD...", "Downloading track to SD...");
                } else {
                    status = tr(language, "Не удалось начать загрузку", "Could not start download");
                }
            }
            if (down & KEY_Y) {
                if (nowPlaying >= 0 && nowPlaying < static_cast<int>(tracks.size()) && player.active()) {
                    Track& track = tracks[nowPlaying];
                    const bool liked = !track.liked;
                    status = tr(language, "Обновление отметки «Мне нравится»...", "Updating like...");
                    std::string error;
                    if (api.setTrackLiked(track, liked, error)) {
                        track.liked = liked;
                        status = liked ? tr(language, "Добавлено в «Мне нравится»", "Added to liked tracks") :
                            tr(language, "Удалено из «Мне нравится»", "Removed from liked tracks");
                    } else status = error;
                } else if (trackReturnView == LibraryView::None) {
                    openSection(waveMode ? 0 : 1);
                }
            }
            if ((down & KEY_B) && !trackRequestPending) {
                player.stop();
                nowPlaying = -1;
                tracks.clear();
                libraryView = trackReturnView;
                trackReturnView = LibraryView::None;
                homeScreen = libraryView == LibraryView::None;
                if (g_offlineView && readSession().empty()) {
                    libraryView = LibraryView::None;
                    homeScreen = false;
                    authScreen = true;
                    g_offlineView = false;
                    status = tr(language, "Войдите в аккаунт Яндекса", "Sign in to your Yandex account");
                } else {
                    status = tr(language, "Выберите раздел", "Choose a section");
                }
                g_listTitle.clear();
                waveMode = false;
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

        if (downloadPending && downloadRequest.done.load()) {
            downloadPending = false;
            downloadRequest.finish();
            status = downloadRequest.success ? tr(language, "Трек скачан для офлайна", "Track downloaded for offline use") : downloadRequest.error;
        }

        if (deviceScreen) {
            renderDeviceLogin(ui, deviceLogin, status, language);
        } else if (tokenScreen) {
            renderTokenLogin(ui, tokenInput, status, language);
        } else if (authScreen) {
            renderAuth(ui, status, language);
        } else if (libraryView != LibraryView::None) {
            std::string title;
            std::vector<std::string> names;
            std::vector<std::string> subtitles;
            std::string footer = tr(language, "A Открыть  B Назад", "A Open  B Back");
            if (libraryView == LibraryView::Playlists) {
                title = tr(language, "Плейлисты", "Playlists");
                for (const Playlist& playlist : playlists) {
                    names.push_back(playlist.title);
                    subtitles.push_back(std::to_string(playlist.trackCount) + tr(language, " треков", " tracks"));
                }
            } else if (libraryView == LibraryView::Albums) {
                title = tr(language, "Альбомы", "Albums");
                footer = tr(language, "A Открыть  X Исполнитель  B Назад", "A Open  X Artist  B Back");
                for (const Album& album : albums) {
                    names.push_back(album.title);
                    subtitles.push_back(album.artist + (album.year ? " · " + std::to_string(album.year) : ""));
                }
            } else if (libraryView == LibraryView::Artist) {
                title = artistInfo.name;
                footer = tr(language, "L/R Вкладка  A Открыть  B Назад", "L/R Tab  A Open  B Back");
                if (artistAlbumsTab) {
                    for (const Album& album : artistInfo.albums) {
                        names.push_back(album.title);
                        subtitles.push_back(album.year ? std::to_string(album.year) : "");
                    }
                } else {
                    for (const Track& track : artistInfo.popularTracks) {
                        names.push_back(track.title);
                        subtitles.push_back(track.artist);
                    }
                }
            } else if (libraryView == LibraryView::WaveSettings) {
                title = tr(language, "Настройки Волны", "My Wave settings");
                names = {tr(language, "Настроение", "Mood and energy"), tr(language, "Разнообразие", "Diversity"), tr(language, "Язык", "Language")};
                subtitles = {waveSettings.moodEnergy, waveSettings.diversity, waveSettings.language};
                footer = tr(language, "←/→ Изменить  A Сохранить  B Назад", "Left/right Change  A Save  B Back");
            } else if (libraryView == LibraryView::Downloads) {
                title = tr(language, "Загрузки", "Downloads");
            }
            if (libraryView == LibraryView::Help) {
                renderHelp(ui, helpPage, status, language);
            } else if (libraryView == LibraryView::Downloads) {
                render(ui, tracks, librarySelected, libraryScroll, nowPlaying, account, status, player, language, false);
            } else {
                renderItems(ui, title, names, subtitles, librarySelected, libraryScroll, status, language, footer);
            }
        } else if (homeScreen) {
            renderHome(ui, account, homeSelected, status, language);
        } else {
            render(ui, tracks, selected, scroll, nowPlaying, account, status, player, language, waveMode);
        }
    }

    wipe(tokenInput);
    trackRequest.finish();
    downloadRequest.finish();
    player.stop();
    Network::shutdown();
    if (romfsReady) romfsExit();
    g_covers.clear();
    C2D_TextBufDelete(ui.textBuffer);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    return 0;
}
