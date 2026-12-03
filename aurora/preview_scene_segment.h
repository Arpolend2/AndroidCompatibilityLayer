#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_SEGMENT_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_SEGMENT_H

#include "preview_scene_frame.h"

#include <QQuickItem>

class PreviewSceneSegment : public QQuickItem
{
public:
    explicit PreviewSceneSegment(QQuickItem *parent = nullptr);
    ~PreviewSceneSegment() override;
    void setCommands(const PreviewSceneFrame &commands);
    const PreviewSceneFrame &commands() const { return m_commands; }
    void setFontFamily(const QString &fontFamily);

protected:
    QSGNode *updatePaintNode(QSGNode *oldNode, UpdatePaintNodeData *) override;

private:
    PreviewSceneFrame m_commands;
    QString m_fontFamily;
};

#endif
