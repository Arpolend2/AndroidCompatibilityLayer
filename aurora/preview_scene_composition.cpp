#include "preview_scene_composition.h"

#include "preview_scene_segment.h"
#include "refresh_offscreen_surface.h"
#include "native_scene_timings.h"
#include "../core/include/megler.h"

#include <QDataStream>
#include <QDateTime>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <QPainter>
#include <QSet>
#include <QTimer>
#include <QVariantMap>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QtGui/private/qtriangulator_p.h>
#include <qqml.h>
#include <cmath>

PreviewSceneClipMask::PreviewSceneClipMask(QQuickItem *parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents, true);
}

QVariant PreviewSceneClipMask::path() const
{
    return QVariant::fromValue(m_path);
}

void PreviewSceneClipMask::setPath(const QVariant &path)
{
    const QPainterPath next = path.value<QPainterPath>();
    if (previewSceneSameClipPath(m_path, next)) return;
    m_path = next;
    update();
    emit pathChanged();
}

void PreviewSceneClipMask::setDrawMask(bool draw)
{
    if (m_drawMask == draw) return;
    m_drawMask = draw;
    update();
    emit drawMaskChanged();
}

bool PreviewSceneClipMask::contains(const QPointF &point) const
{
    return QQuickItem::contains(point) && (m_path.isEmpty() || m_path.contains(point));
}

QSGNode *PreviewSceneClipMask::updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *)
{
    if (!m_drawMask || m_path.isEmpty()) {
        delete oldNode;
        return nullptr;
    }
    QSGGeometryNode *node = static_cast<QSGGeometryNode *>(oldNode);
    if (!node) {
        node = new QSGGeometryNode;
        node->setGeometry(new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), 0));
        node->setFlag(QSGNode::OwnsGeometry);
        QSGFlatColorMaterial *material = new QSGFlatColorMaterial;
        material->setColor(Qt::white);
        node->setMaterial(material);
        node->setFlag(QSGNode::OwnsMaterial);
    }
    const QTriangleSet triangles = qTriangulate(m_path);
    QSGGeometry *geometry = node->geometry();
    geometry->setDrawingMode(GL_TRIANGLES);
    geometry->allocate(triangles.indices.size());
    QSGGeometry::Point2D *vertices = geometry->vertexDataAsPoint2D();
    for (int i = 0; i < triangles.indices.size(); ++i) {
        const quint32 index = triangles.indices.type() == QVertexIndexVector::UnsignedInt
            ? static_cast<const quint32 *>(triangles.indices.data())[i]
            : static_cast<const quint16 *>(triangles.indices.data())[i];
        if (index >= quint32(triangles.vertices.size() / 2)) {
            geometry->allocate(0);
            qWarning("Native scene SurfaceView: invalid control clip geometry");
            break;
        }
        vertices[i].set(float(triangles.vertices.at(index * 2)), float(triangles.vertices.at(index * 2 + 1)));
    }
    node->markDirty(QSGNode::DirtyGeometry);
    return node;
}

namespace {

QByteArray controlKey(const PreviewSceneCommand &command, int index, quint32 occurrence)
{
    QByteArray key;
    QDataStream stream(&key, QIODevice::WriteOnly);
    if (command.identity.isEmpty()) {
        qWarning("Native scene control is missing its display-list identity");
        stream << quint8(0) << index;
    } else {
        stream << quint8(1) << command.identity << command.subIndex;
    }
    stream << occurrence;
    return key;
}

QVariantMap controlData(const PreviewSceneCommand &command)
{
    QVariantMap data;
    data.insert(QStringLiteral("type"), QStringLiteral("control"));
    data.insert(QStringLiteral("kind"), command.controlKind);
    data.insert(QStringLiteral("rect"), QVariantList() << command.rect.x() << command.rect.y()
                << command.rect.width() << command.rect.height());
    data.insert(QStringLiteral("clip"), QVariantList() << command.clip.x() << command.clip.y()
                << command.clip.width() << command.clip.height());
    data.insert(QStringLiteral("matrix"), QVariantList() << command.matrix.m11() << command.matrix.m12()
                << command.matrix.m21() << command.matrix.m22() << command.matrix.dx() << command.matrix.dy());
    data.insert(QStringLiteral("opacity"), command.opacity);
    data.insert(QStringLiteral("color"), command.color);
    data.insert(QStringLiteral("value"), command.controlValue);
    data.insert(QStringLiteral("secondary"), command.controlSecondary);
    data.insert(QStringLiteral("flags"), command.controlFlags);
    data.insert(QStringLiteral("semanticRole"), command.semanticRole);
    data.insert(QStringLiteral("semanticViewId"), command.semanticViewId);
    data.insert(QStringLiteral("semanticOccurrence"), command.semanticOccurrence);
    return data;
}

bool sameControlData(const QVariantMap &left, const QVariantMap &right)
{
    QVariantMap a = left;
    QVariantMap b = right;
    const QVariant leftPath = a.take(QStringLiteral("clipPath"));
    const QVariant rightPath = b.take(QStringLiteral("clipPath"));
    return leftPath.isValid() == rightPath.isValid() &&
        (!leftPath.isValid() || previewSceneSameClipPath(leftPath.value<QPainterPath>(), rightPath.value<QPainterPath>())) &&
        a == b;
}

QVariantMap textData(const PreviewSceneCommand &command, const QString &fontFamily, bool semanticEligible)
{
    QVariantMap data = controlData(command);
    data.insert(QStringLiteral("type"), QStringLiteral("text"));
    data.insert(QStringLiteral("text"), command.text);
    data.insert(QStringLiteral("x"), command.textX);
    data.insert(QStringLiteral("baseline"), command.baseline);
    data.insert(QStringLiteral("fontFamily"), fontFamily);
    data.insert(QStringLiteral("fontSize"), qRound(command.fontSize));
    data.insert(QStringLiteral("textScaleX"), command.textScaleX);
    data.insert(QStringLiteral("letterSpacing"), command.letterSpacing);
    data.insert(QStringLiteral("alignment"), command.alignment);
    data.insert(QStringLiteral("fakeBold"), command.fakeBold);
    const bool controlText = command.semanticRole == MEGLER_GFX_SEMANTIC_BUTTON_TEXT ||
                             command.semanticRole == MEGLER_GFX_SEMANTIC_EDIT_TEXT;
    const int role = command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_PAGE_TITLE
        ? MEGLER_GFX_SEMANTIC_PAGE_TITLE : command.semanticRole;
    data.insert(QStringLiteral("semanticRole"), semanticEligible || controlText ? role : 0);
    data.insert(QStringLiteral("semanticBounds"), QVariantList() << command.semanticBounds.x()
                << command.semanticBounds.y() << command.semanticBounds.width() << command.semanticBounds.height());
    return data;
}

bool nativeTextEligible(const PreviewSceneCommand &command)
{
    return command.clipPath.isEmpty() &&
           std::isfinite(double(command.fontSize)) && command.fontSize >= 1 && command.fontSize <= 8192 &&
           std::isfinite(double(command.textX)) && std::isfinite(double(command.baseline)) &&
           std::isfinite(double(command.textScaleX)) && std::isfinite(double(command.letterSpacing)) &&
           !command.text.contains(QLatin1Char('\n')) && !command.text.contains(QLatin1Char('\r'));
}

QColor panelTextColor(const PreviewSceneCommand &command, const QColor &primary, const QColor &highlight)
{
    QColor color = command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_PAGE_TITLE && highlight.isValid()
        ? highlight : primary;
    color.setAlphaF(color.alphaF() * command.color.alphaF());
    return color;
}

void logPanelText()
{
    static bool logged = false;
    if (!logged) {
        logged = true;
        qInfo("Native scene: panel text themed");
    }
}

void logPanelIcon()
{
    static bool logged = false;
    if (!logged) {
        logged = true;
        qInfo("Native scene: panel icon themed");
    }
}

bool colorFallback(const PreviewSceneCommand &command, PreviewSceneCommand *fallback)
{
    const qreal hi = command.controlValue;
    const qreal lo = command.controlSecondary;
    if (!std::isfinite(double(hi)) || !std::isfinite(double(lo)))
        return false;
    *fallback = command;
    fallback->style = MEGLER_GFX_FILL;
    const int flags = command.controlFlags & (MEGLER_GFX_CONTROL_FALLBACK_COLOR |
                                             MEGLER_GFX_CONTROL_FALLBACK_SHAPE |
                                             MEGLER_GFX_CONTROL_FALLBACK_UNDERLINE);
    if (command.controlKind == MEGLER_GFX_CONTROL_BUTTON && flags == MEGLER_GFX_CONTROL_FALLBACK_COLOR &&
        hi >= 0 && hi <= 65535 && lo >= 0 && lo <= 65535 &&
        hi == std::floor(hi) && lo == std::floor(lo)) {
        fallback->type = PreviewSceneCommand::Rectangle;
        fallback->color = QColor::fromRgba((quint32(hi) << 16) | quint32(lo));
        return true;
    }
    if (command.controlKind == MEGLER_GFX_CONTROL_BUTTON && flags == MEGLER_GFX_CONTROL_FALLBACK_SHAPE &&
        hi >= 0 && hi <= qMin(command.rect.width(), command.rect.height()) / 2 && lo == 0) {
        fallback->type = hi > 0 ? PreviewSceneCommand::RoundRectangle : PreviewSceneCommand::Rectangle;
        fallback->radiusX = fallback->radiusY = hi;
        return true;
    }
    if (command.controlKind == MEGLER_GFX_CONTROL_TEXT_FIELD && flags == MEGLER_GFX_CONTROL_FALLBACK_UNDERLINE &&
        hi >= 0 && hi <= command.rect.width() / 2 && lo > 0 && lo <= command.rect.height()) {
        fallback->type = PreviewSceneCommand::Rectangle;
        fallback->rect = QRectF(command.rect.x() + hi, command.rect.bottom() - lo,
                                command.rect.width() - 2 * hi, lo);
        return true;
    }
    return false;
}

}

PreviewSceneComposition::PreviewSceneComposition(QQuickItem *parent)
    : QQuickItem(parent)
{
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setInterval(16);
    connect(m_refreshTimer, &QTimer::timeout, this, &PreviewSceneComposition::renderRefresh);
}

void PreviewSceneComposition::setRefreshComponent(QQmlComponent *component)
{
    if (m_refreshComponent == component)
        return;
    m_refreshSurface.reset();
    m_refreshComponent = component;
    emit refreshComponentChanged();
    setFrame(m_commands);
}

void PreviewSceneComposition::setControlComponent(QQmlComponent *component)
{
    if (m_controlComponent == component)
        return;
    for (auto it = m_slots.begin(); it != m_slots.end();) {
        if (it.key().startsWith('c')) {
            delete it.value().item;
            it = m_slots.erase(it);
        } else {
            ++it;
        }
    }
    m_controlComponent = component;
    emit controlComponentChanged();
    updateFrame();
}

void PreviewSceneComposition::setTextComponent(QQmlComponent *component)
{
    if (m_textComponent == component)
        return;
    for (auto it = m_slots.begin(); it != m_slots.end();) {
        if (it.key().startsWith('t')) {
            delete it.value().item;
            it = m_slots.erase(it);
        } else {
            ++it;
        }
    }
    m_textComponent = component;
    emit textComponentChanged();
    updateFrame();
}

void PreviewSceneComposition::setFontFamily(const QString &fontFamily)
{
    if (m_fontFamily == fontFamily)
        return;
    m_fontFamily = fontFamily;
    emit fontFamilyChanged();
    updateFrame();
}

void PreviewSceneComposition::setFrame(const PreviewSceneFrame &commands)
{
    m_commands = commands;
    int start = -1;
    int end = -1;
    int startCount = 0;
    int endCount = 0;
    bool ambiguous = false;
    for (int i = 0; i < commands.size(); ++i) {
        const PreviewSceneCommand &command = commands.at(i);
        if (command.type != PreviewSceneCommand::Control)
            continue;
        if (command.controlKind == MEGLER_GFX_CONTROL_REFRESH_TARGET) {
            ++startCount;
            if (start >= 0) ambiguous = true;
            start = i;
        } else if (command.controlKind == MEGLER_GFX_CONTROL_REFRESH_TARGET_END) {
            ++endCount;
            if (end >= 0) ambiguous = true;
            end = i;
        }
    }
    bool valid = !ambiguous && start >= 0 && end > start;
    const char *invalidReason = "marker count or order";
    if (valid) {
        const PreviewSceneCommand &target = commands.at(start);
        const PreviewSceneCommand &last = commands.at(end);
        const bool matching = target.color.rgba() == last.color.rgba() &&
                target.rect == last.rect && target.matrix == last.matrix &&
                target.clip == last.clip && target.opacity == last.opacity;
        const bool supported =
                target.clipPath.isEmpty() && last.clipPath.isEmpty() &&
                target.matrix.type() <= QTransform::TxScale &&
                target.matrix.m11() > 0 && target.matrix.m22() > 0 &&
                target.rect.width() >= 1 && target.rect.width() <= 2048 &&
                target.rect.height() >= 1 && target.rect.height() <= 2048 &&
                !target.clip.isEmpty() && target.opacity > 0 &&
                (target.controlFlags & MEGLER_GFX_CONTROL_ENABLED);
        valid = matching && supported;
        invalidReason = matching ? "unsupported geometry or disabled" : "marker mismatch";
    }
    if (!valid) {
        if (m_refreshTargetValid)
            qInfo("PullToRefresh: target lost or ambiguous (%s, start=%d, end=%d)",
                  invalidReason, startCount, endCount);
        if (m_refreshPressed && m_refreshSurface)
            m_refreshSurface->touch(3, QPointF());
        m_refreshPressed = false;
        m_refreshTargetValid = false;
        m_refreshSurface.reset();
        m_refreshTimer->stop();
    } else {
        const PreviewSceneCommand target = commands.at(start);
        const bool changed = !m_refreshTargetValid ||
            m_refreshTarget.color.rgba() != target.color.rgba() ||
            m_refreshTarget.rect != target.rect || m_refreshTarget.matrix != target.matrix;
        const bool busy = target.controlFlags & MEGLER_GFX_CONTROL_ACTIVE;
        if (!m_refreshTargetValid)
            qInfo("PullToRefresh: Android target recognized");
        if (busy != m_refreshBusy || (changed && busy))
            qInfo("PullToRefresh: Android busy %s", busy ? "on" : "off");
        if (changed) {
            if (m_refreshPressed && m_refreshSurface)
                m_refreshSurface->touch(3, QPointF());
            m_refreshPressed = false;
            m_refreshSurface.reset();
        }
        m_refreshTarget = target;
        m_refreshTargetValid = true;
        m_refreshBusy = busy;
        if (!m_refreshSurface && m_refreshComponent && window()) {
            std::shared_ptr<RefreshOffscreenSurface> surface(new RefreshOffscreenSurface);
            if (surface->initialize(m_refreshComponent, qmlContext(this), window(),
                                    target.rect.size().toSize())) {
                m_refreshSurface = surface;
                qInfo("PullToRefresh: Aurora offscreen ready");
            } else {
                qWarning("PullToRefresh: Aurora offscreen unavailable");
            }
        }
        if (m_refreshSurface) {
            if (!m_refreshSurface->setBusy(m_refreshBusy))
                qWarning("PullToRefresh: cannot synchronize Android state");
            if (m_refreshBusy || m_refreshPressed)
                m_refreshTimer->start();
            else {
                m_refreshUntil = QDateTime::currentMSecsSinceEpoch() + 1500;
                m_refreshTimer->start();
            }
        }
    }
    updateFrame();
}

void PreviewSceneComposition::setWebViewItem(int id, QQuickItem *browser)
{
    if (id <= 0 || m_webViewItems.value(id) == browser)
        return;
    if (browser)
        m_webViewItems.insert(id, browser);
    else
        m_webViewItems.remove(id);
    updateFrame();
}

void PreviewSceneComposition::mirrorTouch(int phase, const QPointF &scenePoint, int pointer)
{
    if (phase == 0) {
        m_refreshPointers.insert(pointer);
        if (m_refreshPointers.size() != 1) {
            if (m_refreshPressed && m_refreshSurface)
                m_refreshSurface->touch(3, QPointF());
            m_refreshPressed = false;
            m_refreshMultitouch = true;
            m_refreshUntil = QDateTime::currentMSecsSinceEpoch() + 1500;
            m_refreshTimer->start();
            return;
        }
        m_refreshMultitouch = false;
        if (!m_refreshTargetValid || !m_refreshSurface) return;
        bool invertible = false;
        const QPointF local = m_refreshTarget.matrix.inverted(&invertible).map(scenePoint);
        if (!invertible || !m_refreshTarget.rect.contains(local) || !m_refreshTarget.clip.contains(local))
            return;
        m_refreshPointer = pointer;
        m_refreshPressed = m_refreshSurface->touch(0, local - m_refreshTarget.rect.topLeft());
        if (m_refreshPressed) {
            qInfo("PullToRefresh: touch mirrored");
            m_refreshTimer->start();
        }
        return;
    }
    if (!m_refreshMultitouch && m_refreshPressed && pointer == m_refreshPointer && m_refreshSurface) {
        bool invertible = false;
        const QPointF local = m_refreshTarget.matrix.inverted(&invertible).map(scenePoint);
        if (invertible)
            m_refreshSurface->touch(phase, local - m_refreshTarget.rect.topLeft());
        if (phase == 2 || phase == 3) {
            m_refreshPressed = false;
            m_refreshUntil = QDateTime::currentMSecsSinceEpoch() + 1500;
            m_refreshTimer->start();
        }
    }
    if (phase == 2) m_refreshPointers.remove(pointer);
    if (phase == 3) m_refreshPointers.clear();
}

void PreviewSceneComposition::renderRefresh()
{
    if (!m_refreshSurface || !m_refreshTargetValid) {
        m_refreshTimer->stop();
        return;
    }
    if (!m_refreshSurface->render()) {
        qWarning("PullToRefresh: offscreen render failed");
        m_refreshSurface.reset();
        m_refreshTimer->stop();
    }
    updateFrame();
    if (!m_refreshPressed && !m_refreshBusy &&
        QDateTime::currentMSecsSinceEpoch() >= m_refreshUntil)
        m_refreshTimer->stop();
}

void PreviewSceneComposition::setPanelPrimaryColor(const QColor &color)
{
    if (m_panelPrimaryColor == color) return;
    m_panelPrimaryColor = color;
    emit panelPrimaryColorChanged();
    updateFrame();
}

void PreviewSceneComposition::setPanelHighlightColor(const QColor &color)
{
    if (m_panelHighlightColor == color) return;
    m_panelHighlightColor = color;
    emit panelHighlightColorChanged();
    updateFrame();
}

void PreviewSceneComposition::geometryChanged(const QRectF &newGeometry, const QRectF &oldGeometry)
{
    QQuickItem::geometryChanged(newGeometry, oldGeometry);
    if (newGeometry.size() != oldGeometry.size())
        updateFrame();
}

void PreviewSceneComposition::itemChange(ItemChange change, const ItemChangeData &data)
{
    QQuickItem::itemChange(change, data);
    if (change == ItemSceneChange) {
        m_refreshSurface.reset();
        m_refreshTargetValid = false;
        m_refreshPressed = false;
        m_refreshPointers.clear();
        m_refreshMultitouch = false;
        m_refreshTimer->stop();
        if (data.window)
            QTimer::singleShot(0, this, [this]() { setFrame(m_commands); });
    }
}

void PreviewSceneComposition::updateFrame()
{
    QSet<QByteArray> seen;
    QHash<QByteArray, quint32> occurrences;
    PreviewSceneFrame graphics;
    int z = 0;
    int graphicsIndex = 0;
    bool sawRefresh = false;
    QHash<quint32, int> semanticTextCounts;
    QHash<quint32, QPair<quint32, int>> controlOwners;
    QSet<quint32> readyPanels;
    for (const PreviewSceneCommand &command : m_commands) {
        if (command.type == PreviewSceneCommand::Text && command.semanticRole && command.semanticViewId)
            ++semanticTextCounts[command.semanticViewId];
        if (command.type == PreviewSceneCommand::Control && command.semanticOccurrence &&
            command.semanticViewId &&
            ((command.semanticRole == MEGLER_GFX_SEMANTIC_BUTTON_TEXT &&
              command.controlKind == MEGLER_GFX_CONTROL_BUTTON) ||
             (command.semanticRole == MEGLER_GFX_SEMANTIC_EDIT_TEXT &&
              command.controlKind == MEGLER_GFX_CONTROL_TEXT_FIELD)))
            controlOwners.insert(command.semanticOccurrence, qMakePair(command.semanticViewId, command.semanticRole));
    }
    const auto flushGraphics = [&]() {
        if (graphics.isEmpty())
            return;
        const QByteArray key = QByteArrayLiteral("g") + QByteArray::number(graphicsIndex++);
        seen.insert(key);
        Slot &slot = m_slots[key];
        PreviewSceneSegment *segment = static_cast<PreviewSceneSegment *>(slot.item);
        if (!segment) {
            segment = new PreviewSceneSegment(this);
            slot.item = segment;
        }
        segment->setSize(QSizeF(width(), height()));
        segment->setFontFamily(m_fontFamily);
        segment->setZ(z++);
        segment->setCommands(graphics);
        graphics.clear();
    };
    for (int i = 0; i < m_commands.size(); ++i) {
        const PreviewSceneCommand &command = m_commands.at(i);
        if (command.type == PreviewSceneCommand::FallbackEnd)
            continue;
        if (command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_RIPPLE) {
            const bool panelReady = readyPanels.contains(command.panelOccurrence);
            if ((command.type == PreviewSceneCommand::Control &&
                 command.controlKind == MEGLER_GFX_CONTROL_PANEL_HIGHLIGHT && !panelReady) ||
                    (command.type != PreviewSceneCommand::Control && panelReady))
                continue;
        }
        if (command.type == PreviewSceneCommand::Control &&
            command.controlKind == MEGLER_GFX_CONTROL_REFRESH_TARGET)
            continue;
        if (command.type == PreviewSceneCommand::Control &&
            command.controlKind == MEGLER_GFX_CONTROL_REFRESH_TARGET_END) {
            if (m_refreshTargetValid && m_refreshSurface && m_refreshSurface->frame() &&
                command.color.rgba() == m_refreshTarget.color.rgba() &&
                (m_refreshTarget.controlFlags &
                 (MEGLER_GFX_CONTROL_CHECKED | MEGLER_GFX_CONTROL_ACTIVE))) {
                PreviewSceneCommand image = command;
                image.type = PreviewSceneCommand::EglTexture;
                image.eglFrame = m_refreshSurface->frame();
                image.sourceRect = QRectF(QPointF(), QSizeF(image.eglFrame->frame.width,
                                                           image.eglFrame->frame.height));
                graphics.append(image);
            }
            continue;
        }
        if (command.type == PreviewSceneCommand::Text && m_textComponent && nativeTextEligible(command)) {
            const QByteArray base = QByteArrayLiteral("t") + controlKey(command, i, 0);
            const quint32 occurrence = occurrences.value(base, 0);
            occurrences.insert(base, occurrence + 1);
            const QByteArray key = QByteArrayLiteral("t") + controlKey(command, i, occurrence);
            Slot &slot = m_slots[key];
            if (!slot.item) {
                QObject *object = m_textComponent->create(qmlContext(this));
                slot.item = qobject_cast<QQuickItem *>(object);
                if (!slot.item || slot.item->metaObject()->indexOfProperty("command") < 0) {
                    qWarning("Native scene could not create a text delegate: %s",
                             qPrintable(m_textComponent->errorString()));
                    delete object;
                    slot.item = nullptr;
                } else {
                    slot.item->setParent(this);
                    slot.item->setParentItem(this);
                    NativeSceneTimings::instance().delegateCreated();
                }
            }
            if (slot.item) {
                const bool semanticEligible = semanticTextCounts.value(command.semanticViewId) == 1 &&
                    command.semanticBounds.width() > 0 && command.semanticBounds.height() > 0 &&
                    command.clip.contains(command.semanticBounds);
                QVariantMap data = textData(command, m_fontFamily, semanticEligible);
                const bool themedPanelText = (command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_TEXT ||
                     command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_PAGE_TITLE) &&
                        readyPanels.contains(command.panelOccurrence) && m_panelPrimaryColor.isValid();
                if (themedPanelText)
                    data.insert(QStringLiteral("color"),
                                panelTextColor(command, m_panelPrimaryColor, m_panelHighlightColor));
                if (slot.controlData != data && !slot.item->setProperty("command", data)) {
                    qWarning("Native scene could not update a text delegate");
                    delete slot.item;
                    slot.item = nullptr;
                } else {
                    slot.controlData = data;
                    if (themedPanelText) logPanelText();
                    static bool labelLogged = false;
                    if (!labelLogged) {
                        labelLogged = true;
                        qInfo("Native scene: Silica Label active");
                    }
                    static bool ownershipLogged = false;
                    if (!ownershipLogged && command.semanticOccurrence && command.semanticViewId &&
                        controlOwners.contains(command.semanticOccurrence) &&
                        controlOwners.value(command.semanticOccurrence) ==
                            qMakePair(command.semanticViewId, command.semanticRole)) {
                        ownershipLogged = true;
                        qInfo("Native scene: control text ownership linked");
                    }
                    QQuickItem *textItem = slot.item;
                    flushGraphics();
                    seen.insert(key);
                    textItem->setSize(QSizeF(width(), height()));
                    textItem->setZ(z++);
                    continue;
                }
            }
        }
        if (command.type != PreviewSceneCommand::Control) {
            PreviewSceneCommand graphicsCommand = command;
            if (command.type == PreviewSceneCommand::Text &&
                (command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_TEXT ||
                 command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_PAGE_TITLE) &&
                readyPanels.contains(command.panelOccurrence) && m_panelPrimaryColor.isValid())
            {
                graphicsCommand.color = panelTextColor(command, m_panelPrimaryColor, m_panelHighlightColor);
                logPanelText();
            }
            const bool panelIcon = readyPanels.contains(command.panelOccurrence) &&
                (command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_ICON ||
                 command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_ICON_ACTIVE);
            const QColor tint = command.semanticRole == MEGLER_GFX_SEMANTIC_PANEL_ICON_ACTIVE
                ? m_panelHighlightColor : m_panelPrimaryColor;
            if (panelIcon && tint.isValid()) {
                if (command.type == PreviewSceneCommand::Bitmap && !command.image.isNull()) {
                    const QString key = QString::number(command.image.cacheKey()) + QLatin1Char(':') +
                                        QString::number(tint.rgba());
                    QImage *cached = m_panelIconCache.object(key);
                    if (!cached) {
                        QImage image = command.image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
                        if (image.isNull()) {
                            qWarning("Native scene could not tint a panel icon");
                        } else {
                            QPainter painter(&image);
                            painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
                            painter.fillRect(image.rect(), tint);
                            painter.end();
                            const qint64 bytes = qint64(image.bytesPerLine()) * image.height();
                            if (bytes > 0 && bytes <= qint64(m_panelIconCache.maxCost()) * 1024) {
                                m_panelIconCache.insert(key, new QImage(image), int((bytes + 1023) / 1024));
                                cached = m_panelIconCache.object(key);
                            } else {
                                graphicsCommand.image = image;
                            }
                        }
                    }
                    if (cached) graphicsCommand.image = *cached;
                    if (cached || graphicsCommand.image.cacheKey() != command.image.cacheKey()) logPanelIcon();
                } else if (command.type == PreviewSceneCommand::Rectangle ||
                           command.type == PreviewSceneCommand::RoundRectangle ||
                           command.type == PreviewSceneCommand::Ellipse ||
                           command.type == PreviewSceneCommand::Path) {
                    graphicsCommand.color = tint;
                    graphicsCommand.color.setAlphaF(tint.alphaF() * command.color.alphaF());
                    if (graphicsCommand.linearGradient.enabled) {
                        const qreal firstAlpha = command.linearGradient.first.alphaF();
                        const qreal lastAlpha = command.linearGradient.last.alphaF();
                        graphicsCommand.linearGradient.first = tint;
                        graphicsCommand.linearGradient.first.setAlphaF(tint.alphaF() * firstAlpha);
                        graphicsCommand.linearGradient.last = tint;
                        graphicsCommand.linearGradient.last.setAlphaF(tint.alphaF() * lastAlpha);
                    }
                    logPanelIcon();
                }
            }
            graphics.append(graphicsCommand);
            continue;
        }
        int recordedEnd = -1;
        if (command.hasRecordedFallback) {
            if (command.controlKind == MEGLER_GFX_CONTROL_BUSY)
                sawRefresh = true;
            for (int j = i + 1; j < m_commands.size(); ++j) {
                if (m_commands.at(j).type == PreviewSceneCommand::FallbackEnd) {
                    recordedEnd = j;
                    break;
                }
                if (m_commands.at(j).hasRecordedFallback)
                    break;
            }
            if (recordedEnd < 0) {
                qWarning("Native scene: incomplete recorded control fallback");
                continue;
            }
        }
        const QByteArray base = controlKey(command, i, 0);
        const quint32 occurrence = occurrences.value(base, 0);
        occurrences.insert(base, occurrence + 1);
        if (occurrence)
            qWarning("Native scene received a duplicate control identity");
        const QByteArray controlAnchor = controlKey(command, i, occurrence);
        const QByteArray key = QByteArrayLiteral("c") + controlAnchor;
        Slot &slot = m_slots[key];
        if (!slot.item && m_controlComponent) {
            QQmlContext *context = qmlContext(this);
            QObject *object = m_controlComponent->create(context);
            slot.item = qobject_cast<QQuickItem *>(object);
            if (!slot.item) {
                qWarning("Native scene could not create a QML control: %s",
                         qPrintable(m_controlComponent->errorString()));
                delete object;
            } else {
                slot.item->setParent(this);
                slot.item->setParentItem(this);
                NativeSceneTimings::instance().delegateCreated();
            }
        }
        const bool canObserveReady = slot.item &&
            slot.item->metaObject()->indexOfSignal("controlReadyChanged()") >= 0;
        if (canObserveReady && (command.hasRecordedFallback ||
                                command.controlKind == MEGLER_GFX_CONTROL_PANEL_HIGHLIGHT))
            connect(slot.item, SIGNAL(controlReadyChanged()), this, SLOT(updateFrame()),
                    Qt::ConnectionType(Qt::QueuedConnection | Qt::UniqueConnection));
        PreviewSceneCommand fallback;
        const bool hasFallback = colorFallback(command, &fallback);
        QVariantMap data = controlData(command);
        data.insert(QStringLiteral("complexClip"), !command.clipPath.isEmpty());
        data.insert(QStringLiteral("clipPath"), QVariant::fromValue(
            QTransform::fromTranslate(-command.clip.x(), -command.clip.y()).map(command.clipPath)));
        if (!command.clipPath.isEmpty()) {
            static bool clipLogged = false;
            if (!clipLogged) {
                clipLogged = true;
                qInfo("Native scene SurfaceView: GPU control clip requested");
            }
        }
        if (command.controlKind == MEGLER_GFX_CONTROL_WEBVIEW) {
            const int webViewId = command.controlFlags;
            data.insert(QStringLiteral("webViewItem"),
                        QVariant::fromValue(static_cast<QObject *>(m_webViewItems.value(webViewId).data())));
        }
        if (slot.item && !sameControlData(slot.controlData, data)) {
            if (!slot.item->setProperty("command", data)) {
                qWarning("Native scene control has no command property");
                if (hasFallback || command.hasRecordedFallback) {
                    delete slot.item;
                    slot.item = nullptr;
                }
            } else {
                slot.controlData = data;
            }
        }
        if ((hasFallback || command.hasRecordedFallback) &&
            (!slot.item || !slot.item->property("controlReady").toBool() ||
             (command.hasRecordedFallback && !canObserveReady))) {
            if (slot.item && command.hasRecordedFallback) {
                slot.item->setVisible(false);
                seen.insert(key);
            } else if (slot.item) {
                delete slot.item;
                slot.item = nullptr;
            }
            if (!slot.item)
                m_slots.remove(key);
            if (hasFallback)
                graphics.append(fallback);
            if (command.controlKind == MEGLER_GFX_CONTROL_BUSY && command.hasRecordedFallback &&
                    m_refreshDiagnostic != 0) {
                m_refreshDiagnostic = 0;
                qInfo("Bandcamp refresh: Android scene fallback active");
            }
            continue;
        }
        if (command.hasRecordedFallback) {
            if (command.controlKind == MEGLER_GFX_CONTROL_WIDGET_BUSY) {
                static bool busyLogged = false;
                if (!busyLogged) {
                    busyLogged = true;
                    qInfo("Native scene: Silica widget BusyIndicator active");
                }
            } else if (command.controlKind == MEGLER_GFX_CONTROL_WIDGET_PROGRESS) {
                static bool progressLogged = false;
                if (!progressLogged) {
                    progressLogged = true;
                    qInfo("Native scene: Silica widget ProgressBar active");
                }
            } else if (command.controlKind == MEGLER_GFX_CONTROL_WIDGET_PROGRESS_CIRCLE) {
                static bool circleLogged = false;
                if (!circleLogged) {
                    circleLogged = true;
                    qInfo("Native scene: Silica widget ProgressCircle active");
                }
            }
            if (command.controlKind == MEGLER_GFX_CONTROL_BUSY && m_refreshDiagnostic != 1) {
                m_refreshDiagnostic = 1;
                qInfo("Bandcamp refresh: Silica BusyIndicator active");
            }
            i = recordedEnd;
        }
        if (command.controlKind == MEGLER_GFX_CONTROL_PANEL && command.panelOccurrence && slot.item &&
                slot.item->property("controlReady").toBool()) {
            readyPanels.insert(command.panelOccurrence);
            static bool panelLogged = false;
            if (!panelLogged) {
                panelLogged = true;
                qInfo("Native scene: Aurora AppBar panel active");
            }
        }
        if (command.controlKind == MEGLER_GFX_CONTROL_PANEL_HIGHLIGHT && slot.item &&
                slot.item->property("controlReady").toBool()) {
            static bool highlightLogged = false;
            if (!highlightLogged) {
                highlightLogged = true;
                qInfo("Native scene: panel press highlight active");
            }
        }
        if (hasFallback && slot.item) {
            static bool buttonLogged = false;
            static bool fieldLogged = false;
            if (command.controlKind == MEGLER_GFX_CONTROL_BUTTON && !buttonLogged) {
                buttonLogged = true;
                qInfo("Native scene: Silica Button active");
            } else if (command.controlKind == MEGLER_GFX_CONTROL_TEXT_FIELD && !fieldLogged) {
                fieldLogged = true;
                qInfo("Native scene: Silica TextField background active");
            }
        }
        QQuickItem *controlItem = slot.item;
        flushGraphics();
        seen.insert(key);
        if (!controlItem) {
            qWarning("Native scene has no QML component for a control");
            ++z;
            continue;
        }
        controlItem->setSize(QSizeF(width(), height()));
        controlItem->setVisible(true);
        controlItem->setZ(z++);
    }
    flushGraphics();
    if (!sawRefresh)
        m_refreshDiagnostic = -1;
    for (auto it = m_slots.begin(); it != m_slots.end();) {
        if (!seen.contains(it.key())) {
            delete it.value().item;
            it = m_slots.erase(it);
        } else {
            ++it;
        }
    }
}
