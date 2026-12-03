#define main audio_preview_baseline_main
#include "audio_preview_codec_test.cpp"
#undef main

#include <QBuffer>
#include <QElapsedTimer>
#include <functional>

static bool waitUntil(const std::function<bool()> &condition)
{
    QElapsedTimer timer;
    timer.start();
    while (!condition() && timer.elapsed() < 2000)
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    return condition();
}

static bool require(bool condition, const char *what)
{
    if (!condition) std::fprintf(stderr, "%s\n", what);
    return condition;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    QGuiApplication::setApplicationDisplayName(QStringLiteral("Example app"));
    QQuickWindow window;
    window.show();
    window.requestActivate();
    PreviewPlayer player(QStringLiteral("."), QStringLiteral("."));
    PreviewSurface *surface = new PreviewSurface(window.contentItem());
    surface->setPlayer(&player);
    player.start();
    if (!require(runConfig.media_session.state && runConfig.media_session.metadata,
                 "media session host not registered")) return 1;

    uint32_t pixel = 0xff336699;
    std::thread sender([&] {
        runConfig.media_session.state(runConfig.media_session.user, 3, 2 | 16 | 32);
        runConfig.media_session.metadata(runConfig.media_session.user, "Song", "Artist", nullptr, &pixel, 1, 1);
        pixel = 0;
    });
    sender.join();
    if (!require(waitUntil([&] { return player.mediaTitle() == QLatin1String("Song"); }),
                 "threaded media update not delivered") ||
        !require(player.mediaArtist() == QLatin1String("Artist") && player.mediaCanToggle() &&
                 player.mediaCanNext() && player.mediaCanPrevious(),
                 "media state and actions incorrect")) return 1;
    const QByteArray png = QByteArray::fromBase64(player.mediaArt().mid(QStringLiteral("data:image/png;base64,").size()).toLatin1());
    const QImage art = QImage::fromData(png, "PNG");
    if (!require(!art.isNull() && art.pixel(0, 0) == 0xff336699, "artwork was not copied")) return 1;
    keys.clear();
    player.mediaToggle();
    player.mediaNext();
    player.mediaPrevious();
    if (!require(keys == std::vector<int>({127, -127, 87, -87, 88, -88}), "media keys not delivered")) return 1;
    keys.clear();
    runConfig.media_session.state(runConfig.media_session.user, 3, 2 | 32);
    player.mediaPrevious();
    if (!require(keys.empty(), "stale previous action was delivered")) return 1;
    if (!require(waitUntil([&] { return !player.mediaCanPrevious(); }),
                 "removed previous action remained available")) return 1;
    runConfig.media_session.state(runConfig.media_session.user, 0, 512 | 16 | 32);
    if (!require(waitUntil([&] { return player.mediaState() == 0; }) &&
                 player.mediaTitle().isEmpty() && !player.mediaCanToggle() && !player.mediaCanNext() &&
                 !player.mediaCanPrevious(),
                 "inactive media session exposed stale data or actions")) return 1;
    runConfig.media_session.state(runConfig.media_session.user, 3, 2 | 32);
    if (!require(waitUntil([&] { return player.mediaState() == 3; }), "media session did not resume")) return 1;

    testShortcutsRunning = true;
    testShortcutSnapshot.generation = 1;
    testShortcutSnapshot.count = 1;
    std::strcpy(testShortcutSnapshot.labels[0], "Open item");
    if (!require(waitUntil([&] { return player.coverShortcuts().size() == 1; }),
                 "shortcut snapshot not published")) return 1;
    testShortcutSnapshot.generation = 2;
    testShortcutSnapshot.count = 0;
    player.activateCoverShortcut(0);
    if (!require(testShortcutToken == 0 && player.coverShortcuts().isEmpty(),
                 "removed shortcut was queued")) return 1;

    testShortcutSnapshot.generation = 3;
    testShortcutSnapshot.count = 1;
    if (!require(waitUntil([&] { return player.coverShortcuts().size() == 1; }),
                 "updated shortcut missing")) return 1;
    runIsActive = false;
    player.activateCoverShortcut(0);
    if (!require(testShortcutToken == 0 && waitUntil([&] { return player.coverShortcuts().isEmpty(); }),
                 "stopped process accepted a shortcut")) return 1;
    runIsActive = true;
    if (!require(waitUntil([&] { return player.coverShortcuts().size() == 1; }),
                 "shortcut did not return")) return 1;
    if (!require(waitUntil([&] { return window.isActive(); }), "test window did not activate")) return 1;
    player.activateCoverShortcut(0);
    if (!require(waitUntil([&] { return testShortcutStatus == MG_SHORTCUT_PENDING; }),
                 "shortcut not queued after window activation")) return 1;
    runIsActive = false;
    runConfig.on_exit(runConfig.user, 0, "ended");
    if (!require(waitUntil([&] { return player.status().contains(QStringLiteral("ended")); }) &&
                 player.mediaState() == 0 &&
                 player.coverShortcuts().isEmpty() && testShortcutStatus == MG_SHORTCUT_CANCELLED,
                 "ended process retained cover actions or pending shortcut")) return 1;
    const uint64_t previousToken = testShortcutToken;
    player.activateCoverShortcut(0);
    if (!require(testShortcutToken == previousToken, "ended process queued a shortcut")) return 1;
    PreviewPlayer preview(QStringLiteral("."), QStringLiteral("."));
    preview.setCloseOnBackGesture(true);
    preview.start();
    if (!require(preview.coverAppName() == QLatin1String("org.example.app"),
                 "preview used the manager name instead of APK metadata")) return 1;
    return 0;
}
