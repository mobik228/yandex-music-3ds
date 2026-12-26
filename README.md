# Yandex Music 3DS

**Неофициальный нативный клиент Яндекс Музыки для Nintendo 3DS**

**Unofficial native Yandex Music client for Nintendo 3DS**

[![Platform](https://img.shields.io/badge/platform-Nintendo%203DS-red)](#)
[![C++17](https://img.shields.io/badge/language-C%2B%2B17-blue)](#)
[![Localization](https://img.shields.io/badge/localization-RU%20%2F%20EN-success)](#)
[![Final release](https://img.shields.io/badge/final%20release-v0.2.3-brightgreen)](https://github.com/mobik228/yandex-music-3ds/releases/tag/v0.2.3)

**[Русский](#русский) · [English](#english)**

### Финальный релиз / Final release: v0.2.3

**[Скачать установочный ZIP / Download the installer ZIP](https://github.com/mobik228/yandex-music-3ds/releases/download/v0.2.3/yandex-music-3ds-v0.2.3.zip)**

---

## Русский

### О проекте

Приложение работает непосредственно на 3DS с кастомной прошивкой и подключается к Яндекс Музыке через Wi-Fi. Компьютер после установки не нужен.

> Текущая финальная версия — **v0.2.3**. Проект не связан с Яндексом и использует неофициальный API.

### Возможности

- **Моя волна** на современных Rotor-сессиях с автоматической загрузкой следующих партий.
- **Мне нравится** — все сохранённые треки с пакетной загрузкой по 100 и листанием по страницам.
- Поиск по каталогу, пользовательские плейлисты, альбомы и страницы исполнителей.
- Обложки с фоновой загрузкой и кэшем, расширенный экран воспроизведения и управление лайками.
- Настройки настроения, разнообразия и языка «Моей волны».
- Офлайн-загрузки на SD с метаданными, удалением и локальным воспроизведением.
- Потоковое воспроизведение MP3 с основным и резервным endpoint.
- Главное меню, пауза, переключение треков и автоматическое продолжение.
- Вход через телефон с поддержкой push-подтверждения и 2FA.
- Отдельный вход по OAuth-токену.
- Русский и английский интерфейс с сохранением выбора.
- HTTPS с обязательной проверкой сертификатов.
- Встроенная OpenDSP — дамп `dspfirm.cdc` не требуется.
- Фоновое получение MP3-ссылки без блокировки интерфейса.

### Требования

- Nintendo 3DS / 3DS XL / New 3DS / New 2DS с Luma3DS.
- Homebrew Launcher.
- SD-карта и подключение к Wi-Fi.
- Аккаунт Яндекс ID.
- Правильные дата и время на консоли — они необходимы для TLS и OAuth.
- Для части музыки может требоваться подписка Яндекс Плюс.

### Установка

1. Откройте каталог `dist/3ds/yandex-music/`.
2. Скопируйте `.3dsx` и `.smdh` на SD-карту:

```text
SD:/
└── 3ds/
    └── yandex-music/
        ├── yandex-music-3ds.3dsx
        └── yandex-music-3ds.smdh
```

3. Запустите **Yandex Music 3DS** через Homebrew Launcher.

### Вход в аккаунт

#### Через телефон — рекомендуется

1. На экране авторизации нажмите **A** или **Y**.
2. Откройте [ya.ru/device](https://ya.ru/device) на телефоне или компьютере.
3. Введите короткий код с экрана 3DS.
4. Подтвердите вход, включая push или второй фактор.

Код действует пять минут. После подтверждения приложение продолжит работу автоматически.

#### По OAuth-токену

1. На экране авторизации нажмите **L**.
2. Откройте [страницу Яндекс OAuth](https://oauth.yandex.ru/authorize?response_type=token&client_id=23cabbbdc6cd418abb4b39c32c41195d).
3. Разрешите доступ и скопируйте значение `access_token` из адресной строки.
4. На 3DS нажмите **A**, введите токен, затем нажмите **X**.

### Управление

#### Авторизация

| Кнопка | Действие |
| --- | --- |
| A / Y | Вход через телефон на `ya.ru/device` |
| L | Отдельный вход по OAuth-токену |
| A на экране токена | Открыть клавиатуру и изменить токен |
| X на экране токена | Подтвердить вход |
| B | Вернуться назад или открыть загрузки без аккаунта |

#### Главное меню и списки

| Кнопка | Действие |
| --- | --- |
| Вверх / вниз | Выбор раздела, плейлиста, альбома или трека |
| Влево / вправо в списке треков | Переход на 6 позиций назад / вперёд |
| A | Открыть раздел, плейлист, альбом или список популярных треков |
| Y | Обновить текущий раздел |
| B | Вернуться в предыдущий раздел или главное меню |

#### Воспроизведение

| Кнопка | Действие |
| --- | --- |
| A | Воспроизвести выбранный трек; повторное A ставит или снимает паузу |
| X | Пауза / продолжить — дополнительная кнопка |
| Y | Поставить или снять лайк у текущего трека |
| Касание **DL** | Скачать текущий трек на SD в фоне |
| B | Остановить трек и вернуться назад |

#### Альбомы и исполнители

| Кнопка | Действие |
| --- | --- |
| A на альбоме | Открыть треки альбома |
| X на альбоме | Открыть страницу исполнителя |
| L / R на странице исполнителя | Переключить популярные треки и альбомы |
| A на исполнителе | Открыть выбранный альбом или популярные треки |

#### Настройки Волны

| Кнопка | Действие |
| --- | --- |
| Вверх / вниз | Выбрать настроение, разнообразие или язык |
| Влево / вправо | Изменить значение |
| A | Сохранить настройки и сбросить текущую Rotor-сессию |
| B | Выйти без сохранения |

#### Загрузки и справка

| Кнопка | Действие |
| --- | --- |
| A на загрузке | Локальное воспроизведение MP3 без сети |
| X на загрузке | Удалить MP3 и метаданные с SD |
| L / R в справке | Переключить три страницы управления |
| B | Назад |

#### Общие кнопки

| Кнопка | Действие |
| --- | --- |
| SELECT | Переключить русский и английский |
| START | Выйти из приложения |

### Безопасность

- Приложение не запрашивает пароль Яндекс ID.
- После входа сохраняется только сессия в `sdmc:/3ds/yandex-music/session.dat`.
- Не публикуйте `session.dat` и OAuth-токен: они дают доступ к аккаунту Яндекс Музыки.
- Проверка SSL-сертификатов не отключается.

### Диагностика

| Проблема | Что проверить |
| --- | --- |
| Homebrew Launcher не открывается, `R0=C8804478` | Установите свежий `boot.3dsx` в корень SD |
| `SSL peer certificate ... was not OK` | Исправьте дату и время; в Rosalina выполните `Nullify user time offset` |
| Нет треков | Обновите раздел кнопкой Y и проверьте содержимое аккаунта на телефоне |
| Ошибка с числовым кодом | Сохраните фото экрана и код для диагностики |
| NetLoader | В Homebrew Launcher нажмите Y, затем выполните `send-to-3ds.bat IP_3DS` на ПК |

### Сборка

Установите [devkitPro](https://devkitpro.org/wiki/Getting_Started) с группой `3ds-dev` и пакетами `3ds-curl`, `3ds-mpg123`, `3ds-libjpeg-turbo`. Затем установите [OpenDSP](https://github.com/Cellenseres/OpenDSP):

```sh
git clone https://github.com/Cellenseres/OpenDSP.git
make -C OpenDSP/library install
```

В MSYS2 выполните:

```sh
make -j4
```

Результат:

```text
yandex-music-3ds.3dsx
yandex-music-3ds.smdh
```

---

## English

### About

A native homebrew client that connects directly from a Nintendo 3DS to Yandex Music over Wi-Fi. No computer is required after installation.

> The current final release is **v0.2.3**. This project is not affiliated with Yandex and uses an unofficial API.

### Features

- **My Wave** using modern Rotor sessions with automatic batch continuation.
- **Liked tracks** — all saved tracks with batches of 100 and page-based navigation.
- Catalog search, user playlists, albums and artist pages.
- Cover art with background loading and caching, an expanded playback screen and like management.
- Mood, diversity and language settings for My Wave.
- Offline SD downloads with metadata, deletion and local playback.
- MP3 playback with primary and fallback file-info endpoints.
- Main menu, pause, track switching and automatic playback continuation.
- Phone sign-in with push confirmation and 2FA support.
- Standalone OAuth token sign-in.
- Russian and English localization with persistent language selection.
- HTTPS with mandatory certificate verification.
- Embedded OpenDSP firmware — no `dspfirm.cdc` dump is required.
- Background MP3-link requests without blocking the user interface.

### Requirements

- A Nintendo 3DS-family console running Luma3DS.
- Homebrew Launcher.
- An SD card and a Wi-Fi connection.
- A Yandex ID account.
- Correct console date and time for TLS and OAuth.
- Yandex Plus may be required for some tracks.

### Installation

Copy the contents of `dist/3ds/yandex-music/` to `/3ds/yandex-music/` on the SD card:

```text
SD:/
└── 3ds/
    └── yandex-music/
        ├── yandex-music-3ds.3dsx
        └── yandex-music-3ds.smdh
```

Open **Yandex Music 3DS** from Homebrew Launcher.

### Sign-in

#### Phone — recommended

1. Press **A** or **Y** on the sign-in screen.
2. Open [ya.ru/device](https://ya.ru/device) on your phone or computer.
3. Enter the short code displayed on the 3DS.
4. Confirm the sign-in, including push confirmation or two-factor authentication.

The code expires after five minutes. The 3DS continues automatically after confirmation.

#### OAuth token

1. Press **L** on the sign-in screen.
2. Open the [Yandex OAuth page](https://oauth.yandex.ru/authorize?response_type=token&client_id=23cabbbdc6cd418abb4b39c32c41195d).
3. Allow access and copy the `access_token` value from the address bar.
4. Press **A** on the 3DS to enter the token, then press **X**.

### Controls

#### Sign-in

| Button | Action |
| --- | --- |
| A / Y | Phone sign-in at `ya.ru/device` |
| L | Standalone OAuth token sign-in |
| A on token screen | Open the keyboard and edit the token |
| X on token screen | Confirm sign-in |
| B | Go back or open downloads without an account |

#### Main menu and lists

| Button | Action |
| --- | --- |
| Up / down | Select a section, playlist, album or track |
| Left / right in track lists | Move 6 positions backward / forward |
| A | Open a section, playlist, album or popular-track list |
| Y | Refresh the current section |
| B | Return to the previous section or main menu |

#### Playback

| Button | Action |
| --- | --- |
| A | Play the selected track; press A again to pause or resume |
| X | Pause / resume — additional shortcut |
| Y | Like or unlike the current track |
| Touch **DL** | Download the current track to SD in the background |
| B | Stop playback and go back |

#### Albums and artists

| Button | Action |
| --- | --- |
| A on an album | Open album tracks |
| X on an album | Open the artist page |
| L / R on an artist page | Switch between popular tracks and albums |
| A on an artist page | Open the selected album or popular-track list |

#### My Wave settings

| Button | Action |
| --- | --- |
| Up / down | Select mood, diversity or language |
| Left / right | Change the value |
| A | Save settings and reset the current Rotor session |
| B | Leave without saving |

#### Downloads and help

| Button | Action |
| --- | --- |
| A on a download | Play the local MP3 without networking |
| X on a download | Delete the MP3 and metadata from SD |
| L / R in help | Switch between the three control pages |
| B | Back |

#### Global buttons

| Button | Action |
| --- | --- |
| SELECT | Switch between Russian and English |
| START | Exit the application |

### Security

- The application does not ask for your Yandex ID password.
- Only the session is stored in `sdmc:/3ds/yandex-music/session.dat`.
- Never share `session.dat` or your OAuth token: they grant access to your Yandex Music account.
- SSL certificate verification is always enabled.

### Troubleshooting

| Problem | What to check |
| --- | --- |
| Homebrew Launcher fails with `R0=C8804478` | Install a fresh `boot.3dsx` in the SD root |
| `SSL peer certificate ... was not OK` | Correct the date/time and use `Nullify user time offset` in Rosalina |
| Missing tracks | Press Y to refresh and check the account on another device |
| Numeric playback error | Keep a photo of the screen and the error code for diagnostics |
| NetLoader | Press Y in Homebrew Launcher, then run `send-to-3ds.bat 3DS_IP` on Windows |

### Building

Install [devkitPro](https://devkitpro.org/wiki/Getting_Started) with the `3ds-dev` group and the `3ds-curl`, `3ds-mpg123`, `3ds-libjpeg-turbo` packages. Then install [OpenDSP](https://github.com/Cellenseres/OpenDSP):

```sh
git clone https://github.com/Cellenseres/OpenDSP.git
make -C OpenDSP/library install
```

In MSYS2, run:

```sh
make -j4
```

The build produces `yandex-music-3ds.3dsx` and `yandex-music-3ds.smdh`.

---

### Dependencies / Зависимости

devkitARM, libctru, Citro2D/Citro3D, libcurl, mbedTLS, mpg123, OpenDSP, libjpeg-turbo and cJSON.

Yandex names and trademarks belong to their respective owners. / Названия и товарные знаки Яндекса принадлежат их правообладателям.
