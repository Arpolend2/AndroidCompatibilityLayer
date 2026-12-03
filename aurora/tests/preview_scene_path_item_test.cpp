#include "../preview_scene_path_item.h"

#include <QGuiApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSurfaceFormat>
#include <QThread>
#include <cstdio>

class TestPathItem : public PreviewScenePathItem
{
public:
    QSGNode *createNode() { return updatePaintNode(nullptr, nullptr); }
    QSGNode *updateNode(QSGNode *node) { return updatePaintNode(node, nullptr); }
};

static bool expect(bool condition, const char *description)
{
    if (!condition)
        std::fprintf(stderr, "FAIL: %s\n", description);
    return condition;
}

int main(int argc, char **argv)
{
    const bool renderTest = argc == 2 && QByteArray(argv[1]) == QByteArrayLiteral("--render");
    if (argc > 2 || (argc == 2 && !renderTest))
        return 2;
    if (renderTest) {
        QCoreApplication::setAttribute(Qt::AA_UseOpenGLES);
        QSurfaceFormat format;
        format.setRenderableType(QSurfaceFormat::OpenGLES);
        format.setVersion(2, 0);
        QSurfaceFormat::setDefaultFormat(format);
    }
    QGuiApplication app(argc, argv);
    TestPathItem item;
    item.setSize(QSizeF(64, 64));
    item.setPathData(QVariantList() << MEGLER_GFX_PATH_MOVE << 8 << 8
                     << MEGLER_GFX_PATH_LINE << 48 << 8
                     << MEGLER_GFX_PATH_QUAD << 56 << 32 << 48 << 48
                     << MEGLER_GFX_PATH_LINE << 8 << 48
                     << MEGLER_GFX_PATH_CLOSE);
    item.setColor(QColor(220, 30, 50, 200));

    QSGNode *filled = item.createNode();
    QSGGeometryNode *fillNode = filled ? static_cast<QSGGeometryNode *>(filled->firstChild()) : nullptr;
    bool ok = expect(fillNode && fillNode->geometry()->vertexCount() >= 3,
                     "quadratic filled paths produce scene-graph triangles");
    if (fillNode) {
        QSGFlatColorMaterial *material = static_cast<QSGFlatColorMaterial *>(fillNode->material());
        ok = expect(material->color() == QColor(220, 30, 50, 200),
                    "path color and alpha reach the scene graph") && ok;
        const QSGGeometry *geometry = fillNode->geometry();
        item.setColor(Qt::blue);
        QSGNode *updated = item.updateNode(filled);
        QSGGeometryNode *updatedFill = updated ? static_cast<QSGGeometryNode *>(updated->firstChild()) : nullptr;
        ok = expect(updated == filled && updatedFill && updatedFill->geometry() == geometry &&
                    static_cast<QSGFlatColorMaterial *>(updatedFill->material())->color() == QColor(Qt::blue),
                    "color changes retain path geometry and update the material") && ok;
        filled = updated;
    }
    delete filled;

    item.setStyle(MEGLER_GFX_STROKE);
    item.setStrokeWidth(3);
    item.setStrokeCap(MEGLER_GFX_CAP_ROUND);
    item.setStrokeJoin(MEGLER_GFX_JOIN_BEVEL);
    QSGNode *stroked = item.createNode();
    QSGGeometryNode *strokeNode = stroked ? static_cast<QSGGeometryNode *>(stroked->firstChild()) : nullptr;
    ok = expect(strokeNode && strokeNode->geometry()->vertexCount() >= 3,
                "stroke paths produce scene-graph triangles") && ok;
    delete stroked;

    item.setPathData(QVariantList() << MEGLER_GFX_PATH_MOVE << 1);
    ok = expect(item.createNode() == nullptr, "malformed path data is rejected") && ok;
    if (!ok || !renderTest)
        return ok ? 0 : 1;

    QQuickWindow window;
    window.setColor(Qt::black);
    window.resize(64, 64);
    PreviewScenePathItem *renderedItem = new PreviewScenePathItem(window.contentItem());
    renderedItem->setSize(QSizeF(64, 64));
    renderedItem->setPathData(QVariantList() << MEGLER_GFX_PATH_MOVE << 8 << 8
                              << MEGLER_GFX_PATH_LINE << 56 << 8
                              << MEGLER_GFX_PATH_LINE << 32 << 56
                              << MEGLER_GFX_PATH_CLOSE);
    renderedItem->setColor(Qt::red);
    window.show();

    QElapsedTimer timer;
    timer.start();
    QImage frame;
    QColor inside;
    while (timer.elapsed() < 5000) {
        app.processEvents(QEventLoop::AllEvents, 50);
        frame = window.grabWindow();
        if (!frame.isNull()) {
            inside = frame.pixelColor(32, 24);
            if (inside.red() >= 240 && inside.green() <= 16 && inside.blue() <= 16)
                break;
        }
        QThread::msleep(10);
    }
    if (frame.size() != QSize(64, 64)) {
        std::fprintf(stderr, "Scene graph did not render the path item (%dx%d)\n",
                     frame.width(), frame.height());
        return 1;
    }
    inside = frame.pixelColor(32, 24);
    const QColor outside = frame.pixelColor(2, 2);
    if (inside.red() < 240 || inside.green() > 16 || inside.blue() > 16 ||
        outside != QColor(Qt::black)) {
        std::fprintf(stderr, "Scene graph path pixels were incorrect: inside=%s outside=%s\n",
                     qPrintable(inside.name(QColor::HexArgb)),
                     qPrintable(outside.name(QColor::HexArgb)));
        return 1;
    }
    return 0;
}
