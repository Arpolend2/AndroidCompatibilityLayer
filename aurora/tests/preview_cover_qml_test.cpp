#include <QBuffer>
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QImage>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickView>
#include <cstdio>

class CoverPlayer : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString coverAppName READ coverAppName CONSTANT)
    Q_PROPERTY(QString coverAppIcon READ coverAppIcon CONSTANT)
    Q_PROPERTY(QString mediaTitle READ mediaTitle NOTIFY mediaChanged)
    Q_PROPERTY(QString mediaArtist READ mediaArtist NOTIFY mediaChanged)
    Q_PROPERTY(QString mediaArt READ mediaArt NOTIFY mediaChanged)
    Q_PROPERTY(int mediaState READ mediaState NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaCanToggle READ mediaCanToggle NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaCanNext READ mediaCanNext NOTIFY mediaChanged)
    Q_PROPERTY(bool mediaCanPrevious READ mediaCanPrevious NOTIFY mediaChanged)
    Q_PROPERTY(bool showStatus READ showStatus NOTIFY mediaChanged)
    Q_PROPERTY(bool screenAwakeRequested READ screenAwakeRequested CONSTANT)
    Q_PROPERTY(QVariantList coverNotifications READ coverNotifications NOTIFY mediaChanged)
    Q_PROPERTY(QStringList coverShortcuts READ coverShortcuts NOTIFY mediaChanged)
public:
    QString coverAppName() const { return QStringLiteral("Example app"); }
    QString coverAppIcon() const { return QString(); }
    QString mediaTitle() const { return state ? QStringLiteral("Song") : QString(); }
    QString mediaArtist() const { return state ? QStringLiteral("Artist") : QString(); }
    QString mediaArt() const { return state ? art : QString(); }
    int mediaState() const { return state; }
    bool mediaCanToggle() const { return toggle; }
    bool mediaCanNext() const { return next; }
    bool mediaCanPrevious() const { return previous; }
    bool showStatus() const { return status; }
    bool screenAwakeRequested() const { return false; }
    QVariantList coverNotifications() const { return notifications; }
    QStringList coverShortcuts() const { return shortcuts; }
    Q_INVOKABLE void mediaToggle() { ++toggles; }
    Q_INVOKABLE void mediaNext() { ++skips; }
    Q_INVOKABLE void mediaPrevious() { ++previousSkips; }
    Q_INVOKABLE void activateCoverShortcut(int index) { lastShortcut = index; }
    Q_INVOKABLE QString coverShortcutIcon(int index) const { return shortcutIcons.value(index); }
    Q_INVOKABLE void reportCoverShortcutCount(int count) { reportedShortcuts = count; }
    bool toggle = false, next = false, previous = false, status = true;
    int state = 0, toggles = 0, skips = 0, previousSkips = 0, reportedShortcuts = -1;
    QString art;
    QStringList shortcuts;
    QStringList shortcutIcons;
    int lastShortcut = -1;
    QVariantList notifications;
signals:
    void mediaChanged();
};

static bool check(bool ok, const char *what)
{
    if (!ok) std::fprintf(stderr, "%s\n", what);
    return ok;
}

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    QGuiApplication app(argc, argv);
    CoverPlayer player;
    QQuickView view;
    view.rootContext()->setContextProperty("preview", &player);
    view.resize(540, 960);
    QFile source(QString::fromLocal8Bit(argv[1]));
    if (!check(source.open(QIODevice::ReadOnly), "cannot read Preview.qml")) return 1;
    const QByteArray qml = source.readAll();
    const int policyBegin = qml.indexOf("    readonly property bool showSystemCover:");
    const int policyEnd = qml.indexOf("    Component {\n        id: customCoverComponent", policyBegin);
    if (!check(policyBegin >= 0 && policyEnd > policyBegin, "cannot locate cover policy")) return 1;
    QQmlComponent policyComponent(view.engine());
    policyComponent.setData("import QtQuick 2.0\nQtObject {\n"
                            "    property var cover\n"
                            "    property Component customCoverComponent: Component { QtObject {} }\n"
                            "    readonly property bool coverIsNull: cover === null\n" +
                            qml.mid(policyBegin, policyEnd - policyBegin) + "\n}",
                            QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    QObject *policy = policyComponent.create(view.rootContext());
    if (!policy) std::fprintf(stderr, "%s\n", qPrintable(policyComponent.errorString()));
    if (!check(policy, "cover policy failed to instantiate")) return 1;
    auto systemCover = [&]() {
        QCoreApplication::processEvents();
        return policy->property("showSystemCover").toBool() &&
               policy->property("coverIsNull").toBool();
    };
    if (!check(!systemCover() && !policy->property("coverIsNull").toBool(),
               "not-running cover selected system preview")) return 1;
    player.status = false;
    emit player.mediaChanged();
    if (!check(systemCover(), "empty running cover did not select system preview")) return 1;
    player.state = 3;
    emit player.mediaChanged();
    if (!check(!systemCover() && !policy->property("coverIsNull").toBool(),
               "media did not restore custom cover")) return 1;
    player.state = 0;
    player.shortcuts = QStringList() << QStringLiteral("Open");
    emit player.mediaChanged();
    if (!check(systemCover(), "shortcut without suitable icon suppressed system preview")) return 1;
    player.shortcutIcons = QStringList() << QStringLiteral("image://theme/icon-cover-search");
    emit player.mediaChanged();
    if (!check(!systemCover(), "shortcut did not restore custom cover")) return 1;
    player.shortcuts.clear();
    player.shortcutIcons.clear();
    QVariantMap publicNotification;
    publicNotification.insert(QStringLiteral("title"), QStringLiteral("Public"));
    player.notifications.append(publicNotification);
    emit player.mediaChanged();
    if (!check(!systemCover(), "notification did not restore custom cover")) return 1;
    player.notifications.clear();
    emit player.mediaChanged();
    if (!check(systemCover(), "removing cover data did not restore system preview")) return 1;
    player.status = true;
    emit player.mediaChanged();
    if (!check(!systemCover(), "stopped process selected system preview")) return 1;
    delete policy;
    const int begin = qml.indexOf("        CoverBackground {");
    const int end = qml.indexOf("\n    }\n    AndroidFilePicker", begin);
    if (!check(begin >= 0 && end > begin, "cannot locate cover component")) return 1;
    QQmlComponent component(view.engine());
    component.setData("import QtQuick 2.0\nimport Sailfish.Silica 1.0\n" + qml.mid(begin, end - begin),
                      QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    QObject *cover = component.create(view.rootContext());
    if (!cover) std::fprintf(stderr, "%s\n", qPrintable(component.errorString()));
    if (!check(cover, "cover failed to instantiate")) return 1;
    QQuickItem *item = qobject_cast<QQuickItem *>(cover);
    QObject *title = cover->findChild<QObject *>(QStringLiteral("coverMediaTitle"));
    QObject *artist = cover->findChild<QObject *>(QStringLiteral("coverMediaArtist"));
    QObject *artwork = cover->findChild<QObject *>(QStringLiteral("coverArtwork"));
    QQuickItem *content = cover->findChild<QQuickItem *>(QStringLiteral("coverContent"));
    QObject *notificationTitle = cover->findChild<QObject *>(QStringLiteral("coverNotificationTitle"));
    QObject *notificationBody = cover->findChild<QObject *>(QStringLiteral("coverNotificationBody"));
    QObject *notificationProgress = cover->findChild<QObject *>(QStringLiteral("coverNotificationProgress"));
    QObject *three = cover->findChild<QObject *>(QStringLiteral("coverThreeActions"));
    QObject *two = cover->findChild<QObject *>(QStringLiteral("coverTwoActions"));
    QObject *one = cover->findChild<QObject *>(QStringLiteral("coverOneAction"));
    if (!check(item && content && title && artist && artwork && notificationTitle && notificationBody &&
               notificationProgress && three && two && one,
               "cover items missing")) return 1;
    if (!check(!cover->findChild<QObject *>(QStringLiteral("coverAppName")) &&
               !cover->findChild<QObject *>(QStringLiteral("coverMediaState")) &&
               title->property("text").toString().isEmpty() && !three->property("enabled").toBool() &&
               !two->property("enabled").toBool() && !one->property("enabled").toBool(),
               "empty cover showed unavailable data or actions")) return 1;
    player.shortcuts = QStringList() << QStringLiteral("Unknown");
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    if (!check(!one->property("enabled").toBool() && !two->property("enabled").toBool() &&
               !three->property("enabled").toBool() && player.reportedShortcuts == 0,
               "shortcut without suitable icon was shown")) return 1;
    player.shortcuts.clear();
    player.state = 3;
    player.toggle = true;
    player.next = true;
    QImage image(4, 4, QImage::Format_ARGB32);
    image.fill(Qt::red);
    QByteArray png;
    QBuffer buffer(&png);
    if (!check(buffer.open(QIODevice::WriteOnly) && image.save(&buffer, "PNG"), "cannot make test artwork")) return 1;
    player.art = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(png.toBase64());
    emit player.mediaChanged();
    QElapsedTimer wait;
    wait.start();
    while (artwork->property("status").toInt() != 1 && wait.elapsed() < 1000)
        QCoreApplication::processEvents();
    if (!check(title->property("text").toString() == QLatin1String("Song") &&
               artist->property("text").toString() == QLatin1String("Artist") &&
               artwork->property("status").toInt() == 1 &&
               two->property("enabled").toBool() && !three->property("enabled").toBool() &&
               !one->property("enabled").toBool(), "available media not displayed")) return 1;
    player.state = 2;
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    if (!check(!cover->findChild<QObject *>(QStringLiteral("coverAppName")) &&
               !cover->findChild<QObject *>(QStringLiteral("coverMediaState")) &&
               title->property("text").toString() == QLatin1String("Song") &&
               artist->property("text").toString() == QLatin1String("Artist"),
               "paused cover exposed app name or playback state")) return 1;
    player.state = 3;
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    QObject *toggleButton = cover->findChild<QObject *>(QStringLiteral("coverTwoFirst"));
    QObject *nextButton = cover->findChild<QObject *>(QStringLiteral("coverTwoSecond"));
    if (!check(toggleButton && nextButton &&
               QMetaObject::invokeMethod(toggleButton, "triggered") &&
               QMetaObject::invokeMethod(nextButton, "triggered") &&
               player.toggles == 1 && player.skips == 1, "cover actions not delivered")) return 1;
    player.previous = true;
    player.shortcuts = QStringList() << QStringLiteral("Shortcut");
    player.shortcutIcons = QStringList() << QStringLiteral("image://theme/icon-cover-search");
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    QObject *threeFirst = cover->findChild<QObject *>(QStringLiteral("coverThreeFirst"));
    QObject *threeSecond = cover->findChild<QObject *>(QStringLiteral("coverThreeSecond"));
    QObject *threeThird = cover->findChild<QObject *>(QStringLiteral("coverThreeThird"));
    if (!check(three->property("enabled").toBool() && !two->property("enabled").toBool() &&
               threeFirst && threeSecond && threeThird &&
               threeFirst->property("iconSource").toUrl().toString() ==
                   QLatin1String("image://theme/icon-cover-previous-song") &&
               threeSecond->property("iconSource").toUrl().toString() ==
                   QLatin1String("image://theme/icon-cover-pause") &&
               threeThird->property("iconSource").toUrl().toString() ==
                   QLatin1String("image://theme/icon-cover-next-song") &&
               QMetaObject::invokeMethod(threeFirst, "triggered") &&
               QMetaObject::invokeMethod(threeSecond, "triggered") &&
               QMetaObject::invokeMethod(threeThird, "triggered") &&
               player.previousSkips == 1 && player.toggles == 2 && player.skips == 2 &&
               player.lastShortcut == -1 && player.reportedShortcuts == 0,
               "three media actions not displayed or delivered")) return 1;
    for (const QSize size : {QSize(180, 300), QSize(300, 180)}) {
        item->setSize(size);
        QCoreApplication::processEvents();
        for (QObject *object : {artwork, title, artist}) {
            QQuickItem *label = qobject_cast<QQuickItem *>(object);
            const QPointF point = label->mapToItem(item, QPointF());
            if (!check(point.x() >= -0.5 && point.y() >= -0.5 &&
                       point.x() + label->width() <= item->width() + 0.5 &&
                       point.y() + label->height() <= item->height() + 0.5,
                       "three media actions cover text is outside its bounds")) return 1;
        }
        QQuickItem *imageItem = qobject_cast<QQuickItem *>(artwork);
        QQuickItem *titleItem = qobject_cast<QQuickItem *>(title);
        const QPointF imagePoint = imageItem->mapToItem(item, QPointF());
        const QPointF titlePoint = titleItem->mapToItem(item, QPointF());
        if (size.width() > size.height()) {
            if (!check(imagePoint.x() + imageItem->width() <= titlePoint.x() + 0.5 &&
                       imageItem->height() >= qMin(content->height(), content->width() * qreal(0.53)) - 0.5,
                       "landscape artwork not large and to the left")) return 1;
        } else if (!check(imagePoint.y() + imageItem->height() <= titlePoint.y() + 0.5,
                          "portrait artwork not above title")) return 1;
    }
    player.shortcuts.clear();
    player.shortcutIcons.clear();
    player.next = false;
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    if (!check(two->property("enabled").toBool() &&
               toggleButton->property("iconSource").toUrl().toString() ==
                   QLatin1String("image://theme/icon-cover-previous-song") &&
               QMetaObject::invokeMethod(toggleButton, "triggered") && player.previousSkips == 2,
               "previous media action not offered without next")) return 1;
    for (const QSize size : {QSize(180, 300), QSize(300, 180)}) {
        item->setSize(size);
        QCoreApplication::processEvents();
        for (QObject *object : {artwork, title, artist}) {
            QQuickItem *label = qobject_cast<QQuickItem *>(object);
            const QPointF point = label->mapToItem(item, QPointF());
            if (!check(point.x() >= -0.5 && point.y() >= -0.5 &&
                       point.x() + label->width() <= item->width() + 0.5 &&
                       point.y() + label->height() <= item->height() + 0.5,
                       "previous media cover text is outside its bounds")) return 1;
        }
    }
    player.toggle = false;
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    QObject *onlyButton = cover->findChild<QObject *>(QStringLiteral("coverOneFirst"));
    if (!check(one->property("enabled").toBool() && onlyButton &&
               onlyButton->property("iconSource").toUrl().toString() ==
                   QLatin1String("image://theme/icon-cover-previous-song") &&
               QMetaObject::invokeMethod(onlyButton, "triggered") && player.previousSkips == 3,
               "standalone previous media action not delivered")) return 1;
    player.toggle = true;
    player.next = true;
    player.previous = false;
    emit player.mediaChanged();
    for (const QSize size : {QSize(180, 300), QSize(300, 180)}) {
        item->setSize(size);
        QCoreApplication::processEvents();
        for (QObject *object : {artwork, title, artist}) {
            QQuickItem *label = qobject_cast<QQuickItem *>(object);
            const QPointF point = label->mapToItem(item, QPointF());
            if (!check(point.x() >= -0.5 && point.y() >= -0.5 &&
                       point.x() + label->width() <= item->width() + 0.5 &&
                       point.y() + label->height() <= item->height() + 0.5,
                       "cover text is outside its bounds")) return 1;
        }
    }
    player.toggle = false;
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    if (!check(!two->property("enabled").toBool() && one->property("enabled").toBool(),
               "unsupported toggle was offered")) return 1;
    player.toggle = true;
    player.shortcuts = QStringList() << QStringLiteral("Unknown") << QStringLiteral("Search")
                                     << QStringLiteral("Camera");
    player.shortcutIcons = QStringList() << QString() << QStringLiteral("image://theme/icon-cover-search")
                                         << QStringLiteral("image://theme/icon-cover-camera");
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    QObject *shortcutButton = cover->findChild<QObject *>(QStringLiteral("coverThreeThird"));
    QObject *legend = cover->findChild<QObject *>(QStringLiteral("coverShortcutLegend"));
    if (!check(three->property("enabled").toBool() && !two->property("enabled").toBool() &&
               legend && legend->property("visible").toBool() && shortcutButton &&
               shortcutButton->property("iconSource").toUrl().toString() ==
                   QLatin1String("image://theme/icon-cover-search") &&
               QMetaObject::invokeMethod(shortcutButton, "triggered") && player.lastShortcut == 1 &&
               player.reportedShortcuts == 1,
               "unmatched shortcut was shown, or matching shortcut not delivered")) return 1;
    for (const QSize size : {QSize(180, 300), QSize(300, 180)}) {
        item->setSize(size);
        QCoreApplication::processEvents();
        QQuickItem *legendItem = qobject_cast<QQuickItem *>(legend);
        const QPointF point = legendItem->mapToItem(item, QPointF());
        if (!check(point.y() >= -0.5 && point.y() + legendItem->height() <= item->height() + 0.5,
                   "media shortcut legend outside cover bounds")) return 1;
    }
    player.toggle = false;
    player.next = false;
    player.state = 0;
    player.shortcuts = QStringList() << QStringLiteral("Search") << QStringLiteral("Camera")
                                     << QStringLiteral("Settings");
    player.shortcutIcons = QStringList() << QStringLiteral("image://theme/icon-cover-search")
                                         << QStringLiteral("image://theme/icon-cover-camera")
                                         << QStringLiteral("image://theme/icon-cover-main-settings");
    emit player.mediaChanged();
    for (const QSize size : {QSize(180, 300), QSize(300, 180)}) {
        item->setSize(size);
        QCoreApplication::processEvents();
        QQuickItem *legendItem = qobject_cast<QQuickItem *>(legend);
        const QPointF point = legendItem->mapToItem(item, QPointF());
        if (!check(three->property("enabled").toBool() && player.reportedShortcuts == 3 && point.y() >= -0.5 &&
                   point.y() + legendItem->height() <= item->height() + 0.5,
                   "shortcut legend outside cover bounds")) return 1;
    }
    player.shortcuts.clear();
    player.shortcutIcons.clear();
    player.toggle = false;
    QVariantMap notification;
    notification.insert(QStringLiteral("title"), QStringLiteral("Public notification"));
    notification.insert(QStringLiteral("body"), QStringLiteral("Body"));
    notification.insert(QStringLiteral("progressMax"), 100);
    notification.insert(QStringLiteral("progress"), 30);
    notification.insert(QStringLiteral("indeterminate"), false);
    player.notifications.append(notification);
    player.state = 0;
    player.next = false;
    emit player.mediaChanged();
    QCoreApplication::processEvents();
    if (!check(notificationTitle->property("text").toString() == QLatin1String("Public notification"),
               "public notification not displayed")) return 1;
    for (const QSize size : {QSize(180, 300), QSize(300, 180)}) {
        item->setSize(size);
        notification.insert(QStringLiteral("body"), size.width() > size.height()
                            ? QStringLiteral("Landscape update") : QStringLiteral("Portrait update"));
        player.notifications[0] = notification;
        emit player.mediaChanged();
        QCoreApplication::processEvents();
        if (!check(notificationBody->property("text").toString() == notification.value("body").toString() &&
                   notificationProgress->property("visible").toBool(), "notification update missing")) return 1;
        for (QObject *object : {notificationTitle, notificationBody, notificationProgress}) {
            QQuickItem *element = qobject_cast<QQuickItem *>(object);
            const QPointF point = element->mapToItem(item, QPointF());
            if (!check(point.x() >= -0.5 && point.y() >= -0.5 &&
                       point.x() + element->width() <= item->width() + 0.5 &&
                       point.y() + element->height() <= item->height() + 0.5,
                       "notification is outside cover bounds")) return 1;
        }
    }
    delete cover;
    return 0;
}

#include "preview_cover_qml_test.moc"
