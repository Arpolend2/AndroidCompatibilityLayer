# AndroidCompatibilityLayer

**Порт проекта [Megler](https://github.com/Computershik73/megler-w10m) под ОС Аврора. Автор оригинального проекта — [Илья Высоцкий (Computershik73)](https://github.com/Computershik73).**

Добавляйте Android-приложения в библиотеку, настраивайте разрешения и создавайте самостоятельные RPM.

Проект экспериментальный: совместимость приложений не гарантируется. Подписи APK не проверяются, а полной изоляции Android-приложений нет — устанавливайте только доверенные файлы.

Лицензия: [GPL-3.0](LICENSE).

## Возможности на экране

![Библиотека APK](docs/images/acl-library.png)

![Отдельные окна Android-приложений](docs/images/acl-windows.png)

![Каталог приложений Aurora Store](docs/images/acl-store.png)

## Что нового в 0.4.0

- Новая GPU-сцена и оптимизации отрисовки.
- Нативные элементы интерфейса и системные иконки Авроры для части Android-контролов.
- Предпросмотр предыдущего экрана при жесте «Назад».
- Системный WebView Авроры для Android-приложений.
- Улучшения ввода, меню, навигации и совместимости приложений.
- Расширенная диагностика и сохранение журналов отдельных приложений.

Некоторые возможности ещё не проверены на устройстве; ограничения описаны ниже.

## Возможности

- Импорт APK, APKS и XAPK и создание самостоятельных RPM с выбором разрешений.
- Встроенный [Aurora Store](https://gitlab.com/AuroraOSS/AuroraStore) и необязательная интеграция с [microG](https://github.com/microg/GmsCore).
- GPU-отрисовка, системный WebView и интеграция с камерой, датчиками, Bluetooth, сетью и звуком.
- Проверка обновлений, обложка с быстрыми действиями и диагностический журнал.
- Сборки для ARM64 и ARMv7.

## Ограничения

- Поддерживаются не все приложения и Android API; работа системных мостов зависит от устройства и разрешений.
- Системный WebView и ARMv7 пока не полностью проверены на устройстве.
- Интеграция microG экспериментальная и не гарантирует работу всех Google API.
- Предпросмотр при жесте «Назад» может быть неточным и пока не учитывает `FLAG_SECURE`: защищённое содержимое может попасть в снимок.
- Журналы могут содержать личные данные, пути и сетевые адреса. Проверяйте их перед отправкой.

Подробности и известные ограничения приведены в [документации](aurora/README.md).

## Сборка

Подготовьте SQLite и Android runtime по [инструкции](aurora/README.md), затем откройте корневой `CMakeLists.txt` в Aurora IDE, выберите комплект Aurora SDK для архитектуры и версии ОС устройства, соберите и установите `ru.androidcompatibilitylayer.appmanager`. Для ARMv7 необходим отдельный runtime `armeabi-v7a` и соответствующий WebView; подробнее — в [инструкции по ARM-сборке](tools/aurora/README.md). Новые самостоятельные RPM используют общий Android runtime, устанавливаемый менеджером в `/usr/share/common/ru.androidcompatibilitylayer/appmanager/android-runtime`; совместимость проверяется по маркеру ABI. Старые RPM со встроенным runtime автоматически на общий не переключаются — для перехода их нужно заново создать и установить. Изменения самого лаунчера также требуют пересоздания самостоятельного RPM.

## Использованные проекты

### Основа и зависимости

Ниже перечислены выявленные компоненты; состав конкретного Android runtime также зависит от SDK-образа, поэтому список не исчерпывает его лицензионные уведомления.

- [Megler](https://github.com/Computershik73/megler-w10m) — основа проекта; автор — Илья Высоцкий.
- [Husk](https://github.com/Leviidev/Husk) — основа части Java framework; см. [уведомление](core/framework/NOTICE).
- [Android Open Source Project](https://source.android.com/) — компоненты Android runtime, включая libcore, Conscrypt, BoringSSL, ICU и Expat.
- Android runtime также содержит компоненты [OpenJDK](https://openjdk.org/), [Apache Harmony](https://harmony.apache.org/), [Apache Xalan](https://xalan.apache.org/), [Apache HttpComponents](https://hc.apache.org/), [Bouncy Castle](https://www.bouncycastle.org/), [OkHttp](https://github.com/square/okhttp) и [Netty](https://netty.io/).
- [FFmpeg](https://ffmpeg.org/) 8 — приватные библиотеки декодирования из форка [ffmpeg_aurora](https://gitflic.ru/project/timosh/ffmpeg_aurora), commit `b545fc0781c5312f867f8e548c0e24970e800a95`, LGPL 2.1+; к форку применяется патч droidmedia copy-back. Подробности, включая SHA-256 исходного архива, — в [документации интеграции](aurora/codec_audio_integration.md).
- [Rockchip MPP](https://github.com/rockchip-linux/mpp) — необязательная аппаратная декодировка на устройствах с совместимой системной библиотекой; библиотека загружается динамически и не поставляется с проектом.
- [zlib](https://zlib.net/) и [SQLite](https://sqlite.org/) — сжатие и база данных.
- [stb_vorbis](https://github.com/nothings/stb) и [minimp3](https://github.com/lieff/minimp3) — декодирование аудио; лицензия minimp3 находится [в репозитории](aurora/audio_minimp3_LICENSE.txt).
- [Qt](https://www.qt.io/) и [Aurora SDK](https://developer.auroraos.ru/) — интерфейс и интеграция с системными API; [OpenSSL](https://www.openssl.org/) используется для криптографических операций. EGL/GLES и WebView предоставляются системной средой.
- Корневые сертификаты основаны на хранилище [Mozilla](https://www.mozilla.org/) в виде набора [curl](https://curl.se/ca/cacert.pem); подробности — в `core/cacerts/README.md`.

### Благодарности

- [Никита Тимошников (@TimoshN)](https://github.com/TimoshN) — начальные варианты ARM-сборки и GPU/gralloc-передачи кадров для Авроры из [PR #1](https://github.com/Arpolend2/AndroidCompatibilityLayer/pull/1). Эти части были адаптированы и переработаны в порте; PR остаётся открытым.

Aurora Store и microG — отдельные проекты, которые можно установить через настройки менеджера; они не являются частью исходного кода порта. Android runtime также использует файлы из образа эмулятора Android SDK; происхождение и необходимые уведомления для этого набора требуют отдельной проверки. Ссылки в этом разделе не заменяют лицензионные уведомления.

Инструкции по сборке и подробные ограничения: [aurora/README.md](aurora/README.md). Оригинальный README Megler сохранён в [README.upstream.md](README.upstream.md).
