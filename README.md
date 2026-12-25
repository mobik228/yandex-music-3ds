# Yandex Music 3DS

Неофициальный нативный клиент Яндекс Музыки для Nintendo 3DS с кастомной прошивкой.

## Возможности

- Вход по логину и паролю Яндекс ID через экранную клавиатуру.
- Пароль не сохраняется; после входа на SD записывается только сессия.
- Просмотр первых 100 треков из «Мне нравится».
- Потоковое воспроизведение MP3, пауза и автоматический переход к следующему треку.
- Русский и английский интерфейс с сохранением выбора.
- HTTPS с проверкой сертификатов.

## Установка

Скопируйте содержимое `dist/3ds/yandex-music/` в `/3ds/yandex-music/` на SD-карте и запустите приложение через Homebrew Launcher. При первом запуске введите логин и пароль. Для воспроизведения музыки может потребоваться подписка Яндекс Плюс.

Если Яндекс запросит капчу, нажмите Y на экране входа: приложение покажет официальный адрес авторизации и поле для OAuth-токена. Этот способ используется только как запасной. Не публикуйте токен или `session.dat`: они дают доступ к аккаунту Яндекс Музыки.

## Управление

| Кнопка | Действие |
| --- | --- |
| Стрелки / Circle Pad | Выбор трека или поля входа |
| A | Воспроизвести / редактировать / подтвердить |
| X | Пауза / войти с экрана авторизации |
| L / R | Предыдущий / следующий трек |
| Y | Обновить список |
| B | Экран аккаунта / назад |
| SELECT | Переключить русский и английский |
| START | Выход |

## Сборка

Установите [devkitPro](https://devkitpro.org/wiki/Getting_Started) с группой `3ds-dev` и пакетами `3ds-curl`, `3ds-mpg123`. В MSYS2 выполните:

```sh
make -j4
```

Результат: `yandex-music-3ds.3dsx` и `yandex-music-3ds.smdh`.

Для беспроводного запуска включите NetLoader кнопкой Y в Homebrew Launcher и выполните `send-to-3ds.bat IP_3DS` на Windows.

## English

Unofficial native Yandex Music client for homebrew-enabled Nintendo 3DS. Sign in with your Yandex ID using the on-screen keyboard; passwords are never saved. Includes liked tracks, MP3 streaming, playback controls, and Russian/English localization. Press SELECT to change the language.

## Зависимости

Используются devkitARM, libctru, Citro2D/Citro3D, libcurl, mbedTLS, mpg123 и cJSON. Проект использует неофициальный API Яндекс Музыки и не связан с Яндексом.
