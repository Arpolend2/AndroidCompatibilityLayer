#include "preview_scene_command_model.h"
#include "native_scene_timings.h"

#include <algorithm>

namespace {
const int CommandRole = Qt::UserRole + 1;
}

PreviewSceneCommandModel::PreviewSceneCommandModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

void PreviewSceneCommandModel::noteDelegateCreated()
{
    NativeSceneTimings::instance().delegateCreated();
}

int PreviewSceneCommandModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_commands.size();
}

QVariant PreviewSceneCommandModel::data(const QModelIndex &index, int role) const
{
    if (role != CommandRole || !index.isValid() || index.row() < 0 ||
        index.row() >= m_commands.size())
        return QVariant();
    return m_commands.at(index.row());
}

QHash<int, QByteArray> PreviewSceneCommandModel::roleNames() const
{
    return {{CommandRole, QByteArrayLiteral("commandData")}};
}

void PreviewSceneCommandModel::setCommands(const QVariantList &commands)
{
    const int common = std::min(m_commands.size(), commands.size());
    bool changed = false;
    for (int i = 0; i < common; ++i) {
        if (m_commands.at(i) == commands.at(i))
            continue;
        m_commands[i] = commands.at(i);
        emit dataChanged(index(i, 0), index(i, 0), QVector<int>() << CommandRole);
        changed = true;
    }
    if (m_commands.size() > commands.size()) {
        beginRemoveRows(QModelIndex(), commands.size(), m_commands.size() - 1);
        while (m_commands.size() > commands.size())
            m_commands.removeLast();
        endRemoveRows();
        changed = true;
    } else if (m_commands.size() < commands.size()) {
        const int first = m_commands.size();
        beginInsertRows(QModelIndex(), first, commands.size() - 1);
        for (int i = first; i < commands.size(); ++i)
            m_commands.append(commands.at(i));
        endInsertRows();
        changed = true;
    }
    if (changed)
        emit commandsChanged();
}
