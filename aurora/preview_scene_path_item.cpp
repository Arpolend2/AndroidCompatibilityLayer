#include "preview_scene_path_item.h"
#include "native_scene_timings.h"

#include <QPainterPath>
#include <QPainterPathStroker>
#include <QOpenGLShaderProgram>
#include <QSGFlatColorMaterial>
#include <QSGGeometry>
#include <QSGGeometryNode>
#include <QSGMaterial>
#include <QVector4D>
#include <QtGui/private/qtriangulator_p.h>
#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>

namespace {

class LinearGradientMaterial;

class LinearGradientShader : public QSGMaterialShader
{
public:
    const char *const *attributeNames() const override
    {
        static const char *names[] = {"vertex", nullptr};
        return names;
    }

    void updateState(const RenderState &state, QSGMaterial *material, QSGMaterial *) override;

protected:
    const char *vertexShader() const override
    {
        return
            "attribute highp vec2 vertex;\n"
            "uniform highp mat4 qt_Matrix;\n"
            "uniform highp vec3 gradient;\n"
            "varying mediump float position;\n"
            "void main() {\n"
            "  position = dot(vec3(vertex, 1.0), gradient);\n"
            "  gl_Position = qt_Matrix * vec4(vertex, 0.0, 1.0);\n"
            "}\n";
    }
    const char *fragmentShader() const override
    {
        return
            "#ifdef GL_ES\n"
            "precision mediump float;\n"
            "#endif\n"
            "varying mediump float position;\n"
            "uniform vec4 firstColor;\n"
            "uniform vec4 lastColor;\n"
            "uniform float opacity;\n"
            "uniform int tile;\n"
            "void main() {\n"
            "  float t = position;\n"
            "  if (tile == 1) t = fract(t);\n"
            "  else if (tile == 2) t = 1.0 - abs(mod(t, 2.0) - 1.0);\n"
            "  vec4 c = mix(firstColor, lastColor, clamp(t, 0.0, 1.0));\n"
            "  float alpha = c.a * opacity;\n"
            "  gl_FragColor = vec4(c.rgb * alpha, alpha);\n"
            "}\n";
    }
};

class LinearGradientMaterial : public QSGMaterial
{
public:
    explicit LinearGradientMaterial(const PreviewSceneLinearGradient &value) : gradient(value)
    {
        setFlag(Blending);
        setFlag(RequiresFullMatrix);
    }
    QSGMaterialType *type() const override
    {
        static QSGMaterialType materialType;
        return &materialType;
    }
    QSGMaterialShader *createShader() const override { return new LinearGradientShader; }
    int compare(const QSGMaterial *other) const override
    {
        const std::less<const QSGMaterial *> less;
        return less(this, other) ? -1 : less(other, this) ? 1 : 0;
    }
    PreviewSceneLinearGradient gradient;
};

void LinearGradientShader::updateState(const RenderState &state, QSGMaterial *material, QSGMaterial *)
{
    const PreviewSceneLinearGradient &gradient = static_cast<LinearGradientMaterial *>(material)->gradient;
    if (state.isMatrixDirty())
        program()->setUniformValue("qt_Matrix", state.combinedMatrix());
    program()->setUniformValue("gradient", gradient.equation);
    program()->setUniformValue("firstColor", QVector4D(gradient.first.redF(), gradient.first.greenF(),
                                                        gradient.first.blueF(), gradient.first.alphaF()));
    program()->setUniformValue("lastColor", QVector4D(gradient.last.redF(), gradient.last.greenF(),
                                                       gradient.last.blueF(), gradient.last.alphaF()));
    program()->setUniformValue("opacity", float(state.opacity() * gradient.paintAlpha));
    program()->setUniformValue("tile", gradient.tile);
}

bool readCoordinate(const QVector<qreal> &data, int index, qreal *value)
{
    const qreal parsed = data.at(index);
    if (!std::isfinite(static_cast<double>(parsed)))
        return false;
    *value = parsed;
    return true;
}

QPainterPath pathFrom(const QVector<qreal> &data, int fillRule)
{
    QPainterPath path;
    path.setFillRule(fillRule == MEGLER_GFX_EVEN_ODD ? Qt::OddEvenFill : Qt::WindingFill);
    int i = 0;
    while (i < data.size()) {
        qreal rawVerb = 0;
        if (!readCoordinate(data, i++, &rawVerb) || rawVerb != std::floor(rawVerb))
            return QPainterPath();
        const int verb = static_cast<int>(rawVerb);
        const int needed = verb == MEGLER_GFX_PATH_MOVE || verb == MEGLER_GFX_PATH_LINE ? 2
                         : verb == MEGLER_GFX_PATH_QUAD ? 4
                         : verb == MEGLER_GFX_PATH_CUBIC ? 6
                         : verb == MEGLER_GFX_PATH_CLOSE ? 0 : -1;
        if (needed < 0 || data.size() - i < needed)
            return QPainterPath();

        qreal values[6] = {};
        for (int n = 0; n < needed; ++n) {
            if (!readCoordinate(data, i + n, &values[n]))
                return QPainterPath();
        }
        i += needed;

        switch (verb) {
        case MEGLER_GFX_PATH_MOVE:
            path.moveTo(values[0], values[1]);
            break;
        case MEGLER_GFX_PATH_LINE:
            path.lineTo(values[0], values[1]);
            break;
        case MEGLER_GFX_PATH_QUAD:
            path.quadTo(values[0], values[1], values[2], values[3]);
            break;
        case MEGLER_GFX_PATH_CUBIC:
            path.cubicTo(values[0], values[1], values[2], values[3], values[4], values[5]);
            break;
        case MEGLER_GFX_PATH_CLOSE:
            path.closeSubpath();
            break;
        }
    }
    return path;
}

int triangleIndex(const QVertexIndexVector &indices, int position)
{
    if (indices.type() == QVertexIndexVector::UnsignedInt)
        return static_cast<const quint32 *>(indices.data())[position];
    return static_cast<const quint16 *>(indices.data())[position];
}

void appendTriangles(QSGNode *root, const QPainterPath &path, const PreviewScenePathData &data)
{
    const QTriangleSet triangles = qTriangulate(path);
    const int count = triangles.indices.size();
    if (count < 3 || triangles.vertices.size() < 6)
        return;

    QSGGeometry *geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), count);
    geometry->setDrawingMode(GL_TRIANGLES);
    QSGGeometry::Point2D *vertices = geometry->vertexDataAsPoint2D();
    for (int i = 0; i < count; ++i) {
        const int index = triangleIndex(triangles.indices, i);
        if (index < 0 || index * 2 + 1 >= triangles.vertices.size()) {
            delete geometry;
            return;
        }
        vertices[i].set(static_cast<float>(triangles.vertices.at(index * 2)),
                        static_cast<float>(triangles.vertices.at(index * 2 + 1)));
    }

    QSGMaterial *material;
    if (data.linearGradient.enabled) {
        material = new LinearGradientMaterial(data.linearGradient);
    } else {
        QSGFlatColorMaterial *flat = new QSGFlatColorMaterial;
        flat->setColor(data.color);
        material = flat;
    }
    QSGGeometryNode *node = new QSGGeometryNode;
    node->setGeometry(geometry);
    node->setFlag(QSGNode::OwnsGeometry, true);
    node->setMaterial(material);
    node->setFlag(QSGNode::OwnsMaterial, true);
    root->appendChildNode(node);
}

Qt::PenCapStyle capStyle(int cap)
{
    return cap == MEGLER_GFX_CAP_ROUND ? Qt::RoundCap
         : cap == MEGLER_GFX_CAP_SQUARE ? Qt::SquareCap : Qt::FlatCap;
}

Qt::PenJoinStyle joinStyle(int join)
{
    return join == MEGLER_GFX_JOIN_ROUND ? Qt::RoundJoin
         : join == MEGLER_GFX_JOIN_BEVEL ? Qt::BevelJoin : Qt::MiterJoin;
}

}

PreviewScenePathItem::PreviewScenePathItem(QQuickItem *parent)
    : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

void PreviewScenePathItem::setPathData(const QVariantList &pathData)
{
    if (m_pathData == pathData)
        return;
    m_pathData = pathData;
    m_renderPathData.clear();
    m_renderPathData.reserve(pathData.size());
    for (const QVariant &value : pathData) {
        bool ok = false;
        const qreal coordinate = value.toDouble(&ok);
        m_renderPathData.append(ok ? coordinate : std::numeric_limits<qreal>::quiet_NaN());
    }
    m_geometryDirty = true;
    emit pathDataChanged();
    update();
}

void PreviewScenePathItem::setFillRule(int fillRule)
{
    if (m_fillRule == fillRule)
        return;
    m_fillRule = fillRule;
    m_geometryDirty = true;
    emit fillRuleChanged();
    update();
}

void PreviewScenePathItem::setColor(const QColor &color)
{
    if (m_color == color)
        return;
    m_color = color;
    emit colorChanged();
    update();
}

void PreviewScenePathItem::setStyle(int style)
{
    if (m_style == style)
        return;
    m_style = style;
    m_geometryDirty = true;
    emit styleChanged();
    update();
}

void PreviewScenePathItem::setStrokeWidth(qreal strokeWidth)
{
    if (m_strokeWidth == strokeWidth)
        return;
    m_strokeWidth = strokeWidth;
    m_geometryDirty = true;
    emit strokeWidthChanged();
    update();
}

void PreviewScenePathItem::setStrokeCap(int strokeCap)
{
    if (m_strokeCap == strokeCap)
        return;
    m_strokeCap = strokeCap;
    m_geometryDirty = true;
    emit strokeCapChanged();
    update();
}

void PreviewScenePathItem::setStrokeJoin(int strokeJoin)
{
    if (m_strokeJoin == strokeJoin)
        return;
    m_strokeJoin = strokeJoin;
    m_geometryDirty = true;
    emit strokeJoinChanged();
    update();
}

void PreviewScenePathItem::setMiterLimit(qreal miterLimit)
{
    if (m_miterLimit == miterLimit)
        return;
    m_miterLimit = miterLimit;
    m_geometryDirty = true;
    emit miterLimitChanged();
    update();
}

QSGNode *PreviewScenePathItem::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    NativeSceneTimedScope timing(NativeSceneTimings::Path);
    PreviewScenePathData data;
    data.path = m_renderPathData;
    data.fillRule = m_fillRule;
    data.color = m_color;
    data.style = m_style;
    data.strokeWidth = m_strokeWidth;
    data.strokeCap = m_strokeCap;
    data.strokeJoin = m_strokeJoin;
    data.miterLimit = m_miterLimit;
    const bool validSize = width() > 0 && height() > 0;
    QSGNode *node = previewSceneUpdatePathNode(oldNode, data, m_geometryDirty, validSize);
    if (!data.path.isEmpty() && validSize && data.color.isValid())
        m_geometryDirty = false;
    return node;
}

QSGNode *previewSceneUpdatePathNode(QSGNode *oldNode, const PreviewScenePathData &data,
                                    bool geometryDirty, bool validSize)
{
    if (data.path.isEmpty() || !validSize || !data.color.isValid()) {
        delete oldNode;
        return nullptr;
    }

    const QPainterPath path = oldNode && !geometryDirty ? QPainterPath()
                                                        : pathFrom(data.path, data.fillRule);
    return previewSceneUpdatePainterPathNode(oldNode, path, data, geometryDirty);
}

QSGNode *previewSceneUpdatePainterPathNode(QSGNode *oldNode, const QPainterPath &path,
                                           const PreviewScenePathData &data, bool geometryDirty)
{
    if (oldNode && !geometryDirty) {
        for (QSGNode *child = oldNode->firstChild(); child; child = child->nextSibling()) {
            QSGGeometryNode *node = static_cast<QSGGeometryNode *>(child);
            LinearGradientMaterial probe(data.linearGradient);
            const bool wasGradient = node->material()->type() == probe.type();
            if (wasGradient != data.linearGradient.enabled) {
                QSGMaterial *material;
                if (data.linearGradient.enabled)
                    material = new LinearGradientMaterial(data.linearGradient);
                else {
                    QSGFlatColorMaterial *flat = new QSGFlatColorMaterial;
                    flat->setColor(data.color);
                    material = flat;
                }
                node->setMaterial(material);
                node->markDirty(QSGNode::DirtyMaterial);
            } else if (wasGradient) {
                LinearGradientMaterial *material = static_cast<LinearGradientMaterial *>(node->material());
                if (material->gradient != data.linearGradient) {
                    material->gradient = data.linearGradient;
                    node->markDirty(QSGNode::DirtyMaterial);
                }
            } else {
                QSGFlatColorMaterial *material = static_cast<QSGFlatColorMaterial *>(node->material());
                if (material->color() != data.color) {
                    material->setColor(data.color);
                    node->markDirty(QSGNode::DirtyMaterial);
                }
            }
        }
        return oldNode;
    }

    delete oldNode;
    if (path.isEmpty())
        return nullptr;

    QSGNode *root = new QSGNode;
    if (data.style == MEGLER_GFX_FILL || data.style == MEGLER_GFX_FILL_AND_STROKE)
        appendTriangles(root, path, data);
    if (data.style == MEGLER_GFX_STROKE || data.style == MEGLER_GFX_FILL_AND_STROKE) {
        QPainterPathStroker stroker;
        stroker.setWidth(std::max<qreal>(1, data.strokeWidth));
        stroker.setCapStyle(capStyle(data.strokeCap));
        stroker.setJoinStyle(joinStyle(data.strokeJoin));
        stroker.setMiterLimit(std::max<qreal>(1, data.miterLimit));
        appendTriangles(root, stroker.createStroke(path), data);
    }
    if (!root->childCount()) {
        delete root;
        return nullptr;
    }
    return root;
}
