#include "preview_scene_transform.h"

#include <QMatrix4x4>

PreviewSceneTransform::PreviewSceneTransform(QObject *parent)
    : QQuickTransform(parent),
      m_matrix(QVariantList() << 1 << 0 << 0 << 1 << 0 << 0)
{
}

void PreviewSceneTransform::setMatrix(const QVariantList &matrix)
{
    if (m_matrix == matrix)
        return;
    m_matrix = matrix;
    update();
    emit matrixChanged();
}

void PreviewSceneTransform::applyTo(QMatrix4x4 *matrix) const
{
    if (!matrix || m_matrix.size() != 6)
        return;

    QMatrix4x4 affine;
    affine(0, 0) = m_matrix.at(0).toFloat();
    affine(0, 1) = m_matrix.at(2).toFloat();
    affine(0, 3) = m_matrix.at(4).toFloat();
    affine(1, 0) = m_matrix.at(1).toFloat();
    affine(1, 1) = m_matrix.at(3).toFloat();
    affine(1, 3) = m_matrix.at(5).toFloat();
    *matrix *= affine;
}
