#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_TRANSFORM_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_TRANSFORM_H

#include <QQuickItem>
#include <QVariantList>

class PreviewSceneTransform : public QQuickTransform
{
    Q_OBJECT
    Q_PROPERTY(QVariantList matrix READ matrix WRITE setMatrix NOTIFY matrixChanged)

public:
    explicit PreviewSceneTransform(QObject *parent = nullptr);

    QVariantList matrix() const { return m_matrix; }
    void setMatrix(const QVariantList &matrix);
    void applyTo(QMatrix4x4 *matrix) const override;

signals:
    void matrixChanged();

private:
    QVariantList m_matrix;
};

#endif
