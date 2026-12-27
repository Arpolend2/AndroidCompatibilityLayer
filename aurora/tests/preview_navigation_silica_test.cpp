#include <QGuiApplication>
#include <QColor>
#include <QElapsedTimer>
#include <QMatrix4x4>
#include <QMetaMethod>
#include <QMouseEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFramebufferObject>
#include <QOpenGLFunctions>
#include <QQuickRenderControl>
#include <QQuickView>
#include <QQuickItem>
#include <QPointer>
#include <QQmlContext>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQmlExpression>
#include <QQmlError>
#include <QVariantMap>
#include <QTimer>
#include <QTouchDevice>
#include <QTouchEvent>
#include <QVector4D>
#include <cstdio>

#include "../preview_scene_transform.h"
#include "../preview_scene_command_model.h"
#include "../preview_scene_image_item.h"
#include "../preview_scene_path_item.h"
#include "../preview_scene_egl_texture.h"
#include "../preview_scene_composition.h"
#include "../preview_scene_segment.h"

class TestSurface : public QQuickItem {
    Q_OBJECT
    Q_PROPERTY(QObject *player MEMBER player)
    Q_PROPERTY(qreal edgeZoneWidth MEMBER edgeZoneWidth)
    Q_PROPERTY(int pageOrientation MEMBER pageOrientation)
    Q_PROPERTY(bool backPreview MEMBER backPreview)
public:
    TestSurface(QQuickItem *parent = nullptr) : QQuickItem(parent) {
        setAcceptedMouseButtons(Qt::LeftButton);
        ++created;
    }
    ~TestSurface() { ++destroyed; }
    QObject *player = nullptr;
    qreal edgeZoneWidth = 0;
    int pageOrientation = 0;
    bool backPreview = false;
    static int created;
    static int destroyed;
    int presses = 0;
    int touches = 0;
protected:
    void mousePressEvent(QMouseEvent *event) override { ++presses; event->accept(); }
    void touchEvent(QTouchEvent *event) override { if (event->type() == QEvent::TouchBegin) ++touches; event->accept(); }
};
int TestSurface::created = 0;
int TestSurface::destroyed = 0;

static bool checkingSceneTransition = false;
static int sceneTransitionWarnings = 0;
static int labelMessages = 0;
static int pageHeaderMessages = 0;
static int ownershipMessages = 0;
static int panelMessages = 0;
static int panelTextMessages = 0;
static int panelIconMessages = 0;
static int panelPressMessages = 0;
static int widgetBusyMessages = 0;
static int widgetProgressMessages = 0;
static int widgetProgressCircleMessages = 0;

static void captureSceneWarnings(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (checkingSceneTransition && type == QtWarningMsg &&
        message.contains(QStringLiteral("NativeSceneLayer.qml")) &&
        message.contains(QStringLiteral("Unable to assign [undefined]")))
        ++sceneTransitionWarnings;
    if (type == QtInfoMsg && message == QStringLiteral("Native scene: Silica Label active"))
        ++labelMessages;
    if (message.contains(QStringLiteral("Native scene: semantic PageHeader ready")))
        ++pageHeaderMessages;
    if (message.contains(QStringLiteral("Native scene: control text ownership linked")))
        ++ownershipMessages;
    if (message == QStringLiteral("Native scene: Aurora AppBar panel active")) ++panelMessages;
    if (message == QStringLiteral("Native scene: panel text themed")) ++panelTextMessages;
    if (message == QStringLiteral("Native scene: panel icon themed")) ++panelIconMessages;
    if (message == QStringLiteral("Native scene: panel press highlight active")) ++panelPressMessages;
    if (message == QStringLiteral("Native scene: Silica widget BusyIndicator active")) ++widgetBusyMessages;
    if (message == QStringLiteral("Native scene: Silica widget ProgressBar active")) ++widgetProgressMessages;
    if (message == QStringLiteral("Native scene: Silica widget ProgressCircle active")) ++widgetProgressCircleMessages;
    std::fprintf(stderr, "%s\n", qPrintable(message));
}

class TestPlayer : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool showStatus READ showStatus CONSTANT)
    Q_PROPERTY(bool startupFailed READ startupFailed CONSTANT)
    Q_PROPERTY(bool screenAwakeRequested READ screenAwakeRequested CONSTANT)
    Q_PROPERTY(QString coverAppIcon READ coverAppIcon CONSTANT)
    Q_PROPERTY(bool nativeSceneAvailable READ nativeSceneAvailable CONSTANT)
    Q_PROPERTY(int nativeSceneWidth READ nativeSceneWidth CONSTANT)
    Q_PROPERTY(int nativeSceneHeight READ nativeSceneHeight CONSTANT)
    Q_PROPERTY(bool coverUnlocked READ coverUnlocked CONSTANT)
    Q_PROPERTY(QVariantList coverNotifications READ coverNotifications CONSTANT)
    Q_PROPERTY(QStringList coverShortcuts READ coverShortcuts CONSTANT)
    Q_PROPERTY(QString mediaTitle READ mediaText CONSTANT)
    Q_PROPERTY(QString mediaArtist READ mediaText CONSTANT)
    Q_PROPERTY(QString mediaArt READ mediaText CONSTANT)
    Q_PROPERTY(int mediaState READ mediaState CONSTANT)
    Q_PROPERTY(bool mediaCanToggle READ mediaActionAvailable CONSTANT)
    Q_PROPERTY(bool mediaCanNext READ mediaActionAvailable CONSTANT)
    Q_PROPERTY(QString status READ status CONSTANT)
    Q_PROPERTY(int backGestureEdgeDp READ backGestureEdgeDp CONSTANT)
    Q_PROPERTY(bool closeOnBackGesture MEMBER closeOnBackGesture CONSTANT)
    Q_PROPERTY(bool backLeaveToManager MEMBER backLeaveToManager CONSTANT)
    Q_PROPERTY(bool hasBackPreview READ hasBackPreview NOTIFY backPreviewChanged)
    Q_PROPERTY(bool hasCurrentBackFrame READ hasCurrentBackFrame NOTIFY backPreviewChanged)
    Q_PROPERTY(bool androidUiOnly READ androidUiOnly NOTIFY backPreviewChanged)
    Q_PROPERTY(int backNavigationRootState READ backNavigationRootState WRITE setBackNavigationRootState
               NOTIFY backNavigationRootChanged)
    Q_PROPERTY(int orientationMask READ orientationMask WRITE setOrientationMask NOTIFY orientationMaskChanged)
    Q_PROPERTY(bool frameCaptureEnabled READ frameCaptureEnabled WRITE setFrameCaptureEnabled NOTIFY frameCaptureEnabledChanged)
    Q_PROPERTY(bool frameCapturePending READ frameCapturePending NOTIFY frameCaptureStatusChanged)
    Q_PROPERTY(QString frameCaptureStatus READ frameCaptureStatus NOTIFY frameCaptureStatusChanged)
public:
    bool showStatus() const { return false; }
    bool startupFailed() const { return false; }
    bool screenAwakeRequested() const { return false; }
    QString coverAppIcon() const { return QString(); }
    bool nativeSceneAvailable() const { return false; }
    int nativeSceneWidth() const { return 0; }
    int nativeSceneHeight() const { return 0; }
    Q_INVOKABLE void attachNativeSceneComposition(QObject *item)
    { composition = qobject_cast<PreviewSceneComposition *>(item); }
    Q_INVOKABLE void detachNativeSceneComposition(QObject *item)
    { if (composition == item) composition.clear(); }
    QPointer<PreviewSceneComposition> composition;
    bool coverUnlocked() const { return false; }
    QVariantList coverNotifications() const { return {}; }
    QStringList coverShortcuts() const { return {}; }
    QString mediaText() const { return QString(); }
    int mediaState() const { return 0; }
    bool mediaActionAvailable() const { return false; }
    Q_INVOKABLE QString coverShortcutIcon(int) const { return QString(); }
    Q_INVOKABLE void reportCoverShortcutCount(int) {}
    bool hasBackPreview() const { return m_hasBackPreview; }
    void setBackPreview(bool available) { m_hasBackPreview = available; emit backPreviewChanged(); }
    bool hasCurrentBackFrame() const { return m_currentBackFrame; }
    void setCurrentBackFrame(bool available) { m_currentBackFrame = available; emit backPreviewChanged(); }
    bool androidUiOnly() const { return m_androidUiOnly; }
    void setAndroidUiOnly(bool enabled) { m_androidUiOnly = enabled; emit backPreviewChanged(); }
    int backNavigationRootState() const { return m_backNavigationRootState; }
    void setBackNavigationRootState(int state)
    {
        if (m_backNavigationRootState == state) return;
        m_backNavigationRootState = state;
        emit backNavigationRootChanged();
    }
    QString status() const { return QString(); }
    int backGestureEdgeDp() const { return 32; }
    Q_INVOKABLE void back() { ++backs; }
    Q_INVOKABLE bool requestGestureBack() { ++backs; newFrame = false; return true; }
    Q_INVOKABLE bool minimizeAfterBack() { ++minimizes; emit windowDeactivationRequested(); return true; }
    Q_INVOKABLE void returnToManagerAfterBack() { ++managerReturns; }
    Q_INVOKABLE bool hasFrameAfterGestureBack() const { return newFrame; }
    Q_INVOKABLE void endGestureFrameWait() {}
    Q_INVOKABLE void close() { ++closes; }
    Q_INVOKABLE void closeToManager() { ++closes; }
    Q_INVOKABLE void captureFramePair() {}
    bool frameCaptureEnabled() const { return m_frameCaptureEnabled; }
    bool frameCapturePending() const { return false; }
    QString frameCaptureStatus() const { return QString(); }
    void setFrameCaptureEnabled(bool enabled)
    {
        if (m_frameCaptureEnabled == enabled) return;
        m_frameCaptureEnabled = enabled;
        emit frameCaptureEnabledChanged();
    }
    void frame(bool fresh) { newFrame = fresh; emit frameChanged(); }
    int backs = 0;
    int closes = 0;
    int minimizes = 0;
    int managerReturns = 0;
    bool hasWindowDeactivationHandler() const
    {
        return isSignalConnected(QMetaMethod::fromSignal(&TestPlayer::windowDeactivationRequested));
    }
    bool newFrame = false;
    bool closeOnBackGesture = false;
    bool backLeaveToManager = false;
    int orientationMask() const { return m_orientationMask; }
    void setOrientationMask(int mask)
    {
        if (m_orientationMask == mask) return;
        m_orientationMask = mask;
        emit orientationMaskChanged();
    }
signals:
    void frameChanged();
    void gestureBackResult(int result);
    void appBackgrounded();
    void windowDeactivationRequested();
    void backPreviewChanged();
    void backNavigationRootChanged();
    void orientationMaskChanged();
    void frameCaptureEnabledChanged();
    void frameCaptureStatusChanged();
private:
    int m_orientationMask = -1;
    int m_backNavigationRootState = 0;
    bool m_frameCaptureEnabled = false;
    bool m_currentBackFrame = false;
    bool m_hasBackPreview = false;
    bool m_androidUiOnly = false;
};

class TestPicker : public QObject {
    Q_OBJECT
public:
    Q_INVOKABLE void setUiReady(bool) {}
    Q_INVOKABLE void showFailed(const QString &) { ++failed; }
    Q_INVOKABLE void canceled(const QString &) { ++cancels; }
    Q_INVOKABLE void selected(const QString &, const QString &) {}
    void request() { emit showPicker(QStringLiteral("42"), QStringList() << QStringLiteral("*")); }
    int failed = 0;
    int cancels = 0;
signals:
    void showPicker(const QString &token, const QStringList &filters);
};

class TestDiagnostics : public QObject {
    Q_OBJECT
public:
    QString error = QStringLiteral("test write failure");
    QString overlay;
    Q_INVOKABLE QString standaloneDiagnosticFileError() const { return error; }
    Q_INVOKABLE QString overlayText() const { return overlay; }
};

class TestSplash : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool presented READ presented WRITE setPresented NOTIFY presentedChanged)
public:
    bool presented() const { return m_presented; }
    void setPresented(bool value) { m_presented = value; emit presentedChanged(); }
signals:
    void presentedChanged();
private:
    bool m_presented = false;
};

class TestRenderControl : public QQuickRenderControl {
public:
    explicit TestRenderControl(QWindow *host) : m_host(host) {}
    QWindow *renderWindow(QPoint *offset) override {
        if (offset) *offset = QPoint();
        return m_host;
    }
private:
    QWindow *m_host;
};

static int renderSemanticHeader(const char *qmlPath, TestPlayer *player, bool panelTest = false)
{
    const QByteArray output = qgetenv("ACL_TEST_OUTPUT_DIR");
    if (output.isEmpty()) {
        std::fprintf(stderr, "ACL_TEST_OUTPUT_DIR is required for the render test\n");
        return 1;
    }
    QOffscreenSurface surface;
    surface.create();
    QOpenGLContext context;
    if (!surface.isValid() || !context.create() || !context.makeCurrent(&surface)) {
        std::fprintf(stderr, "Offscreen OpenGL context unavailable\n");
        return 1;
    }
    QWindow host;
    TestRenderControl control(&host);
    QQuickWindow window(&control);
    window.setColor(Qt::transparent);
    QQmlEngine engine;
    engine.rootContext()->setContextProperty("preview", player);
    if (panelTest) {
        window.setProperty("_backgroundColor", QColor(Qt::black));
        window.setProperty("displayMode", 0);
        engine.rootContext()->setContextProperty("__silica_applicationwindow_instance", &window);
    }
    QQmlComponent component(&engine, QUrl::fromLocalFile(QString::fromLocal8Bit(qmlPath)));
    QQuickItem *scene = qobject_cast<QQuickItem *>(component.create());
    if (!scene || !player->composition) {
        std::fprintf(stderr, "Could not create native composition: %s\n", qPrintable(component.errorString()));
        delete scene;
        return 1;
    }
    scene->setParentItem(window.contentItem());
    scene->setProperty("sceneWidth", 480);
    scene->setProperty("sceneHeight", 800);
    scene->setProperty("available", true);
    PreviewSceneCommand title;
    title.type = PreviewSceneCommand::Text;
    title.identity << 1;
    title.text = QStringLiteral("Bandcamp");
    title.textX = 40;
    title.baseline = 70;
    title.fontSize = 24;
    title.color = Qt::white;
    title.clip = QRectF(0, 0, 480, 800);
    title.semanticBounds = QRectF(20, 20, 400, 140);
    title.semanticRole = MEGLER_GFX_SEMANTIC_PAGE_TITLE;
    title.semanticViewId = 42;
    PreviewSceneFrame frame;
    if (panelTest) {
        PreviewSceneCommand panel;
        panel.type = PreviewSceneCommand::Control;
        panel.identity << 2;
        panel.rect = QRectF(0, 0, 480, 160);
        panel.clip = QRectF(0, 0, 480, 800);
        panel.controlKind = MEGLER_GFX_CONTROL_PANEL;
        panel.controlFlags = MEGLER_GFX_CONTROL_ENABLED;
        panel.hasRecordedFallback = true;
        panel.panelRole = MEGLER_GFX_SEMANTIC_TOP_PANEL;
        panel.panelViewId = 12;
        panel.panelOccurrence = 3;
        frame << panel;
        PreviewSceneCommand oldBackground;
        oldBackground.type = PreviewSceneCommand::Rectangle;
        oldBackground.rect = panel.rect;
        oldBackground.clip = panel.clip;
        oldBackground.color = Qt::red;
        frame << oldBackground;
        PreviewSceneCommand end;
        end.type = PreviewSceneCommand::FallbackEnd;
        frame << end;
        PreviewSceneCommand ripple;
        ripple.type = PreviewSceneCommand::Rectangle;
        ripple.rect = QRectF(0, 0, 100, 100);
        ripple.clip = panel.clip;
        ripple.color = Qt::red;
        ripple.semanticRole = MEGLER_GFX_SEMANTIC_PANEL_RIPPLE;
        ripple.panelOccurrence = 3;
        frame << ripple;
        PreviewSceneCommand highlight;
        highlight.type = PreviewSceneCommand::Control;
        highlight.identity << 3;
        highlight.rect = ripple.rect;
        highlight.clip = panel.clip;
        highlight.controlKind = MEGLER_GFX_CONTROL_PANEL_HIGHLIGHT;
        highlight.controlFlags = MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_ACTIVE;
        highlight.semanticRole = MEGLER_GFX_SEMANTIC_PANEL_RIPPLE;
        highlight.panelOccurrence = 3;
        frame << highlight;
        PreviewSceneCommand icon;
        icon.type = PreviewSceneCommand::Rectangle;
        icon.rect = QRectF(400, 40, 30, 30);
        icon.clip = panel.clip;
        icon.color = Qt::red;
        icon.semanticRole = MEGLER_GFX_SEMANTIC_PANEL_ICON;
        icon.panelOccurrence = 3;
        frame << icon;
        title.semanticRole = MEGLER_GFX_SEMANTIC_PANEL_PAGE_TITLE;
        title.panelRole = MEGLER_GFX_SEMANTIC_TOP_PANEL;
        title.panelViewId = 12;
        title.panelOccurrence = 3;
        title.color = Qt::red;
    }
    frame << title;
    if (panelTest) {
        PreviewSceneCommand complexText = title;
        complexText.identity.clear();
        complexText.identity << 4;
        complexText.text = QStringLiteral("A\nB");
        complexText.semanticRole = MEGLER_GFX_SEMANTIC_PANEL_TEXT;
        complexText.semanticViewId = 43;
        complexText.color = QColor(255, 0, 0, 128);
        frame << complexText;
    }
    QtMessageHandler previousHandler = qInstallMessageHandler(captureSceneWarnings);
    player->composition->setFrame(frame);
    QCoreApplication::processEvents();
    qInstallMessageHandler(previousHandler);
    QQuickItem *header = scene->findChild<QQuickItem *>(QStringLiteral("nativeScenePageHeader"));
    if (!header || !header->isVisible()) {
        std::fprintf(stderr, "Semantic PageHeader unavailable for render test\n");
        delete scene;
        return 1;
    }
    QQuickItem *panel = scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneAppBar"));
    if (panelTest && !panel) {
        std::fprintf(stderr, "Native AppBar unavailable for render test\n");
        delete scene;
        return 1;
    }
    if (panelTest)
        std::fprintf(stderr, "AppBar visible=%d width=%.1f height=%.1f background=%d\n",
                     panel->isVisible(), panel->width(), panel->height(), panel->property("background").toBool());
    if (panelTest) {
        QQuickItem *textItem = scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneText"));
        QQuickItem *highlight = scene->findChild<QQuickItem *>(QStringLiteral("nativeScenePanelHighlight"));
        bool complexTextStyled = false;
        const QList<QQuickItem *> items = scene->findChildren<QQuickItem *>();
        for (QQuickItem *item : items) {
            PreviewSceneSegment *segment = dynamic_cast<PreviewSceneSegment *>(item);
            if (!segment) continue;
            for (const PreviewSceneCommand &command : segment->commands()) {
                if (command.type != PreviewSceneCommand::Text || command.text != QStringLiteral("A\nB"))
                    continue;
                QColor expected = player->composition->panelPrimaryColor();
                expected.setAlphaF(expected.alphaF() * (128.0 / 255.0));
                complexTextStyled = command.color == expected;
            }
        }
        if (!textItem || textItem->property("command").toMap().value("color").value<QColor>() !=
                player->composition->panelHighlightColor() || !highlight || !highlight->property("down").toBool() ||
                !complexTextStyled || panelMessages != 1 || panelTextMessages != 1 ||
                panelIconMessages != 1 || panelPressMessages != 1) {
            std::fprintf(stderr, "Panel style check failed: text=%d highlight=%d complex=%d markers=%d/%d/%d/%d\n",
                         textItem != nullptr, highlight && highlight->property("down").toBool(),
                         complexTextStyled, panelMessages, panelTextMessages, panelIconMessages, panelPressMessages);
            delete scene;
            return 1;
        }
    }
    control.initialize(&context);
    const QSize sizes[] = { QSize(540, 960), QSize(960, 540) };
    const char *names[] = { panelTest ? "panel-portrait.png" : "header-portrait.png",
                            panelTest ? "panel-landscape.png" : "header-landscape.png" };
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        window.setGeometry(0, 0, sizes[i].width(), sizes[i].height());
        scene->setSize(sizes[i]);
        QCoreApplication::processEvents();
        QOpenGLFramebufferObject fbo(sizes[i], QOpenGLFramebufferObject::CombinedDepthStencil);
        if (!fbo.isValid()) {
            std::fprintf(stderr, "Offscreen framebuffer unavailable\n");
            ok = false;
            break;
        }
        window.setRenderTarget(&fbo);
        control.polishItems();
        control.sync();
        control.render();
        context.functions()->glFinish();
        const QImage image = fbo.toImage();
        if (panelTest) {
            const qreal scale = qMin(qreal(sizes[i].width()) / 480, qreal(sizes[i].height()) / 800);
            const int x = qRound((sizes[i].width() - 480 * scale) / 2 + 450 * scale);
            const int y = qRound((sizes[i].height() - 800 * scale) / 2 + 60 * scale);
            if (qAlpha(image.pixel(x, y)) == 0) {
                std::fprintf(stderr, "AppBar background absent in %s\n", names[i]);
                ok = false;
            }
            const int rx = qRound((sizes[i].width() - 480 * scale) / 2 + 50 * scale);
            const int ry = qRound((sizes[i].height() - 800 * scale) / 2 + 50 * scale);
            const QColor ripplePixel = image.pixelColor(rx, ry);
            if (ripplePixel.red() > 200 && ripplePixel.green() < 30 && ripplePixel.blue() < 30) {
                std::fprintf(stderr, "Android ripple was not replaced in %s\n", names[i]);
                ok = false;
            }
            const int ix = qRound((sizes[i].width() - 480 * scale) / 2 + 415 * scale);
            const QColor iconPixel = image.pixelColor(ix, ry);
            if (iconPixel.red() > 200 && iconPixel.green() < 30 && iconPixel.blue() < 30) {
                std::fprintf(stderr, "Panel icon was not tinted in %s\n", names[i]);
                ok = false;
            }
        }
        int visiblePixels = 0;
        for (int y = 0; y < image.height(); ++y)
            for (int x = 0; x < image.width(); ++x)
                if (qAlpha(image.pixel(x, y)) > 0) ++visiblePixels;
        const QString path = QString::fromLocal8Bit(output) + QLatin1Char('/') + QString::fromLatin1(names[i]);
        if (visiblePixels < 20 || !image.save(path)) {
            std::fprintf(stderr, "Semantic PageHeader render failed for %s (%d visible pixels)\n", names[i], visiblePixels);
            ok = false;
        }
        window.setRenderTarget(static_cast<QOpenGLFramebufferObject *>(nullptr));
    }
    if (panelTest) {
        QQmlComponent unavailable(&engine);
        unavailable.setData("import QtQuick 2.0\nItem { property var command; property bool controlReady: false }", QUrl());
        player->composition->setControlComponent(&unavailable);
        player->composition->setFrame(frame);
        QQuickItem *textItem = scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneText"));
        bool oldBackground = false, oldRipple = false, oldIcon = false, oldComplexText = false;
        const QList<QQuickItem *> items = scene->findChildren<QQuickItem *>();
        for (QQuickItem *item : items) {
            PreviewSceneSegment *segment = dynamic_cast<PreviewSceneSegment *>(item);
            if (!segment) continue;
            for (const PreviewSceneCommand &command : segment->commands()) {
                if (command.type == PreviewSceneCommand::Rectangle && command.color == QColor(Qt::red)) {
                    if (command.rect == QRectF(0, 0, 480, 160)) oldBackground = true;
                    if (command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_RIPPLE) oldRipple = true;
                    if (command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_ICON) oldIcon = true;
                }
                if (command.type == PreviewSceneCommand::Text && command.text == QStringLiteral("A\nB"))
                    oldComplexText = command.color == QColor(255, 0, 0, 128);
            }
        }
        if (!textItem || textItem->property("command").toMap().value("color").value<QColor>() != QColor(Qt::red) ||
            !oldBackground || !oldRipple || !oldIcon || !oldComplexText) {
            std::fprintf(stderr, "Unavailable panel did not retain Android colors and background\n");
            ok = false;
        }
    }
    control.invalidate();
    delete scene;
    return ok ? 0 : 1;
}

int main(int argc, char **argv)
{
    QGuiApplication app(argc, argv);
    const bool nativeSceneBenchmark = argc == 3 && QByteArray(argv[2]) == "--native-scene-benchmark";
    const bool nativeCompositionBenchmark = argc == 3 &&
        QByteArray(argv[2]) == "--native-composition-benchmark";
    const bool nativeCompositionRender = argc == 3 &&
        QByteArray(argv[2]) == "--native-composition-render";
    const bool nativePanelRender = argc == 3 && QByteArray(argv[2]) == "--native-panel-render";
    const bool nativeCompositionTest = argc == 3 &&
        (QByteArray(argv[2]) == "--native-scene-composition" || nativeCompositionBenchmark);
    const bool nativeSceneTest = argc == 3 &&
        (QByteArray(argv[2]) == "--native-scene" || nativeSceneBenchmark);
    const bool diagnosticTest = argc == 3 && QByteArray(argv[2]) == "--diagnostic";
    const bool orientationTest = argc == 3 && QByteArray(argv[2]) == "--orientation";
    const bool orientationPolicyTest = argc == 3 && QByteArray(argv[2]) == "--orientation-policy";
    const bool frameCaptureTest = argc == 3 && QByteArray(argv[2]) == "--frame-capture";
    const bool overlayTest = argc == 3 && QByteArray(argv[2]) == "--overlay";
    const bool blurredTest = argc == 3 && QByteArray(argv[2]) == "--blurred";
    const bool storeTest = argc == 3 && QByteArray(argv[2]) == "--store";
    const bool splashTest = argc == 3 && QByteArray(argv[2]) == "--splash";
    const bool keyboardTest = argc == 3 && QByteArray(argv[2]) == "--keyboard";
    if (argc != 2 && !(argc == 3 && QByteArray(argv[2]) == "--microg") &&
        !nativeSceneTest && !nativeCompositionTest && !nativeCompositionRender && !nativePanelRender && !diagnosticTest && !orientationTest && !orientationPolicyTest && !frameCaptureTest &&
        !overlayTest && !blurredTest && !storeTest && !splashTest && !keyboardTest) {
        std::fprintf(stderr, "Expected a QML path and a supported test mode\n");
        return 1;
    }

    qmlRegisterType<TestSurface>("AndroidCompatibilityLayer.Preview", 1, 0, "PreviewSurface");
    qmlRegisterType<PreviewSceneTransform>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneMatrixTransform");
    qmlRegisterType<PreviewSceneCommandModel>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneCommandModel");
    qRegisterMetaType<PreviewSceneEglFramePtr>("PreviewSceneEglFramePtr");
    qmlRegisterType<PreviewSceneImageItem>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneBitmap");
    qmlRegisterType<PreviewScenePathItem>("AndroidCompatibilityLayer.Preview", 1, 0, "ScenePath");
    qmlRegisterType<PreviewSceneComposition>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneComposition");
    qmlRegisterType<PreviewSceneClipMask>("AndroidCompatibilityLayer.Preview", 1, 0, "SceneClipMask");
    TestPlayer player;
    if (nativeCompositionRender || nativePanelRender)
        return renderSemanticHeader(argv[1], &player, nativePanelRender);
    player.closeOnBackGesture = argc == 3 && !diagnosticTest && !orientationTest && !orientationPolicyTest && !frameCaptureTest && !overlayTest && !blurredTest && !storeTest && !splashTest && !keyboardTest;
    player.backLeaveToManager = storeTest;
    TestPicker picker;
    TestDiagnostics diagnostics;
    TestSplash splash;
    QQuickView view;
    view.rootContext()->setContextProperty("preview", &player);
    view.rootContext()->setContextProperty("pickerHost", &picker);
    view.rootContext()->setContextProperty("standaloneFileDiagnostics", diagnosticTest);
    view.rootContext()->setContextProperty("diagnosticLog", &diagnostics);
    view.rootContext()->setContextProperty("standaloneLaunch", splashTest || keyboardTest);
    view.rootContext()->setContextProperty("standaloneSplash", &splash);
    view.rootContext()->setContextProperty("standaloneSplashStart", QColor(Qt::blue));
    view.rootContext()->setContextProperty("standaloneSplashEnd", QColor(Qt::black));
    view.resize(540, 960);
    view.setSource(QUrl::fromLocalFile(QString::fromLocal8Bit(argv[1])));
    if (view.status() == QQuickView::Error || !view.rootObject()) {
        std::fprintf(stderr, "Unable to load Preview.qml%s%s\n", view.errors().isEmpty() ? "" : ": ",
                     view.errors().isEmpty() ? "" : qPrintable(view.errors().first().toString()));
        return 1;
    }
    if (nativeCompositionTest)
        view.rootObject()->setProperty("player", QVariant::fromValue(static_cast<QObject *>(&player)));
    if (!nativeCompositionTest && !nativeSceneTest && (view.rootObject()->metaObject()->indexOfMethod("deactivate()") < 0 ||
        !player.hasWindowDeactivationHandler())) {
        std::fprintf(stderr, "Silica window deactivation is not connected\n");
        return 1;
    }
    if (splashTest || keyboardTest) {
        QTimer::singleShot(500, [&]() {
            QObject *stack = view.rootObject()->property("pageStack").value<QObject *>();
            QQuickItem *page = stack ? qobject_cast<QQuickItem *>(stack->property("currentPage").value<QObject *>()) : nullptr;
            QQuickItem *loader = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("standaloneSplashLoader"));
            QQuickItem *fade = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("backBlurFade"));
            if (!page || !loader || loader->parentItem() != page || !loader->property("active").toBool()) {
                std::fprintf(stderr, "Standalone splash is not attached to the oriented page\n");
                app.exit(1);
                return;
            }
            if (!fade || fade->parentItem() != page) {
                std::fprintf(stderr, "Back blur fade is not attached to the oriented page\n");
                app.exit(1);
                return;
            }
            auto *surface = page->findChild<TestSurface *>();
            if (!surface || !page->property("backNavigation").toBool() || surface->edgeZoneWidth <= 0) {
                std::fprintf(stderr, "Aurora Back gesture must remain enabled in the normal mode\n");
                app.exit(1);
                return;
            }
            if (keyboardTest) {
                QQuickItem *scene = page->findChild<QQuickItem *>(QStringLiteral("nativeSceneLayer"));
                for (const QSize size : {QSize(540, 960), QSize(960, 540)}) {
                    view.resize(size);
                    stack->setProperty("panelSize", 0);
                    QCoreApplication::processEvents();
                    const qreal height = surface->height();
                    const qreal pageHeight = page->height();
                    const qreal bottomMargin = view.rootObject()->property("bottomMargin").toReal();
                    for (int panelSize : {8, 29, 160, 0}) {
                        if (!stack->setProperty("panelSize", panelSize)) {
                            std::fprintf(stderr, "Cannot set keyboard panel size\n");
                            app.exit(1);
                            return;
                        }
                        QCoreApplication::processEvents();
                        const qreal inset = qMax(qreal(0), panelSize - bottomMargin);
                        if (!scene || qAbs(page->height() - (pageHeight - inset)) > 1 ||
                            qAbs(surface->height() - height) > 1 || qAbs(scene->height() - height) > 1) {
                            std::fprintf(stderr, "Keyboard changed the Android surface in %dx%d\n",
                                         size.width(), size.height());
                            app.exit(1);
                            return;
                        }
                    }
                }
                app.exit(0);
                return;
            }
            player.setAndroidUiOnly(true);
            QCoreApplication::processEvents();
            if (page->property("backNavigation").toBool() || surface->edgeZoneWidth != 0) {
                std::fprintf(stderr, "Android-only app must not reserve an Aurora Back gesture\n");
                app.exit(1);
                return;
            }
            player.setAndroidUiOnly(false);
            QCoreApplication::processEvents();
            if (!page->property("backNavigation").toBool() || surface->edgeZoneWidth <= 0) {
                std::fprintf(stderr, "Aurora Back gesture must remain available in the normal mode\n");
                app.exit(1);
                return;
            }
            for (const QSize size : {QSize(540, 960), QSize(960, 540)}) {
                page->setSize(size);
                QCoreApplication::processEvents();
                if (qAbs(loader->width() - page->width()) > 0.1 ||
                    qAbs(loader->height() - page->height()) > 0.1) {
                    std::fprintf(stderr, "Standalone splash does not cover %dx%d page\n", size.width(), size.height());
                    app.exit(1);
                    return;
                }
                if (qAbs(fade->width() - page->width()) > 0.1 ||
                    qAbs(fade->height() - page->height()) > 0.1) {
                    std::fprintf(stderr, "Back blur fade does not cover %dx%d page\n", size.width(), size.height());
                    app.exit(1);
                    return;
                }
            }
            splash.setPresented(true);
            if (loader->property("active").toBool()) {
                std::fprintf(stderr, "Standalone splash remained after presentation\n");
                app.exit(1);
                return;
            }
            app.exit(0);
        });
        return app.exec();
    }
    if (nativeCompositionTest) {
        QQuickItem *scene = qobject_cast<QQuickItem *>(view.rootObject());
        if (!scene || !player.composition) {
            std::fprintf(stderr, "Native composition did not attach to its player\n");
            return 1;
        }
        scene->setWidth(540);
        scene->setHeight(960);
        scene->setProperty("sceneWidth", 480);
        scene->setProperty("sceneHeight", 800);
        scene->setProperty("available", true);
        PreviewSceneFrame frame;
        PreviewSceneCommand shape;
        shape.identity << 1;
        shape.rect = QRectF(8, 12, 40, 30);
        shape.clip = QRectF(0, 0, 480, 800);
        shape.color = Qt::red;
        frame << shape;
        PreviewSceneCommand bitmap = shape;
        bitmap.identity[0] = 20;
        bitmap.type = PreviewSceneCommand::Bitmap;
        bitmap.image = QImage(2, 2, QImage::Format_ARGB32_Premultiplied);
        bitmap.image.fill(Qt::green);
        frame << bitmap;
        PreviewSceneCommand egl = shape;
        egl.identity[0] = 21;
        egl.type = PreviewSceneCommand::EglTexture;
        egl.eglFrame = std::make_shared<PreviewSceneEglFrame>();
        frame << egl;
        PreviewSceneCommand text = shape;
        text.identity[0] = 22;
        text.type = PreviewSceneCommand::Text;
        text.text = QStringLiteral("scene order");
        text.fontSize = 18;
        text.textX = 120;
        text.baseline = 50;
        text.textScaleX = 1.5;
        text.letterSpacing = 1;
        text.alignment = 1;
        text.fakeBold = true;
        text.opacity = 0.6;
        text.matrix.translate(4, 5);
        text.clip = QRectF(8, 12, 300, 100);
        frame << text;
        for (int kind = 1; kind <= 9; ++kind) {
            PreviewSceneCommand command;
            command.type = PreviewSceneCommand::Control;
            command.identity << quint64(kind + 1);
            command.rect = QRectF(16, 52 + kind * 62, 120, 56);
            command.clip = QRectF(0, 0, 480, 800);
            command.controlKind = kind;
            command.controlFlags = 1;
            if (kind == 9) command.controlFlags |= MEGLER_GFX_CONTROL_ACTIVE;
            if (kind == 1) {
                command.matrix.translate(4, 5);
                command.opacity = 0.5;
                command.controlFlags |= MEGLER_GFX_CONTROL_FALLBACK_COLOR;
                command.controlValue = 0x8044;
                command.controlSecondary = 0x5566;
            }
            frame << command;
        }
        shape.identity[0] = 11;
        shape.type = PreviewSceneCommand::Path;
        shape.pathData << 0 << 24 << 16 << 1 << 40 << 16 << 1 << 32 << 32
                       << 1 << 16 << 32 << 4;
        frame << shape;
        QtMessageHandler previousHandler = qInstallMessageHandler(captureSceneWarnings);
        player.composition->setFrame(frame);
        qInstallMessageHandler(previousHandler);
        if (labelMessages != 1) {
            std::fprintf(stderr, "Native Label diagnostic was not emitted\n");
            return 1;
        }
        QCoreApplication::processEvents();
        if (nativeCompositionBenchmark) {
            QElapsedTimer timer;
            qint64 publicationNs = 0;
            qint64 eventNs = 0;
            for (int i = 0; i < 100; ++i) {
                frame[0].opacity = (i & 1) ? 1.0 : 0.9;
                timer.start();
                player.composition->setFrame(frame);
                publicationNs += timer.nsecsElapsed();
                timer.restart();
                QCoreApplication::processEvents();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                eventNs += timer.nsecsElapsed();
            }
            std::fprintf(stderr, "Synthetic typed scene benchmark: 100 updates, 14 commands, "
                         "publication %.3f ms/update, events %.3f ms/update\n",
                         publicationNs / 100000000.0, eventNs / 100000000.0);
            return 0;
        }
        const QList<QQuickItem *> items = player.composition->childItems();
        const QList<QObject *> controls = player.composition->findChildren<QObject *>(
            QStringLiteral("nativeSceneControlLoader"));
        if (items.size() != 12 || controls.size() != 9) {
            std::fprintf(stderr, "Native composition created %d items and %d controls\n",
                         items.size(), controls.size());
            return 1;
        }
        for (QObject *loader : controls) {
            if (!loader->property("item").value<QObject *>()) {
                std::fprintf(stderr, "Native composition failed to load a control\n");
                return 1;
            }
        }
        QQuickItem *backgroundItem = player.composition->findChild<QQuickItem *>(
            QStringLiteral("nativeSceneBackgroundItem"));
        if (!backgroundItem || backgroundItem->property("enabled").toBool() ||
            !backgroundItem->property("highlighted").toBool()) {
            std::fprintf(stderr, "Native list highlight is not a passive Silica BackgroundItem\n");
            return 1;
        }
        QQuickItem *textControl = player.composition->findChild<QQuickItem *>(
            QStringLiteral("nativeSceneText"));
        QQuickItem *label = player.composition->findChild<QQuickItem *>(
            QStringLiteral("nativeSceneLabel"));
        QQuickItem *textClip = label ? label->parentItem() : nullptr;
        if (!textControl || !label || label->property("text").toString() != text.text ||
            label->property("color").value<QColor>() != text.color ||
            label->property("font").value<QFont>().pixelSize() != 18 ||
            !label->property("font").value<QFont>().bold() ||
            qAbs(label->property("font").value<QFont>().letterSpacing() - 1) > 0.001 ||
            qAbs(textControl->opacity() - 0.6) > 0.001 ||
            textControl->z() <= 0 || !textClip || !textClip->clip() ||
            textClip->x() != 8 || textClip->y() != 12 ||
            textClip->width() != 300 || textClip->height() != 100) {
            std::fprintf(stderr, "Native Label did not preserve text and paint properties\n");
            return 1;
        }
        QQuickItem *firstLoader = qobject_cast<QQuickItem *>(controls.first());
        QQuickItem *firstControl = firstLoader;
        while (firstControl && firstControl->objectName() != QStringLiteral("nativeSceneControl"))
            firstControl = firstControl->parentItem();
        if (!firstControl || textControl->z() >= firstControl->z()) {
            std::fprintf(stderr, "Native Label did not preserve scene order\n");
            return 1;
        }
        frame[0].matrix.translate(4, 5);
        frame[3].text = QStringLiteral("updated title");
        frame[3].color = Qt::yellow;
        player.composition->setFrame(frame);
        if (player.composition->childItems() != items ||
            label->property("text").toString() != QStringLiteral("updated title") ||
            label->property("color").value<QColor>() != QColor(Qt::yellow)) {
            std::fprintf(stderr, "Native composition recreated its items\n");
            return 1;
        }
        QQuickItem *content = scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneContent"));
        if (!content || qAbs(content->scale() - 1.125) > 0.001 ||
            qAbs(content->y() - 30) > 0.001 || !firstLoader ||
            qAbs(firstControl->opacity() - 0.5) > 0.001) {
            std::fprintf(stderr, "Native composition portrait geometry is incorrect\n");
            return 1;
        }
        QPointF point = firstLoader->mapToItem(scene, QPointF(0, 0));
        if (qAbs(point.x() - 22.5) > 0.001 || qAbs(point.y() - 163.875) > 0.001) {
            std::fprintf(stderr, "Native composition control transform is incorrect in portrait\n");
            return 1;
        }
        scene->setWidth(960);
        scene->setHeight(540);
        QCoreApplication::processEvents();
        if (qAbs(content->scale() - 0.675) > 0.001 ||
            qAbs(content->x() - 318) > 0.001 || qAbs(content->y()) > 0.001) {
            std::fprintf(stderr, "Native composition landscape geometry is incorrect\n");
            return 1;
        }
        point = firstLoader->mapToItem(scene, QPointF(0, 0));
        if (qAbs(point.x() - 331.5) > 0.001 || qAbs(point.y() - 80.325) > 0.001) {
            std::fprintf(stderr, "Native composition control transform is incorrect in landscape\n");
            return 1;
        }
        const qreal expectedX = 318 + 0.675 * (4 + text.textX - label->width() / 2);
        const qreal expectedY = 0.675 * (5 + text.baseline - label->baselineOffset());
        point = label->mapToItem(scene, QPointF(0, 0));
        if (qAbs(point.x() - expectedX) > 0.01 || qAbs(point.y() - expectedY) > 0.01) {
            std::fprintf(stderr, "Native Label did not preserve baseline, alignment or landscape transform\n");
            return 1;
        }
        const QPointF scaledPoint = label->mapToItem(scene, QPointF(10, 0));
        if (qAbs(scaledPoint.x() - point.x() - 0.675 * 1.5 * 10) > 0.01) {
            std::fprintf(stderr, "Native Label did not preserve horizontal text scaling\n");
            return 1;
        }
        frame[3].semanticRole = MEGLER_GFX_SEMANTIC_PAGE_TITLE;
        frame[3].semanticViewId = 42;
        frame[3].text = QStringLiteral("Title");
        frame[3].clip = QRectF(8, 12, 300, 200);
        frame[3].semanticBounds = QRectF(30, 20, 240, 100);
        previousHandler = qInstallMessageHandler(captureSceneWarnings);
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        qInstallMessageHandler(previousHandler);
        QQuickItem *pageHeader = player.composition->findChild<QQuickItem *>(
            QStringLiteral("nativeScenePageHeader"));
        if (!pageHeader || pageHeaderMessages == 0 || pageHeader->property("title").toString() != frame[3].text ||
            pageHeader->width() != 240 || pageHeader->height() <= 0 || pageHeader->isEnabled() ||
            label->isVisible()) {
            std::fprintf(stderr, "Semantic title did not create an in-bounds PageHeader\n");
            return 1;
        }
        QQuickItem *headerText = nullptr;
        for (QQuickItem *item : pageHeader->findChildren<QQuickItem *>()) {
            if (item->isVisible() && item->property("text").toString() == frame[3].text) {
                headerText = item;
                break;
            }
        }
        QQuickItem *headerClip = pageHeader->parentItem() ? pageHeader->parentItem()->parentItem() : nullptr;
        if (!headerText || !headerClip ||
            !QRectF(0, 0, headerClip->width(), headerClip->height()).contains(
                QRectF(headerText->mapToItem(headerClip, QPointF(0, 0)),
                       QSizeF(headerText->width(), headerText->height()))) ||
            headerText->property("color").value<QColor>() != frame[3].color) {
            std::fprintf(stderr, "PageHeader title is clipped or did not retain the Android text color\n");
            return 1;
        }
        const QPointF landscapeCenter = pageHeader->mapToItem(scene,
            QPointF(pageHeader->width() / 2, pageHeader->height() / 2));
        if (qAbs(landscapeCenter.x() - (318 + 0.675 * (4 + 150))) > 0.01 ||
            qAbs(landscapeCenter.y() - 0.675 * (5 + 70)) > 0.01) {
            std::fprintf(stderr, "Semantic PageHeader landscape position is incorrect\n");
            return 1;
        }
        scene->setWidth(540);
        scene->setHeight(960);
        QCoreApplication::processEvents();
        const QPointF portraitCenter = pageHeader->mapToItem(scene,
            QPointF(pageHeader->width() / 2, pageHeader->height() / 2));
        if (qAbs(portraitCenter.x() - 1.125 * (4 + 150)) > 0.01 ||
            qAbs(portraitCenter.y() - (30 + 1.125 * (5 + 70))) > 0.01) {
            std::fprintf(stderr, "Semantic PageHeader portrait position is incorrect\n");
            return 1;
        }
        frame[3].semanticBounds.setHeight(2);
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        if (!label->isVisible() || pageHeader->isVisible()) {
            std::fprintf(stderr, "A title too short for PageHeader did not retain its original text\n");
            return 1;
        }
        frame[3].semanticBounds.setHeight(100);
        frame[3].text = QString(200, QLatin1Char('W'));
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        if (!label->isVisible() || pageHeader->isVisible()) {
            std::fprintf(stderr, "A title too wide for PageHeader did not retain its original text\n");
            return 1;
        }
        frame[3].text = QStringLiteral("Title");
        frame[3].clip = QRectF(8, 12, 40, 200);
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        if (!label->isVisible()) {
            std::fprintf(stderr, "A clipped title did not retain its original text\n");
            return 1;
        }
        frame[3].clip = QRectF(8, 12, 300, 200);
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        PreviewSceneCommand duplicate = frame[3];
        duplicate.identity[0] = 123;
        frame << duplicate;
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        if (player.composition->findChild<QQuickItem *>(QStringLiteral("nativeScenePageHeader"))) {
            std::fprintf(stderr, "A multi-run title must not be replaced with duplicated PageHeaders\n");
            return 1;
        }
        frame.removeLast();
        frame[3].semanticRole = frame[4].semanticRole = MEGLER_GFX_SEMANTIC_BUTTON_TEXT;
        frame[3].semanticViewId = frame[4].semanticViewId = 44;
        frame[3].semanticOccurrence = frame[4].semanticOccurrence = 7;
        previousHandler = qInstallMessageHandler(captureSceneWarnings);
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        qInstallMessageHandler(previousHandler);
        const QVariantMap textCommand = textControl->property("command").toMap();
        const QVariantMap controlCommand = firstControl->property("command").toMap();
        if (ownershipMessages == 0 || textCommand.value("semanticRole").toInt() != MEGLER_GFX_SEMANTIC_BUTTON_TEXT ||
            textCommand.value("semanticViewId").toUInt() != 44 ||
            textCommand.value("semanticOccurrence").toUInt() != 7 ||
            controlCommand.value("semanticViewId").toUInt() != 44 ||
            controlCommand.value("semanticOccurrence").toUInt() != 7) {
            std::fprintf(stderr, "Native control and text did not receive their shared owner identity\n");
            return 1;
        }
        duplicate = frame[3];
        duplicate.identity[0] = 123;
        frame[3].clip = QRectF(8, 12, 40, 200);
        frame << duplicate;
        player.composition->setFrame(frame);
        QCoreApplication::processEvents();
        if (textControl->property("command").toMap().value("semanticRole").toInt() !=
            MEGLER_GFX_SEMANTIC_BUTTON_TEXT) {
            std::fprintf(stderr, "Clipped multi-run control text lost its semantic owner role\n");
            return 1;
        }
        frame.removeLast();
        frame[3].semanticRole = 0;
        frame[3].semanticViewId = 0;
        frame[3].semanticOccurrence = 0;
        frame[4].semanticRole = 0;
        frame[4].semanticViewId = 0;
        frame[4].semanticOccurrence = 0;
        player.composition->setFrame(frame);
        scene->setWidth(960);
        scene->setHeight(540);
        QCoreApplication::processEvents();
        QQmlComponent *originalTextComponent = player.composition->textComponent();
        QQmlComponent invalid(view.engine());
        invalid.setData("import QtQuick 2.0\nItem {}", QUrl());
        player.composition->setTextComponent(&invalid);
        if (player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneLabel")) ||
            player.composition->childItems().size() != 11) {
            std::fprintf(stderr, "Invalid native text component did not fall back to the graphics segment\n");
            return 1;
        }
        player.composition->setTextComponent(originalTextComponent);
        if (!player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneLabel"))) {
            std::fprintf(stderr, "Native text delegate was not restored after fallback\n");
            return 1;
        }
        frame[3].text = QStringLiteral("multiline\nfallback");
        player.composition->setFrame(frame);
        if (player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneLabel")) ||
            player.composition->childItems().size() != 11) {
            std::fprintf(stderr, "Unsupported multiline text did not fall back to the graphics segment\n");
            return 1;
        }
        frame[3].text = text.text;
        QPainterPath clipOuter;
        clipOuter.addRect(QRectF(0, 0, 80, 80));
        QPainterPath clipHole;
        clipHole.addRect(QRectF(10, 10, 20, 20));
        frame[3].clipPath = clipOuter.subtracted(clipHole);
        player.composition->setFrame(frame);
        bool textClipRetained = false;
        for (QQuickItem *child : player.composition->childItems()) {
            PreviewSceneSegment *segment = dynamic_cast<PreviewSceneSegment *>(child);
            if (!segment)
                continue;
            for (const PreviewSceneCommand &command : segment->commands()) {
                if (command.type == PreviewSceneCommand::Text &&
                    command.text == text.text && command.clipPath == frame[3].clipPath)
                    textClipRetained = true;
            }
        }
        if (player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneLabel")) ||
            !textClipRetained) {
            std::fprintf(stderr, "Complex text clip did not retain the QSG fallback\n");
            return 1;
        }
        PreviewSceneCommand firstLine = text;
        firstLine.identity[0] = 100;
        firstLine.text = QStringLiteral("first line");
        PreviewSceneCommand secondLine = text;
        secondLine.identity[0] = 101;
        secondLine.text = QStringLiteral("second line");
        secondLine.baseline += 24;
        player.composition->setFrame(PreviewSceneFrame() << firstLine << shape << secondLine);
        const QList<QQuickItem *> lineLabels = player.composition->findChildren<QQuickItem *>(
            QStringLiteral("nativeSceneLabel"));
        QQuickItem *firstLabel = nullptr;
        QQuickItem *secondLabel = nullptr;
        for (QQuickItem *item : lineLabels) {
            if (item->property("text").toString() == firstLine.text)
                firstLabel = item;
            if (item->property("text").toString() == secondLine.text)
                secondLabel = item;
        }
        QQuickItem *firstTextItem = firstLabel && firstLabel->parentItem()
            ? firstLabel->parentItem()->parentItem() : nullptr;
        QQuickItem *secondTextItem = secondLabel && secondLabel->parentItem()
            ? secondLabel->parentItem()->parentItem() : nullptr;
        PreviewSceneSegment *middleSegment = nullptr;
        for (QQuickItem *item : player.composition->childItems()) {
            PreviewSceneSegment *segment = dynamic_cast<PreviewSceneSegment *>(item);
            if (segment && segment->commands().size() == 1 &&
                segment->commands().first().identity == shape.identity)
                middleSegment = segment;
        }
        if (lineLabels.size() != 2 || !firstTextItem || !secondTextItem || !middleSegment ||
            firstTextItem->z() >= middleSegment->z() || middleSegment->z() >= secondTextItem->z() ||
            !firstLabel->parentItem()->clip() || !secondLabel->parentItem()->clip() ||
            qAbs(firstLabel->mapToItem(scene, QPointF()).y() -
                 (0.675 * (5 + firstLine.baseline - firstLabel->baselineOffset()))) > 0.01 ||
            qAbs(secondLabel->mapToItem(scene, QPointF()).y() -
                 (0.675 * (5 + secondLine.baseline - secondLabel->baselineOffset()))) > 0.01) {
            std::fprintf(stderr, "Separately recorded text lines did not retain labels, clips, baseline and order\n");
            return 1;
        }
        PreviewSceneCommand button = frame[4];
        player.composition->setFrame(PreviewSceneFrame() << button);
        QQuickItem *buttonItem = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"));
        if (!buttonItem || !buttonItem->property("controlReady").toBool()) {
            std::fprintf(stderr, "Native button did not create its visual delegate\n");
            return 1;
        }
        QObject *buttonLoader = buttonItem->findChild<QObject *>(QStringLiteral("nativeSceneControlLoader"));
        QObject *nativeButton = buttonLoader ? buttonLoader->property("item").value<QObject *>() : nullptr;
        if (!nativeButton || nativeButton->property("down").toBool()) {
            std::fprintf(stderr, "Native button idle state is wrong\n");
            return 1;
        }
        button.controlFlags |= MEGLER_GFX_CONTROL_ACTIVE;
        player.composition->setFrame(PreviewSceneFrame() << button);
        if (!nativeButton->property("down").toBool()) {
            std::fprintf(stderr, "Android press did not highlight the native button\n");
            return 1;
        }
        button.controlFlags &= ~MEGLER_GFX_CONTROL_ACTIVE;
        player.composition->setFrame(PreviewSceneFrame() << button);
        for (int kind : {MEGLER_GFX_CONTROL_RADIO, MEGLER_GFX_CONTROL_CHECKBOX}) {
            PreviewSceneCommand check = button;
            check.controlKind = kind;
            check.controlFlags = MEGLER_GFX_CONTROL_CHECKED;
            player.composition->setFrame(PreviewSceneFrame() << check);
            QQuickItem *checkItem = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"));
            QObject *loader = checkItem ? checkItem->findChild<QObject *>(QStringLiteral("nativeSceneControlLoader")) : nullptr;
            QObject *visual = loader ? loader->property("item").value<QObject *>() : nullptr;
            if (!visual || !visual->property("checked").toBool() ||
                visual->property("enabled").toBool() || visual->property("automaticCheck") != QVariant(false)) {
                std::fprintf(stderr, "Native radio/checkbox state was not preserved\n");
                return 1;
            }
        }
        player.composition->setFrame(PreviewSceneFrame() << button);
        QQmlComponent *originalControlComponent = player.composition->controlComponent();
        QQmlComponent unavailable(view.engine());
        unavailable.setData("import QtQuick 2.0\nItem { property var command; property bool controlReady: false }", QUrl());
        player.composition->setControlComponent(&unavailable);
        const auto checkButtonFallback = [&]() {
            const QList<QQuickItem *> children = player.composition->childItems();
            if (children.size() != 1)
                return false;
            PreviewSceneSegment *segment = dynamic_cast<PreviewSceneSegment *>(children.first());
            if (!segment || segment->commands().size() != 1)
                return false;
            const PreviewSceneCommand &fallback = segment->commands().first();
            return fallback.type == PreviewSceneCommand::Rectangle &&
                   fallback.color == QColor::fromRgba(0x80445566u) && fallback.rect == button.rect &&
                   fallback.clip == button.clip && fallback.matrix == button.matrix &&
                   fallback.opacity == button.opacity;
        };
        if (!checkButtonFallback()) {
            std::fprintf(stderr, "Unavailable button delegate lost its exact Android color fallback\n");
            return 1;
        }
        PreviewSceneCommand rounded = button;
        rounded.controlFlags = MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_FALLBACK_SHAPE;
        rounded.controlValue = 7;
        rounded.controlSecondary = 0;
        rounded.color = QColor::fromRgba(0x80445566u);
        player.composition->setFrame(PreviewSceneFrame() << rounded);
        const QList<QQuickItem *> roundedChildren = player.composition->childItems();
        PreviewSceneSegment *roundedSegment = roundedChildren.size() == 1
                ? dynamic_cast<PreviewSceneSegment *>(roundedChildren.first()) : nullptr;
        if (!roundedSegment || roundedSegment->commands().size() != 1 ||
            roundedSegment->commands().first().type != PreviewSceneCommand::RoundRectangle ||
            roundedSegment->commands().first().radiusX != 7 ||
            roundedSegment->commands().first().color != rounded.color ||
            roundedSegment->commands().first().rect != rounded.rect) {
            std::fprintf(stderr, "Rounded button lost its shape fallback\n");
            return 1;
        }
        PreviewSceneCommand field = button;
        field.controlKind = MEGLER_GFX_CONTROL_TEXT_FIELD;
        field.controlFlags = MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_FALLBACK_UNDERLINE;
        field.controlValue = 8;
        field.controlSecondary = 2;
        field.color = QColor::fromRgba(0xcc112233u);
        player.composition->setFrame(PreviewSceneFrame() << field);
        const QList<QQuickItem *> fieldChildren = player.composition->childItems();
        PreviewSceneSegment *fieldSegment = fieldChildren.size() == 1
                ? dynamic_cast<PreviewSceneSegment *>(fieldChildren.first()) : nullptr;
        if (!fieldSegment || fieldSegment->commands().size() != 1 ||
            fieldSegment->commands().first().type != PreviewSceneCommand::Rectangle ||
            fieldSegment->commands().first().rect !=
                QRectF(field.rect.x() + 8, field.rect.bottom() - 2, field.rect.width() - 16, 2) ||
            fieldSegment->commands().first().color != field.color) {
            std::fprintf(stderr, "Text field lost its underline fallback\n");
            return 1;
        }
        player.composition->setFrame(PreviewSceneFrame() << button);
        QQmlComponent broken(view.engine());
        broken.setData("import QtQuick 2.0\nMissingButtonType {}", QUrl());
        player.composition->setControlComponent(&broken);
        if (!checkButtonFallback()) {
            std::fprintf(stderr, "Failed button delegate creation lost its Android fallback\n");
            return 1;
        }
        player.composition->setControlComponent(nullptr);
        if (!checkButtonFallback()) {
            std::fprintf(stderr, "Missing button component lost its Android fallback\n");
            return 1;
        }
        player.composition->setControlComponent(originalControlComponent);
        if (!player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"))) {
            std::fprintf(stderr, "Native button was not restored after fallback\n");
            return 1;
        }
        player.composition->setFrame(PreviewSceneFrame() << field);
        QQuickItem *fieldItem = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"));
        QQuickItem *editor = player.composition->findChild<QQuickItem *>(QStringLiteral("textEditor"));
        if (!fieldItem || !fieldItem->property("controlReady").toBool() ||
            !editor || editor->hasActiveFocus()) {
            std::fprintf(stderr, "Native field visual must not take Android's input focus\n");
            return 1;
        }
        QObject *fieldLoader = fieldItem->findChild<QObject *>(QStringLiteral("nativeSceneControlLoader"));
        QObject *nativeField = fieldLoader ? fieldLoader->property("item").value<QObject *>() : nullptr;
        if (!nativeField || nativeField->property("focusOnClick").toBool()) {
            std::fprintf(stderr, "Native field visual must not acquire focus on click\n");
            return 1;
        }
        const auto underlineAtBottom = [&]() {
            QQuickItem *visual = qobject_cast<QQuickItem *>(nativeField);
            QQuickItem *underline = qobject_cast<QQuickItem *>(
                nativeField->property("_backgroundItem").value<QObject *>());
            if (!visual || !underline)
                return false;
            const QPointF bottom = underline->mapToItem(visual, QPointF(0, underline->height()));
            return qAbs(bottom.y() - visual->height()) < 0.1;
        };
        if (!underlineAtBottom()) {
            std::fprintf(stderr, "Native field underline is not at the Android field bottom\n");
            return 1;
        }
        field.rect.setHeight(40);
        player.composition->setFrame(PreviewSceneFrame() << field);
        if (!underlineAtBottom()) {
            std::fprintf(stderr, "Native field underline did not follow field height\n");
            return 1;
        }
        const QColor unfocusedColor = nativeField->property("color").value<QColor>();
        field.controlFlags |= MEGLER_GFX_CONTROL_ACTIVE;
        player.composition->setFrame(PreviewSceneFrame() << field);
        if (nativeField->property("color").value<QColor>() == unfocusedColor || editor->hasActiveFocus()) {
            std::fprintf(stderr, "Android focus must change field appearance without moving input focus\n");
            return 1;
        }
        PreviewSceneCommand widget = button;
        widget.controlKind = MEGLER_GFX_CONTROL_WIDGET_BUSY;
        widget.controlFlags = MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_ACTIVE;
        widget.controlValue = 24;
        widget.controlSecondary = 1;
        widget.hasRecordedFallback = true;
        widget.rect = QRectF(20, 30, 24, 24);
        widget.clip = QRectF(25, 30, 19, 24);
        widget.opacity = 0.5;
        PreviewSceneCommand fallback = shape;
        PreviewSceneCommand end;
        end.type = PreviewSceneCommand::FallbackEnd;
        previousHandler = qInstallMessageHandler(captureSceneWarnings);
        player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
        QCoreApplication::processEvents();
        qInstallMessageHandler(previousHandler);
        QQuickItem *busy = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneWidgetBusy"));
        QQuickItem *widgetControl = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"));
        if (!busy || !widgetControl || !widgetControl->property("controlReady").toBool() ||
            !busy->property("running").toBool() || qAbs(widgetControl->opacity() - 0.5) > 0.001 ||
            !busy->parentItem() || !busy->parentItem()->parentItem() ||
            !busy->parentItem()->parentItem()->parentItem()->clip() || widgetBusyMessages != 1) {
            std::fprintf(stderr, "Native busy indicator lost running state, opacity or clip\n");
            return 1;
        }
        const int smallSize = busy->property("size").toInt();
        widget.controlValue = 80;
        previousHandler = qInstallMessageHandler(captureSceneWarnings);
        player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
        qInstallMessageHandler(previousHandler);
        if (busy->property("size").toInt() == smallSize) {
            std::fprintf(stderr, "Native busy indicator did not adapt its size\n");
            return 1;
        }
        widget.controlKind = MEGLER_GFX_CONTROL_WIDGET_PROGRESS;
        widget.controlFlags = MEGLER_GFX_CONTROL_ENABLED;
        widget.controlValue = 0.25;
        widget.controlSecondary = 0.75;
        widget.rect = QRectF(20, 30, 100, 8);
        for (int orientation = 0; orientation < 2; ++orientation) {
            scene->setWidth(orientation ? 960 : 540);
            scene->setHeight(orientation ? 540 : 960);
            previousHandler = qInstallMessageHandler(captureSceneWarnings);
            player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
            QCoreApplication::processEvents();
            qInstallMessageHandler(previousHandler);
            QQuickItem *progress = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneWidgetProgress"));
            QQuickItem *secondary = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneWidgetSecondaryProgress"));
            if (!progress || qAbs(progress->property("value").toReal() - 0.25) > 0.001 ||
                progress->property("indeterminate").toBool() || progress->property("leftMargin").toReal() != 0 ||
                !secondary || !secondary->isVisible() || qAbs(secondary->property("value").toReal() - 0.75) > 0.001 ||
                !secondary->parentItem()->clip() || widgetProgressMessages != 1) {
                QQuickItem *progressControl = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"));
                std::fprintf(stderr, "Native progress state is wrong in orientation %d (item=%p value=%f indeterminate=%d margin=%f markers=%d ready=%d visible=%d)\n",
                             orientation, static_cast<void *>(progress),
                             progress ? progress->property("value").toReal() : -1,
                             progress ? progress->property("indeterminate").toBool() : -1,
                             progress ? progress->property("leftMargin").toReal() : -1,
                             widgetProgressMessages, progressControl ? progressControl->property("controlReady").toBool() : -1,
                             progressControl ? progressControl->isVisible() : -1);
                return 1;
            }
            widget.controlFlags |= MEGLER_GFX_CONTROL_ACTIVE;
            player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
            if (!progress->property("indeterminate").toBool() || secondary->isVisible()) {
                std::fprintf(stderr, "Native progress indeterminate state was lost\n");
                return 1;
            }
            widget.controlFlags &= ~MEGLER_GFX_CONTROL_ACTIVE;
        }
        QQuickItem *progress = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneWidgetProgress"));
        scene->setVisible(false);
        if (!progress || progress->isVisible()) {
            std::fprintf(stderr, "Native progress remained visible under a hidden parent\n");
            return 1;
        }
        scene->setVisible(true);
        widget.controlKind = MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE;
        widget.controlFlags = MEGLER_GFX_CONTROL_ENABLED;
        widget.controlValue = 0.4;
        widget.controlSecondary = 0;
        widget.rect = QRectF(20, 30, 60, 40);
        widget.clip = QRectF(0, 0, 480, 800);
        for (int orientation = 0; orientation < 2; ++orientation) {
            scene->setWidth(orientation ? 960 : 540);
            scene->setHeight(orientation ? 540 : 960);
            widget.controlFlags = MEGLER_GFX_CONTROL_ENABLED;
            previousHandler = qInstallMessageHandler(captureSceneWarnings);
            player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
            QCoreApplication::processEvents();
            qInstallMessageHandler(previousHandler);
            QQuickItem *circle = player.composition->findChild<QQuickItem *>(
                QStringLiteral("nativeSceneWidgetProgressCircle"));
            if (!circle || !circle->isVisible() || qAbs(circle->property("value").toReal() - 0.4) > 0.001 ||
                qAbs(circle->width() - 40) > 0.001 || qAbs(circle->height() - 40) > 0.001 ||
                qAbs(circle->x() - 10) > 0.001 || !circle->isEnabled() || widgetProgressCircleMessages != 1) {
                std::fprintf(stderr, "Native progress circle state is wrong in orientation %d (item=%p value=%f size=%fx%f x=%f markers=%d)\n",
                             orientation, static_cast<void *>(circle),
                             circle ? circle->property("value").toReal() : -1,
                             circle ? circle->width() : -1, circle ? circle->height() : -1,
                             circle ? circle->x() : -1, widgetProgressCircleMessages);
                return 1;
            }
            widget.controlValue = 0.9;
            widget.controlFlags = 0;
            player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
            if (qAbs(circle->property("value").toReal() - 0.9) > 0.001 || circle->isEnabled()) {
                std::fprintf(stderr, "Native progress circle did not follow value or enabled state\n");
                return 1;
            }
            widget.controlValue = 0.4;
        }
        widget.controlKind = MEGLER_GFX_CONTROL_WIDGET_BUSY;
        widget.controlFlags = MEGLER_GFX_CONTROL_ENABLED | MEGLER_GFX_CONTROL_ACTIVE;
        widget.controlValue = 24;
        widget.rect = QRectF(20, 30, 24, 24);
        player.composition->setFrame(PreviewSceneFrame() << widget << fallback << end);
        QCoreApplication::processEvents();
        QQuickItem *loader = player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControlLoader"));
        busy = loader ? qobject_cast<QQuickItem *>(loader->property("item").value<QObject *>()) : nullptr;
        if (!busy || !busy->isVisible() || !busy->property("running").toBool()) {
            std::fprintf(stderr, "Native busy indicator did not return after progress (item=%p visible=%d running=%d parent=%d scene=%d)\n",
                         static_cast<void *>(busy), busy ? busy->isVisible() : -1,
                         busy ? busy->property("running").toBool() : -1,
                         busy && busy->parentItem() ? busy->parentItem()->isVisible() : -1,
                         scene->isVisible());
            return 1;
        }
        player.composition->setFrame(PreviewSceneFrame());
        if (player.composition->findChild<QQuickItem *>(QStringLiteral("nativeSceneControl"))) {
            std::fprintf(stderr, "Native busy indicator remained visible after removal\n");
            return 1;
        }
        return 0;
    }
    if (nativeSceneTest) {
        PreviewSceneTransform affine;
        affine.setMatrix(QVariantList() << 2 << 3 << 4 << 5 << 7 << 11);
        QMatrix4x4 affineMatrix;
        affine.applyTo(&affineMatrix);
        const QVector4D transformed = affineMatrix * QVector4D(13, 17, 0, 1);
        if (qAbs(transformed.x() - 101) > 0.001 || qAbs(transformed.y() - 135) > 0.001) {
            std::fprintf(stderr, "Native scene affine matrix was not applied correctly\n");
            return 1;
        }

        QQuickItem *scene = qobject_cast<QQuickItem *>(view.rootObject());
        if (!scene) return 1;
        scene->setWidth(540);
        scene->setHeight(960);

        QVariantMap shape;
        shape.insert(QStringLiteral("type"), QStringLiteral("rect"));
        shape.insert(QStringLiteral("rect"), QVariantList() << 8 << 12 << 40 << 30);
        shape.insert(QStringLiteral("clip"), QVariantList() << 0 << 0 << 480 << 800);
        shape.insert(QStringLiteral("matrix"), QVariantList() << 1 << 0 << 0 << 1 << 0 << 0);
        shape.insert(QStringLiteral("opacity"), 1.0);
        shape.insert(QStringLiteral("style"), 0);
        shape.insert(QStringLiteral("strokeWidth"), 0);
        shape.insert(QStringLiteral("color"), QColor(Qt::red));

        QImage bitmapImage(2, 2, QImage::Format_ARGB32_Premultiplied);
        bitmapImage.fill(QColor(10, 20, 30, 255));
        QVariantMap bitmap;
        bitmap.insert(QStringLiteral("type"), QStringLiteral("bitmap"));
        bitmap.insert(QStringLiteral("rect"), QVariantList() << 12 << 44 << 36 << 28);
        bitmap.insert(QStringLiteral("sourceRect"), QRectF(1, 0, 1, 2));
        bitmap.insert(QStringLiteral("image"), bitmapImage);
        bitmap.insert(QStringLiteral("bitmapId"), 23);
        bitmap.insert(QStringLiteral("bitmapVersion"), 4);
        bitmap.insert(QStringLiteral("smooth"), true);
        bitmap.insert(QStringLiteral("clip"), QVariantList() << 0 << 0 << 480 << 800);
        bitmap.insert(QStringLiteral("matrix"), QVariantList() << 1 << 0 << 0 << 1 << 0 << 0);
        bitmap.insert(QStringLiteral("opacity"), 0.5);

        PreviewSceneEglFramePtr eglFrame(new PreviewSceneEglFrame);
        QVariantMap eglTexture;
        eglTexture.insert(QStringLiteral("type"), QStringLiteral("eglTexture"));
        eglTexture.insert(QStringLiteral("rect"), QVariantList() << 16 << 52 << 24 << 24);
        eglTexture.insert(QStringLiteral("eglFrame"), QVariant::fromValue(eglFrame));
        eglTexture.insert(QStringLiteral("clip"), QVariantList() << 0 << 0 << 480 << 800);
        eglTexture.insert(QStringLiteral("matrix"), QVariantList() << 1 << 0 << 0 << 1 << 0 << 0);
        eglTexture.insert(QStringLiteral("opacity"), 1.0);

        QVariantMap text;
        text.insert(QStringLiteral("type"), QStringLiteral("text"));
        text.insert(QStringLiteral("text"), QStringLiteral("scene order"));
        text.insert(QStringLiteral("x"), 16);
        text.insert(QStringLiteral("baseline"), 40);
        text.insert(QStringLiteral("fontSize"), 18);
        text.insert(QStringLiteral("textScaleX"), 1);
        text.insert(QStringLiteral("letterSpacing"), 0);
        text.insert(QStringLiteral("alignment"), 0);
        text.insert(QStringLiteral("fakeBold"), false);
        text.insert(QStringLiteral("rect"), QVariantList() << 0 << 0 << 0 << 0);
        text.insert(QStringLiteral("clip"), QVariantList() << 0 << 0 << 480 << 800);
        text.insert(QStringLiteral("matrix"), QVariantList() << 1 << 0 << 0 << 1 << 0 << 0);
        text.insert(QStringLiteral("opacity"), 1.0);
        text.insert(QStringLiteral("color"), QColor(Qt::white));

        QVariantList sceneCommands;
        sceneCommands << shape << bitmap << eglTexture << text;
        for (int kind = 1; kind <= 9; ++kind) {
            QVariantMap control;
            control.insert(QStringLiteral("type"), QStringLiteral("control"));
            control.insert(QStringLiteral("kind"), kind);
            control.insert(QStringLiteral("rect"), QVariantList() << 16 << (52 + kind * 62) << 120 << 56);
            control.insert(QStringLiteral("clip"), QVariantList() << 0 << 0 << 480 << 800);
            control.insert(QStringLiteral("matrix"), QVariantList() << 1 << 0 << 0 << 1 << 0 << 0);
            control.insert(QStringLiteral("opacity"), 1.0);
            control.insert(QStringLiteral("flags"), 1);
            control.insert(QStringLiteral("value"), 0);
            control.insert(QStringLiteral("secondary"), 0);
            sceneCommands << control;
        }
        QVariantMap path;
        path.insert(QStringLiteral("type"), QStringLiteral("path"));
        path.insert(QStringLiteral("pathData"), QVariantList() << 0 << 24 << 16 << 1 << 40 << 16
                    << 1 << 32 << 32 << 1 << 16 << 32 << 4);
        path.insert(QStringLiteral("fillRule"), 0);
        path.insert(QStringLiteral("rect"), QVariantList() << 16 << 16 << 24 << 16);
        path.insert(QStringLiteral("clip"), QVariantList() << 0 << 0 << 480 << 800);
        path.insert(QStringLiteral("matrix"), QVariantList() << 1 << 0 << 0 << 1 << 0 << 0);
        path.insert(QStringLiteral("opacity"), 1.0);
        path.insert(QStringLiteral("color"), QColor(Qt::yellow));
        path.insert(QStringLiteral("style"), 0);
        path.insert(QStringLiteral("strokeWidth"), 0);
        path.insert(QStringLiteral("strokeCap"), 0);
        path.insert(QStringLiteral("strokeJoin"), 0);
        path.insert(QStringLiteral("miterLimit"), 4);
        sceneCommands << path;

        scene->setProperty("sceneWidth", 480);
        scene->setProperty("sceneHeight", 800);
        scene->setProperty("commands", sceneCommands);
        scene->setProperty("available", true);
        QCoreApplication::processEvents();

        if (nativeSceneBenchmark) {
            QObject *repeater = scene->findChild<QObject *>(QStringLiteral("nativeSceneRepeater"));
            if (!repeater) return 1;
            QElapsedTimer timer;
            qint64 publicationNs = 0;
            qint64 eventNs = 0;
            int replaced = 0;
            for (int i = 0; i < 100; ++i) {
                QQuickItem *first = nullptr;
                QMetaObject::invokeMethod(repeater, "itemAt", Qt::DirectConnection,
                                          Q_RETURN_ARG(QQuickItem *, first), Q_ARG(int, 0));
                QPointer<QQuickItem> previous = first;
                QVariantMap changed = sceneCommands[0].toMap();
                changed.insert(QStringLiteral("opacity"), (i & 1) ? 1.0 : 0.9);
                sceneCommands[0] = changed;
                timer.start();
                scene->setProperty("commands", sceneCommands);
                publicationNs += timer.nsecsElapsed();
                timer.restart();
                QCoreApplication::processEvents();
                QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
                eventNs += timer.nsecsElapsed();
                if (!previous) ++replaced;
            }
            std::fprintf(stderr, "Synthetic scene benchmark: 100 updates, 14 commands, publication %.3f ms/update, "
                         "events %.3f ms/update, first delegate recreated %d times\n",
                         publicationNs / 100000000.0, eventNs / 100000000.0, replaced);
            return 0;
        }

        QQuickItem *content = scene->findChild<QQuickItem *>(QStringLiteral("nativeSceneContent"));
        const qreal portraitScale = scene->property("sceneScale").toReal();
        if (!content || qAbs(portraitScale - 1.125) > 0.001 ||
            qAbs(content->y() - 30) > 0.001 || qAbs(content->x()) > 0.001 ||
            QLineF(content->mapToItem(scene, QPointF(0, 0)), QPointF(0, 30)).length() > 0.001 ||
            QLineF(content->mapToItem(scene, QPointF(480, 800)), QPointF(540, 930)).length() > 0.001) {
            std::fprintf(stderr, "Native scene did not aspect-fit in portrait (content=%p scale=%.3f x=%.3f y=%.3f)\n",
                         static_cast<void *>(content), portraitScale,
                         content ? content->x() : -1, content ? content->y() : -1);
            return 1;
        }

        QObject *repeater = scene->findChild<QObject *>(QStringLiteral("nativeSceneRepeater"));
        QQuickItem *commands[14] = {};
        for (int i = 0; i < 14 && repeater; ++i)
            QMetaObject::invokeMethod(repeater, "itemAt", Qt::DirectConnection,
                                      Q_RETURN_ARG(QQuickItem *, commands[i]), Q_ARG(int, i));
        bool commandOrderValid = repeater && repeater->property("count").toInt() == 14;
        for (int i = 0; i < 14; ++i)
            commandOrderValid = commandOrderValid && commands[i] &&
                                commands[i]->property("commandIndex").toInt() == i;
        if (!commandOrderValid) {
            std::fprintf(stderr, "Native scene command order was not retained (model=%d, repeater=%d)\n",
                         scene->property("commands").toList().size(),
                         repeater ? repeater->property("count").toInt() : -1);
            return 1;
        }
        QObject *bitmapLoader = commands[1]->findChild<QObject *>(QStringLiteral("nativeSceneBitmapLoader"));
        QObject *bitmapItem = bitmapLoader ? bitmapLoader->property("item").value<QObject *>() : nullptr;
        const QImage loadedBitmap = bitmapItem ? bitmapItem->property("image").value<QImage>() : QImage();
        if (!bitmapItem || loadedBitmap.size() != bitmapImage.size() ||
            loadedBitmap.pixelColor(0, 0) != bitmapImage.pixelColor(0, 0) ||
            bitmapItem->property("sourceRect").toRectF() != QRectF(1, 0, 1, 2) ||
            bitmapItem->property("bitmapId").toUInt() != 23 ||
            bitmapItem->property("bitmapVersion").toUInt() != 4 ||
            !bitmapItem->property("smooth").toBool()) {
            std::fprintf(stderr, "Native scene bitmap delegate did not retain its image, crop or sampling state\n");
            return 1;
        }
        QObject *eglLoader = commands[2]->findChild<QObject *>(QStringLiteral("nativeSceneBitmapLoader"));
        QObject *eglItem = eglLoader ? eglLoader->property("item").value<QObject *>() : nullptr;
        if (!eglItem || eglItem->property("nativeFrame").value<PreviewSceneEglFramePtr>() != eglFrame) {
            std::fprintf(stderr, "Native scene EGL frame delegate did not retain its captured frame\n");
            return 1;
        }
        QObject *pathLoader = commands[13]->findChild<QObject *>(QStringLiteral("nativeScenePathLoader"));
        QObject *pathItem = pathLoader ? pathLoader->property("item").value<QObject *>() : nullptr;
        if (!pathItem || pathItem->property("pathData").toList() != path.value("pathData").toList() ||
            pathItem->property("fillRule").toInt() != 0 ||
            pathItem->property("color").value<QColor>() != QColor(Qt::yellow)) {
            std::fprintf(stderr, "Native scene path delegate did not retain its path or paint properties\n");
            return 1;
        }
        int loadedControls = 0;
        for (QQuickItem *commandItem : commands) {
            QObject *loader = commandItem->findChild<QObject *>(QStringLiteral("nativeSceneControlLoader"));
            if (loader && loader->property("item").value<QObject *>()) ++loadedControls;
        }
        if (loadedControls != 9) {
            std::fprintf(stderr, "Not all native Aurora control delegates instantiated (%d/9)\n", loadedControls);
            return 1;
        }
        for (int index : {6, 7}) {
            QVariantList updated = sceneCommands;
            QVariantMap state = updated[index].toMap();
            state.insert(QStringLiteral("flags"), int(MEGLER_GFX_CONTROL_CHECKED));
            updated[index] = state;
            scene->setProperty("commands", updated);
            QCoreApplication::processEvents();
            QObject *loader = commands[index]->findChild<QObject *>(QStringLiteral("nativeSceneControlLoader"));
            QObject *visual = loader ? loader->property("item").value<QObject *>() : nullptr;
            if (!visual || !visual->property("checked").toBool() ||
                visual->property("enabled").toBool() || visual->property("automaticCheck") != QVariant(false)) {
                std::fprintf(stderr, "Native layer radio/checkbox state was not preserved\n");
                return 1;
            }
        }
        scene->setProperty("commands", sceneCommands);
        QCoreApplication::processEvents();
        QObject *fieldLoader = commands[10]->findChild<QObject *>(QStringLiteral("nativeSceneControlLoader"));
        QQuickItem *fieldVisual = fieldLoader
            ? qobject_cast<QQuickItem *>(fieldLoader->property("item").value<QObject *>()) : nullptr;
        QQuickItem *underline = fieldVisual ? qobject_cast<QQuickItem *>(
            fieldVisual->property("_backgroundItem").value<QObject *>()) : nullptr;
        if (!underline || qAbs(underline->mapToItem(fieldVisual, QPointF(0, underline->height())).y()
                               - fieldVisual->height()) > 0.1) {
            std::fprintf(stderr, "Native scene field underline is not at the field bottom\n");
            return 1;
        }

        QPointer<QQuickItem> firstCommand = commands[0];
        QPointer<QQuickItem> unchangedPath = commands[13];
        QVariantList changedCommands = sceneCommands;
        QVariantMap changedShape = shape;
        changedShape.insert(QStringLiteral("color"), QColor(Qt::blue));
        changedCommands[0] = changedShape;
        scene->setProperty("commands", changedCommands);
        QCoreApplication::processEvents();
        QQuickItem *updatedFirst = nullptr;
        QQuickItem *updatedPath = nullptr;
        QMetaObject::invokeMethod(repeater, "itemAt", Qt::DirectConnection,
                                  Q_RETURN_ARG(QQuickItem *, updatedFirst), Q_ARG(int, 0));
        QMetaObject::invokeMethod(repeater, "itemAt", Qt::DirectConnection,
                                  Q_RETURN_ARG(QQuickItem *, updatedPath), Q_ARG(int, 13));
        if (!firstCommand || firstCommand != updatedFirst || unchangedPath != updatedPath ||
            updatedFirst->property("command").toMap().value(QStringLiteral("color")).value<QColor>() != QColor(Qt::blue)) {
            std::fprintf(stderr, "Native scene did not retain and update command delegates\n");
            return 1;
        }
        changedCommands.removeLast();
        scene->setProperty("commands", changedCommands);
        QCoreApplication::processEvents();
        if (repeater->property("count").toInt() != 13 || !firstCommand) {
            std::fprintf(stderr, "Native scene removal did not preserve preceding delegates\n");
            return 1;
        }
        scene->setProperty("commands", sceneCommands);
        QCoreApplication::processEvents();
        if (repeater->property("count").toInt() != 14 || !firstCommand) {
            std::fprintf(stderr, "Native scene insertion did not preserve preceding delegates\n");
            return 1;
        }
        QVariantList changedMedia = sceneCommands;
        QVariantMap changedBitmap = bitmap;
        QImage newBitmap(2, 2, QImage::Format_ARGB32_Premultiplied);
        newBitmap.fill(Qt::green);
        changedBitmap.insert(QStringLiteral("image"), newBitmap);
        changedBitmap.insert(QStringLiteral("bitmapVersion"), 5);
        changedMedia[1] = changedBitmap;
        PreviewSceneEglFramePtr nextFrame(new PreviewSceneEglFrame);
        QVariantMap changedEgl = eglTexture;
        changedEgl.insert(QStringLiteral("eglFrame"), QVariant::fromValue(nextFrame));
        changedMedia[2] = changedEgl;
        scene->setProperty("commands", changedMedia);
        QCoreApplication::processEvents();
        bitmapItem = bitmapLoader->property("item").value<QObject *>();
        eglItem = eglLoader->property("item").value<QObject *>();
        if (!bitmapItem || bitmapItem->property("image").value<QImage>().pixelColor(0, 0) != QColor(Qt::green) ||
            bitmapItem->property("bitmapVersion").toUInt() != 5 || !eglItem ||
            eglItem->property("nativeFrame").value<PreviewSceneEglFramePtr>() != nextFrame) {
            std::fprintf(stderr, "Native scene retained stale bitmap or EGL frame data\n");
            return 1;
        }
        const QVariant originalFirst = changedMedia.at(0);
        changedMedia[0] = changedMedia.at(1);
        changedMedia[1] = originalFirst;
        scene->setProperty("commands", changedMedia);
        QCoreApplication::processEvents();
        updatedFirst = nullptr;
        QMetaObject::invokeMethod(repeater, "itemAt", Qt::DirectConnection,
                                  Q_RETURN_ARG(QQuickItem *, updatedFirst), Q_ARG(int, 0));
        if (!updatedFirst || updatedFirst->property("command").toMap().value(QStringLiteral("type")).toString()
                != QStringLiteral("bitmap")) {
            std::fprintf(stderr, "Native scene did not preserve reordered commands\n");
            return 1;
        }
        QQuickItem *pathCommand = nullptr;
        QMetaObject::invokeMethod(repeater, "itemAt", Qt::DirectConnection,
                                  Q_RETURN_ARG(QQuickItem *, pathCommand), Q_ARG(int, 13));
        QPointer<QQuickItem> retainedPathCommand = pathCommand;
        QObject *transitionPathLoader = pathCommand
            ? pathCommand->findChild<QObject *>(QStringLiteral("nativeScenePathLoader")) : nullptr;
        QtMessageHandler previousHandler = qInstallMessageHandler(captureSceneWarnings);
        checkingSceneTransition = true;
        changedMedia[13] = shape;
        scene->setProperty("commands", changedMedia);
        QCoreApplication::processEvents();
        checkingSceneTransition = false;
        qInstallMessageHandler(previousHandler);
        if (!retainedPathCommand || !transitionPathLoader ||
            transitionPathLoader->property("item").value<QObject *>() ||
            sceneTransitionWarnings != 0) {
            std::fprintf(stderr, "Native scene path transition retained stale data or emitted warnings\n");
            return 1;
        }
        scene->setProperty("commands", sceneCommands);
        QCoreApplication::processEvents();

        TestSurface *inputSurface = new TestSurface(scene);
        inputSurface->setZ(1);
        inputSurface->setWidth(scene->width());
        inputSurface->setHeight(scene->height());
        QCoreApplication::processEvents();
        QTouchDevice device;
        device.setType(QTouchDevice::TouchScreen);
        device.setCapabilities(QTouchDevice::Position);
        const auto sendTouch = [&](const QPointF &position) {
            QTouchEvent::TouchPoint point(0);
            point.setState(Qt::TouchPointPressed);
            point.setPos(position);
            point.setScenePos(position);
            point.setScreenPos(position);
            QTouchEvent begin(QEvent::TouchBegin, &device, Qt::NoModifier,
                              Qt::TouchPointPressed, QList<QTouchEvent::TouchPoint>() << point);
            QCoreApplication::sendEvent(&view, &begin);
            point.setState(Qt::TouchPointReleased);
            QTouchEvent end(QEvent::TouchEnd, &device, Qt::NoModifier,
                            Qt::TouchPointReleased, QList<QTouchEvent::TouchPoint>() << point);
            QCoreApplication::sendEvent(&view, &end);
        };
        sendTouch(QPointF(80, 180));
        if (inputSurface->touches != 1) {
            std::fprintf(stderr, "Native control layer intercepted portrait touch input\n");
            return 1;
        }
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(80, 180), Qt::LeftButton,
                          Qt::LeftButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(80, 180), Qt::LeftButton,
                            Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(&view, &release);
        if (inputSurface->presses != 1) {
            std::fprintf(stderr, "Native control layer intercepted portrait mouse input\n");
            return 1;
        }

        scene->setWidth(960);
        scene->setHeight(540);
        view.resize(960, 540);
        inputSurface->setWidth(scene->width());
        inputSurface->setHeight(scene->height());
        QCoreApplication::processEvents();
        const qreal landscapeScale = scene->property("sceneScale").toReal();
        if (qAbs(landscapeScale - 0.675) > 0.001 ||
            qAbs(content->x() - 318) > 0.001 || qAbs(content->y()) > 0.001 ||
            QLineF(content->mapToItem(scene, QPointF(0, 0)), QPointF(318, 0)).length() > 0.001 ||
            QLineF(content->mapToItem(scene, QPointF(480, 800)), QPointF(642, 540)).length() > 0.001) {
            std::fprintf(stderr, "Native scene did not aspect-fit in landscape\n");
            return 1;
        }
        sendTouch(QPointF(370, 95));
        if (inputSurface->touches != 2) {
            std::fprintf(stderr, "Native control layer intercepted landscape touch input\n");
            return 1;
        }
        return 0;
    }
    if (view.rootObject()->findChild<QObject *>(QStringLiteral("backGestureHint"))) return 1;
    if (blurredTest) {
        QTimer::singleShot(500, [&]() {
            QObject *loader = view.rootObject()->findChild<QObject *>(QStringLiteral("backPreviewLoader"));
            auto *fallback = view.rootObject()->findChild<QQuickItem *>(QStringLiteral("backFallbackGlass"));
            if (!loader || !fallback || loader->property("active").toBool() ||
                !fallback->property("requested").toBool() ||
                !fallback->parentItem() || fallback->width() != fallback->parentItem()->width() ||
                fallback->height() != fallback->parentItem()->height() ||
                fallback->width() <= 0 || fallback->height() <= fallback->width()) {
                std::fprintf(stderr, "Synthetic glass must fill the portrait fallback without a frame\n");
                app.exit(1);
                return;
            }
            fallback->parentItem()->setSize(QSizeF(960, 540));
            QCoreApplication::processEvents();
            if (fallback->width() != fallback->parentItem()->width() ||
                fallback->height() != fallback->parentItem()->height() || fallback->width() <= fallback->height()) {
                std::fprintf(stderr, "Synthetic glass must adapt to landscape\n");
                app.exit(1);
                return;
            }
            player.setCurrentBackFrame(true);
            QCoreApplication::processEvents();
            if (!loader->property("active").toBool() || !loader->property("item").value<QObject *>() ||
                fallback->property("requested").toBool()) {
                app.exit(1);
                return;
            }
            QObject *item = loader->property("item").value<QObject *>();
            auto *backItem = qobject_cast<TestSurface *>(item);
            if (!backItem || !backItem->backPreview || backItem->player != &player) {
                std::fprintf(stderr, "Back preview must use the same surface for fallback and previous frames\n");
                app.exit(1);
                return;
            }
            backItem->setSize(QSizeF(960, 540));
            QCoreApplication::processEvents();
            if (!loader->property("active").toBool() || backItem->width() <= backItem->height()) {
                std::fprintf(stderr, "Back preview must adapt to landscape\n");
                app.exit(1);
                return;
            }
            player.setBackPreview(true);
            QCoreApplication::processEvents();
            if (!loader->property("active").toBool() ||
                loader->property("item").value<QObject *>() != item) {
                std::fprintf(stderr, "Previous frame must retain the back preview surface\n");
                app.exit(1);
                return;
            }
            player.setBackPreview(false);
            QCoreApplication::processEvents();
            if (loader->property("item").value<QObject *>() != item) {
                std::fprintf(stderr, "Fallback must retain the back preview surface\n");
                app.exit(1);
                return;
            }
            player.setCurrentBackFrame(false);
            QCoreApplication::processEvents();
            if (loader->property("active").toBool() || !fallback->property("requested").toBool()) {
                app.exit(1);
                return;
            }
            player.setBackPreview(true);
            player.setAndroidUiOnly(true);
            QCoreApplication::processEvents();
            if (!loader->property("active").toBool() || fallback->property("requested").toBool()) {
                std::fprintf(stderr, "Android elements only mode must retain the previous-frame preview\n");
                app.exit(1);
                return;
            }
            player.setAndroidUiOnly(false);
            QCoreApplication::processEvents();
            app.exit(loader->property("active").toBool() && !fallback->property("requested").toBool() ? 0 : 1);
        });
        return app.exec();
    }
    if (overlayTest) {
        QTimer::singleShot(700, [&]() {
            QObject *overlay = view.rootObject()->findChild<QObject *>(QStringLiteral("diagnosticOverlay"));
            QObject *text = view.rootObject()->findChild<QObject *>(QStringLiteral("diagnosticOverlayText"));
            if (!overlay || !text || overlay->property("visible").toBool()) {
                app.exit(1);
                return;
            }
            diagnostics.overlay = QStringLiteral("droidmedia started");
            QTimer::singleShot(700, [&, overlay, text]() {
                if (!overlay->property("visible").toBool() ||
                    text->property("text").toString() != diagnostics.overlay) {
                    app.exit(1);
                    return;
                }
                auto *item = qobject_cast<QQuickItem *>(overlay);
                TestSurface *surface = view.rootObject()->findChild<TestSurface *>();
                if (!item || !surface || item->height() > view.height() * 0.25) {
                    app.exit(1);
                    return;
                }
                QTouchDevice device;
                device.setType(QTouchDevice::TouchScreen);
                device.setCapabilities(QTouchDevice::Position);
                const auto sendTouch = [&](const QPointF &position) {
                    QTouchEvent::TouchPoint touch(0);
                    touch.setState(Qt::TouchPointPressed);
                    touch.setPos(position);
                    touch.setScenePos(position);
                    touch.setScreenPos(position);
                    QTouchEvent begin(QEvent::TouchBegin, &device, Qt::NoModifier,
                                      Qt::TouchPointPressed, QList<QTouchEvent::TouchPoint>() << touch);
                    QCoreApplication::sendEvent(&view, &begin);
                    touch.setState(Qt::TouchPointReleased);
                    QTouchEvent end(QEvent::TouchEnd, &device, Qt::NoModifier,
                                    Qt::TouchPointReleased, QList<QTouchEvent::TouchPoint>() << touch);
                    QCoreApplication::sendEvent(&view, &end);
                };
                const QPointF point = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
                sendTouch(point);
                if (surface->touches != 1) {
                    std::fprintf(stderr, "overlay intercepted portrait touch\n");
                    app.exit(1);
                    return;
                }
                QMouseEvent press(QEvent::MouseButtonPress, point, Qt::LeftButton,
                                  Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&view, &press);
                QMouseEvent release(QEvent::MouseButtonRelease, point, Qt::LeftButton,
                                    Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&view, &release);
                if (surface->presses != 1) {
                    std::fprintf(stderr, "overlay intercepted input\n");
                    app.exit(1);
                    return;
                }
                view.resize(960, 540);
                QCoreApplication::processEvents();
                if (item->width() > 960 || item->height() > 540 * 0.25) {
                    app.exit(1);
                    return;
                }
                const QPointF landscapePoint = item->mapToScene(QPointF(item->width() / 2, item->height() / 2));
                QMouseEvent landscapePress(QEvent::MouseButtonPress, landscapePoint, Qt::LeftButton,
                                           Qt::LeftButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&view, &landscapePress);
                QMouseEvent landscapeRelease(QEvent::MouseButtonRelease, landscapePoint, Qt::LeftButton,
                                             Qt::NoButton, Qt::NoModifier);
                QCoreApplication::sendEvent(&view, &landscapeRelease);
                if (surface->presses != 2) {
                    std::fprintf(stderr, "overlay intercepted landscape input\n");
                    app.exit(1);
                    return;
                }
                sendTouch(landscapePoint);
                if (surface->touches != 2) {
                    std::fprintf(stderr, "overlay intercepted landscape touch\n");
                    app.exit(1);
                    return;
                }
                diagnostics.overlay.clear();
                QTimer::singleShot(700, [&, overlay]() {
                    app.exit(overlay->property("visible").toBool() ? 1 : 0);
                });
            });
        });
        return app.exec();
    }
    if (frameCaptureTest) {
        QTimer::singleShot(700, [&]() {
            QObject *button = view.rootObject()->findChild<QObject *>(QStringLiteral("captureDiagnosticFrames"));
            if (!button || button->property("visible").toBool()) {
                std::fprintf(stderr, "frame capture visible with logging disabled\n");
                app.exit(1);
                return;
            }
            player.setFrameCaptureEnabled(true);
            QCoreApplication::processEvents();
            if (!button->property("visible").toBool()) {
                std::fprintf(stderr, "frame capture hidden with logging enabled\n");
                app.exit(1);
                return;
            }
            view.resize(960, 540);
            QCoreApplication::processEvents();
            if (!button->property("visible").toBool()) {
                std::fprintf(stderr, "frame capture hidden in landscape\n");
                app.exit(1);
                return;
            }
            player.setFrameCaptureEnabled(false);
            QCoreApplication::processEvents();
            app.exit(button->property("visible").toBool() ? 1 : 0);
        });
        return app.exec();
    }
    if (diagnosticTest) {
        QTimer::singleShot(800, [&]() {
            QObject *error = view.rootObject()->findChild<QObject *>(QStringLiteral("standaloneDiagnosticError"));
            if (!error || !error->property("visible").toBool()) {
                std::fprintf(stderr, "standalone diagnostic error is not visible\n");
                app.exit(1);
                return;
            }
            diagnostics.error.clear();
            QTimer::singleShot(1400, [&]() {
                QObject *current = view.rootObject()->findChild<QObject *>(QStringLiteral("standaloneDiagnosticError"));
                app.exit(current && !current->property("visible").toBool() ? 0 : 1);
            });
        });
        return app.exec();
    }
    bool failed = false;
    auto action = [&view, &failed](const char *code) {
        QQmlExpression expression(qmlContext(view.rootObject()), view.rootObject(),
                                  QString::fromUtf8(code));
        QVariant result = expression.evaluate();
        if (expression.hasError()) {
            std::fprintf(stderr, "%s\n", qPrintable(expression.error().toString()));
            failed = true;
        }
        return result;
    };
    if (orientationTest) {
        QTimer::singleShot(500, [&]() {
            TestSurface *surface = view.rootObject()->findChild<TestSurface *>();
            const char *names[] = { "Portrait", "Landscape", "PortraitInverted", "LandscapeInverted" };
            const int expected[] = { Qt::PortraitOrientation, Qt::LandscapeOrientation,
                Qt::InvertedPortraitOrientation, Qt::InvertedLandscapeOrientation };
            if (!surface) failed = true;
            for (int i = 0; surface && i < 4; ++i) {
                const QByteArray expression = QByteArray("pageStack.currentPage.orientation = Orientation.") + names[i];
                action(expression.constData());
                QCoreApplication::processEvents();
                if (surface->pageOrientation != expected[i]) {
                    std::fprintf(stderr, "page orientation mapping failed for %s: %d\n",
                                 names[i], surface->pageOrientation);
                    failed = true;
                }
            }
            app.exit(failed ? 1 : 0);
        });
        return app.exec();
    }
    if (orientationPolicyTest) {
        QTimer::singleShot(500, [&]() {
            const QByteArray expectedLock = qgetenv("ACL_TEST_EXPECT_ORIENTATION_LOCK");
            if (!expectedLock.isEmpty() &&
                view.rootObject()->property("systemOrientationLock").toString() !=
                    QString::fromLatin1(expectedLock)) {
                std::fprintf(stderr, "system orientation setting was not read\n");
                failed = true;
            }
            if (expectedLock == "landscape") {
                player.setOrientationMask(int(Qt::PortraitOrientation));
                QCoreApplication::processEvents();
                const int expected = action("Orientation.Landscape").toInt();
                if (view.rootObject()->property("allowedOrientations").toInt() != expected ||
                    action("pageStack.currentPage.allowedOrientations").toInt() != expected) {
                    std::fprintf(stderr, "system orientation setting did not override Android policy\n");
                    failed = true;
                }
            }
            view.rootObject()->setProperty("systemOrientationLock", QStringLiteral("dynamic"));
            struct PolicyCase {
                int mask;
                const char *expression;
            };
            const PolicyCase cases[] = {
                { -1, "defaultAllowedOrientations" },
                { int(Qt::PortraitOrientation), "defaultAllowedOrientations" },
                { int(Qt::LandscapeOrientation), "defaultAllowedOrientations" },
                { int(Qt::InvertedPortraitOrientation), "defaultAllowedOrientations" },
                { int(Qt::InvertedLandscapeOrientation), "defaultAllowedOrientations" },
                { int(Qt::LandscapeOrientation | Qt::InvertedLandscapeOrientation),
                  "defaultAllowedOrientations" },
                { int(Qt::PortraitOrientation | Qt::LandscapeOrientation |
                      Qt::InvertedPortraitOrientation | Qt::InvertedLandscapeOrientation),
                  "defaultAllowedOrientations" }
            };
            for (const PolicyCase &policy : cases) {
                player.setOrientationMask(policy.mask);
                QCoreApplication::processEvents();
                const int expected = action(policy.expression).toInt();
                if (view.rootObject()->property("allowedOrientations").toInt() != expected ||
                    action("pageStack.currentPage.allowedOrientations").toInt() != expected) {
                    std::fprintf(stderr, "Android orientation request changed the Aurora window policy for mask %d\n",
                                 policy.mask);
                    failed = true;
                }
            }
            const struct {
                const char *lock;
                const char *expression;
            } lockedCases[] = {
                { "portrait", "Orientation.Portrait" },
                { "landscape", "Orientation.Landscape" },
                { "portrait-inverted", "Orientation.PortraitInverted" },
                { "landscape-inverted", "Orientation.LandscapeInverted" }
            };
            for (const auto &locked : lockedCases) {
                view.rootObject()->setProperty("systemOrientationLock", QString::fromLatin1(locked.lock));
                for (const PolicyCase &policy : cases) {
                    player.setOrientationMask(policy.mask);
                    QCoreApplication::processEvents();
                    const int expected = action(locked.expression).toInt();
                    if (view.rootObject()->property("allowedOrientations").toInt() != expected ||
                        action("pageStack.currentPage.allowedOrientations").toInt() != expected) {
                        std::fprintf(stderr, "system orientation lock %s ignored for mask %d\n",
                                     locked.lock, policy.mask);
                        failed = true;
                    }
                }
            }
            player.setOrientationMask(int(Qt::PortraitOrientation));
            view.rootObject()->setProperty("systemOrientationLock", QStringLiteral("dynamic"));
            QCoreApplication::processEvents();
            const int auroraOrientations = action("defaultAllowedOrientations").toInt();
            if (view.rootObject()->property("allowedOrientations").toInt() != auroraOrientations ||
                action("pageStack.currentPage.allowedOrientations").toInt() != auroraOrientations) {
                std::fprintf(stderr, "Aurora orientation policy was not restored after unlocking\n");
                failed = true;
            }
            app.exit(failed ? 1 : 0);
        });
        return app.exec();
    }
    if (storeTest) {
        QTimer::singleShot(100, [&]() { action("pageStack.navigateBack(PageStackAction.Immediate)"); });
        QTimer::singleShot(200, [&]() {
            if (player.backs != 1 || player.closes != 0) failed = true;
            player.frame(true);
            emit player.gestureBackResult(0);
        });
        QTimer::singleShot(500, [&]() {
            if (player.managerReturns || player.closes || action("pageStack.depth").toInt() != 2) failed = true;
            action("pageStack.navigateBack(PageStackAction.Immediate)");
        });
        QTimer::singleShot(700, [&]() {
            if (player.backs != 2) failed = true;
            emit player.gestureBackResult(1);
        });
        QTimer::singleShot(1200, [&]() {
            if (player.managerReturns != 1 || player.closes || player.minimizes ||
                action("pageStack.depth").toInt() != 2) failed = true;
            action("pageStack.navigateBack(PageStackAction.Immediate)");
        });
        QTimer::singleShot(1400, [&]() {
            if (player.backs != 3) failed = true;
            player.frame(true);
            emit player.gestureBackResult(0);
        });
        QTimer::singleShot(1800, [&]() { emit player.appBackgrounded(); });
        QTimer::singleShot(2200, [&]() {
            if (player.managerReturns != 2 || player.closes || player.minimizes ||
                action("pageStack.depth").toInt() != 2) failed = true;
            if (failed) std::fprintf(stderr, "Store Back navigation failed\n");
            app.exit(failed ? 1 : 0);
        });
        return app.exec();
    }
    if (player.closeOnBackGesture) {
        QTimer::singleShot(700, [&]() {
            picker.request();
        });
        QTimer::singleShot(2000, [&]() {
            action("pageStack.navigateBack(PageStackAction.Immediate)");
        });
        QTimer::singleShot(3200, [&]() {
            if (player.backs != 0 || player.closes != 0 || picker.cancels != 1) {
                std::fprintf(stderr, "microG picker: backs=%d closes=%d cancels=%d failed=%d depth=%d\n",
                             player.backs, player.closes, picker.cancels, picker.failed,
                             action("pageStack.depth").toInt());
                failed = true;
            }
            action("pageStack.navigateBack(PageStackAction.Immediate)");
        });
        QTimer::singleShot(4400, [&]() {
            if (player.backs != 0 || player.closes != 1) {
                std::fprintf(stderr, "microG gesture: backs=%d closes=%d\n", player.backs, player.closes);
                failed = true;
            }
            app.exit(failed ? 1 : 0);
        });
        return app.exec();
    }
    QTimer::singleShot(100, [&]() {
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(150, [&]() {
        player.frame(false);
        if (player.backs != 1 || action("pageStack.depth").toInt() != 1) {
            std::fprintf(stderr, "first back: backs=%d depth=%d\n", player.backs, action("pageStack.depth").toInt());
            failed = true;
        }
        player.frame(true);
        emit player.gestureBackResult(0);
    });
    QTimer::singleShot(200, [&]() {
        action("pageStack.navigateBack(PageStackAction.Immediate)");
        picker.request();
    });
    QTimer::singleShot(700, [&]() {
        if (player.backs != 2 || action("pageStack.depth").toInt() != 3) {
            std::fprintf(stderr, "picker: backs=%d depth=%d\n", player.backs, action("pageStack.depth").toInt());
            failed = true;
        }
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(1000, [&]() {
        if (player.backs != 2 || picker.cancels != 1 || picker.failed != 0) {
            std::fprintf(stderr, "picker close: backs=%d cancels=%d failed=%d\n", player.backs, picker.cancels, picker.failed);
            failed = true;
        }
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(1200, [&]() {
        if (player.backs != 3 || action("pageStack.depth").toInt() != 1) {
            std::fprintf(stderr, "third back: backs=%d depth=%d\n", player.backs, action("pageStack.depth").toInt());
            failed = true;
        }
        player.frame(true);
        emit player.gestureBackResult(0);
    });
    QTimer::singleShot(1400, [&]() {
        if (player.backs != 3 || picker.cancels != 1 || picker.failed != 0 ||
                TestSurface::created != 1 || TestSurface::destroyed != 0) {
            std::fprintf(stderr, "restored: backs=%d cancels=%d failed=%d created=%d destroyed=%d\n",
                         player.backs, picker.cancels, picker.failed, TestSurface::created, TestSurface::destroyed);
            failed = true;
        }
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(9000, [&]() {
        if (player.backs != 4 || player.closes != 0 ||
                action("pageStack.depth").toInt() != 2 || TestSurface::created != 1 ||
                TestSurface::destroyed != 0) {
            std::fprintf(stderr, "timeout: backs=%d closes=%d depth=%d\n", player.backs, player.closes, action("pageStack.depth").toInt());
            failed = true;
        }
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(11000, [&]() {
        if (player.backs != 5 || action("pageStack.depth").toInt() != 1) {
            std::fprintf(stderr, "last back: backs=%d depth=%d\n", player.backs, action("pageStack.depth").toInt());
            failed = true;
        }
        player.frame(true);
        emit player.gestureBackResult(0);
    });
    QTimer::singleShot(12000, [&]() {
        if (player.backs != 5 || player.closes != 0 ||
                action("pageStack.depth").toInt() != 2) {
            std::fprintf(stderr, "last restore: backs=%d closes=%d depth=%d\n", player.backs, player.closes, action("pageStack.depth").toInt());
            failed = true;
        }
        action("pageStack.navigateBack(PageStackAction.Immediate)");
    });
    QTimer::singleShot(14000, [&]() {
        if (player.backs != 6 || action("pageStack.depth").toInt() != 1) {
            std::fprintf(stderr, "root back: backs=%d depth=%d\n", player.backs, action("pageStack.depth").toInt());
            failed = true;
        }
        emit player.gestureBackResult(1);
    });
    QTimer::singleShot(15500, [&]() {
        if (player.minimizes != 1 || action("pageStack.depth").toInt() != 2) {
            std::fprintf(stderr, "root restore: minimizes=%d depth=%d\n",
                         player.minimizes, action("pageStack.depth").toInt());
            failed = true;
        }
        std::fprintf(stderr, "preview navigation Silica test %s\n", failed ? "failed" : "passed");
        app.exit(failed ? 1 : 0);
    });
    return app.exec();
}
#include "preview_navigation_silica_test.moc"
