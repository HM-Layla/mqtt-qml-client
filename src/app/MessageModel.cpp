#include "MessageModel.h"

MessageModel::MessageModel(QObject *parent)
    : QAbstractListModel(parent)
{
}

int MessageModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_messages.size());
}

QVariant MessageModel::data(const QModelIndex &index, int role) const
{
    if (!checkIndex(index, CheckIndexOption::IndexIsValid | CheckIndexOption::ParentIsInvalid)) {
        return {};
    }

    const Message &message = m_messages.at(index.row());
    switch (role) {
    case TopicRole: return message.topic;
    case PayloadRole: return message.payload;
    case QosRole: return message.qos;
    case RetainedRole: return message.retained;
    case IncomingRole: return message.direction == Incoming;
    case TimeRole: return message.time.toString(QStringLiteral("HH:mm:ss.zzz"));
    case StatusRole: return statusText(message);
    default: return {};
    }
}

QHash<int, QByteArray> MessageModel::roleNames() const
{
    return {
        {TopicRole, "topic"},
        {PayloadRole, "payload"},
        {QosRole, "qos"},
        {RetainedRole, "retained"},
        {IncomingRole, "incoming"},
        {TimeRole, "time"},
        {StatusRole, "status"},
    };
}

void MessageModel::addMessage(Direction direction, const QString &topic, const QString &payload,
                              int qos, bool retained, quint16 packetId)
{
    beginInsertRows({}, 0, 0);
    m_messages.prepend({direction, topic, payload, qos, retained, packetId,
                        QDateTime::currentDateTime(), false});
    endInsertRows();

    if (m_messages.size() > kMaxMessages) {
        const int last = static_cast<int>(m_messages.size()) - 1;
        beginRemoveRows({}, last, last);
        m_messages.removeLast();
        endRemoveRows();
    }
    emit countChanged();
}

void MessageModel::markAcknowledged(quint16 packetId)
{
    for (int row = 0; row < m_messages.size(); ++row) {
        Message &message = m_messages[row];
        if (message.direction == Outgoing && message.qos > 0 && !message.acknowledged
            && message.packetId == packetId) {
            message.acknowledged = true;
            const QModelIndex changed = index(row);
            emit dataChanged(changed, changed, {StatusRole});
            return;
        }
    }
}

void MessageModel::clear()
{
    if (m_messages.isEmpty()) {
        return;
    }
    beginResetModel();
    m_messages.clear();
    endResetModel();
    emit countChanged();
}

QString MessageModel::statusText(const Message &message)
{
    if (message.direction == Incoming) {
        return {};
    }
    if (message.qos == 0) {
        return tr("sent");
    }
    return message.acknowledged ? tr("acknowledged by broker") : tr("waiting for PUBACK");
}
