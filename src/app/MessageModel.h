#pragma once

#include <QAbstractListModel>
#include <QDateTime>
#include <QList>
#include <QtQml/qqmlregistration.h>

// List of messages sent and received, newest first, exposed to QML.
class MessageModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("MessageModel is owned by MqttClient")
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)

public:
    enum Direction { Incoming, Outgoing };
    Q_ENUM(Direction)

    enum Role {
        TopicRole = Qt::UserRole + 1,
        PayloadRole,
        QosRole,
        RetainedRole,
        IncomingRole,
        TimeRole,
        StatusRole,
    };

    // Oldest messages are dropped past this limit so memory stays bounded.
    static constexpr int kMaxMessages = 1000;

    explicit MessageModel(QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void addMessage(Direction direction, const QString &topic, const QString &payload, int qos,
                    bool retained, quint16 packetId);
    void markAcknowledged(quint16 packetId);

    Q_INVOKABLE void clear();

signals:
    void countChanged();

private:
    struct Message
    {
        Direction direction;
        QString topic;
        QString payload;
        int qos;
        bool retained;
        quint16 packetId;
        QDateTime time;
        bool acknowledged;
    };

    static QString statusText(const Message &message);

    QList<Message> m_messages;
};
