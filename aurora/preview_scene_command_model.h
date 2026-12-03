#ifndef ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_COMMAND_MODEL_H
#define ANDROID_COMPATIBILITY_LAYER_AURORA_PREVIEW_SCENE_COMMAND_MODEL_H

#include <QAbstractListModel>
#include <QVariantList>

class PreviewSceneCommandModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QVariantList commands READ commands WRITE setCommands NOTIFY commandsChanged)

public:
    explicit PreviewSceneCommandModel(QObject *parent = nullptr);
    QVariantList commands() const { return m_commands; }
    void setCommands(const QVariantList &commands);
    Q_INVOKABLE void noteDelegateCreated();
    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

signals:
    void commandsChanged();

private:
    QVariantList m_commands;
};

#endif
