#pragma once

#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

#include "MessageModel.h"
#include "mqtt/MqttPacket.h"

// MQTT 3.1.1 client over a QTcpSocket, usable from QML.
//
// Packet encoding and decoding are delegated to the Qt-free mqtt_core
// library; this class handles the connection life cycle: CONNECT/CONNACK
// handshake, keep-alive pings, QoS 1 acknowledgements and pending
// SUBSCRIBE/UNSUBSCRIBE requests.
class MqttClient : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(State state READ state NOTIFY stateChanged)
    Q_PROPERTY(QString lastError READ lastError NOTIFY lastErrorChanged)
    Q_PROPERTY(QStringList subscriptions READ subscriptions NOTIFY subscriptionsChanged)
    Q_PROPERTY(MessageModel *messages READ messages CONSTANT)

public:
    enum State { Disconnected, Connecting, Connected };
    Q_ENUM(State)

    static constexpr quint16 kKeepAliveSeconds = 30;
    static constexpr int kConnectTimeoutMs = 10'000;

    explicit MqttClient(QObject *parent = nullptr);
    ~MqttClient() override;

    State state() const { return m_state; }
    QString lastError() const { return m_lastError; }
    QStringList subscriptions() const { return m_subscriptions; }
    MessageModel *messages() { return &m_messages; }

    Q_INVOKABLE void connectToBroker(const QString &host, int port, const QString &clientId,
                                     const QString &username, const QString &password);
    Q_INVOKABLE void disconnectFromBroker();
    Q_INVOKABLE bool subscribe(const QString &topicFilter, int qos);
    Q_INVOKABLE bool unsubscribe(const QString &topicFilter);
    Q_INVOKABLE bool publish(const QString &topic, const QString &payload, int qos, bool retain);

signals:
    void stateChanged();
    void lastErrorChanged();
    void subscriptionsChanged();

private:
    void onSocketConnected();
    void onReadyRead();
    void onSocketError(QAbstractSocket::SocketError error);
    void onSocketDisconnected();
    void onKeepAliveTick();

    void handle(const mqtt::ConnAck &ack);
    void handle(const mqtt::Publish &publish);
    void handle(const mqtt::PubAck &ack);
    void handle(const mqtt::SubAck &ack);
    void handle(const mqtt::UnsubAck &ack);
    void handle(const mqtt::PingResp &response);

    bool requireConnected();
    void send(const mqtt::Bytes &bytes);
    void fail(const QString &reason);
    void resetSession();
    void setState(State state);
    void setLastError(const QString &error);
    quint16 nextPacketId();

    QTcpSocket m_socket;
    QTimer m_keepAliveTimer;
    QTimer m_connectTimeout;
    mqtt::StreamDecoder m_decoder;
    MessageModel m_messages;

    State m_state = Disconnected;
    QString m_lastError;
    QStringList m_subscriptions;
    mqtt::ConnectOptions m_options;
    bool m_pingOutstanding = false;
    quint16 m_lastPacketId = 0;
    QHash<quint16, QString> m_pendingSubscribes;
    QHash<quint16, QString> m_pendingUnsubscribes;
};
