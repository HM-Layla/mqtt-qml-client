#include "MqttClient.h"

#include <QRandomGenerator>

#include <exception>
#include <variant>

namespace {

mqtt::QoS toQoS(int qos)
{
    // QoS 2 needs the PUBREC/PUBREL/PUBCOMP exchange, which this client does
    // not implement, so requests are capped at QoS 1.
    return qos >= 1 ? mqtt::QoS::AtLeastOnce : mqtt::QoS::AtMostOnce;
}

QString generatedClientId()
{
    return QStringLiteral("qml-client-%1")
        .arg(QRandomGenerator::global()->generate(), 8, 16, QLatin1Char('0'));
}

} // namespace

MqttClient::MqttClient(QObject *parent)
    : QObject(parent)
{
    connect(&m_socket, &QTcpSocket::connected, this, &MqttClient::onSocketConnected);
    connect(&m_socket, &QTcpSocket::readyRead, this, &MqttClient::onReadyRead);
    connect(&m_socket, &QTcpSocket::errorOccurred, this, &MqttClient::onSocketError);
    connect(&m_socket, &QTcpSocket::disconnected, this, &MqttClient::onSocketDisconnected);

    // Ping a bit before the keep-alive period ends; if the previous ping is
    // still unanswered at the next tick, the broker is considered gone.
    m_keepAliveTimer.setInterval(kKeepAliveSeconds * 1000 * 3 / 4);
    connect(&m_keepAliveTimer, &QTimer::timeout, this, &MqttClient::onKeepAliveTick);

    m_connectTimeout.setSingleShot(true);
    m_connectTimeout.setInterval(kConnectTimeoutMs);
    connect(&m_connectTimeout, &QTimer::timeout, this,
            [this] { fail(tr("Timed out while connecting to the broker")); });
}

MqttClient::~MqttClient()
{
    // Members are destroyed before m_socket; make sure the socket cannot call
    // back into this half-destroyed object while it closes.
    m_socket.disconnect(this);
    m_socket.abort();
}

void MqttClient::connectToBroker(const QString &host, int port, const QString &clientId,
                                 const QString &username, const QString &password)
{
    if (m_state != Disconnected) {
        return;
    }
    if (host.trimmed().isEmpty()) {
        setLastError(tr("Enter the broker host name"));
        return;
    }
    if (port < 1 || port > 65535) {
        setLastError(tr("The port must be between 1 and 65535"));
        return;
    }
    if (username.isEmpty() && !password.isEmpty()) {
        setLastError(tr("MQTT 3.1.1 needs a user name when a password is set"));
        return;
    }

    m_options = {};
    m_options.clientId = (clientId.trimmed().isEmpty() ? generatedClientId() : clientId.trimmed()).toStdString();
    m_options.keepAliveSeconds = kKeepAliveSeconds;
    m_options.cleanSession = true;
    if (!username.isEmpty()) {
        m_options.username = username.toStdString();
    }
    if (!password.isEmpty()) {
        m_options.password = password.toStdString();
    }

    setLastError({});
    m_decoder.reset();
    m_socket.abort();
    setState(Connecting);
    m_connectTimeout.start();
    m_socket.connectToHost(host.trimmed(), static_cast<quint16>(port));
}

void MqttClient::disconnectFromBroker()
{
    if (m_state == Disconnected) {
        return;
    }
    if (m_state == Connected) {
        send(mqtt::encodeDisconnect());
        m_socket.disconnectFromHost();
    } else {
        m_socket.abort();
    }
    resetSession();
}

bool MqttClient::subscribe(const QString &topicFilter, int qos)
{
    if (!requireConnected()) {
        return false;
    }
    const QString filter = topicFilter.trimmed();
    if (!mqtt::isValidTopicFilter(filter.toStdString())) {
        setLastError(tr("Invalid topic filter: \"%1\"").arg(filter));
        return false;
    }
    if (m_subscriptions.contains(filter)) {
        return true;
    }

    const quint16 packetId = nextPacketId();
    send(mqtt::encodeSubscribe(packetId, {mqtt::Subscription{filter.toStdString(), toQoS(qos)}}));
    m_pendingSubscribes.insert(packetId, filter);
    setLastError({});
    return true;
}

bool MqttClient::unsubscribe(const QString &topicFilter)
{
    if (!requireConnected() || !m_subscriptions.contains(topicFilter)) {
        return false;
    }
    const quint16 packetId = nextPacketId();
    send(mqtt::encodeUnsubscribe(packetId, {topicFilter.toStdString()}));
    m_pendingUnsubscribes.insert(packetId, topicFilter);
    return true;
}

bool MqttClient::publish(const QString &topic, const QString &payload, int qos, bool retain)
{
    if (!requireConnected()) {
        return false;
    }

    mqtt::Publish message;
    message.topic = topic.trimmed().toStdString();
    if (!mqtt::isValidTopicName(message.topic)) {
        setLastError(tr("Invalid topic: \"%1\" (wildcards are not allowed when publishing)").arg(topic.trimmed()));
        return false;
    }
    const QByteArray utf8 = payload.toUtf8();
    message.payload.assign(utf8.cbegin(), utf8.cend());
    message.qos = toQoS(qos);
    message.retain = retain;
    if (message.qos != mqtt::QoS::AtMostOnce) {
        message.packetId = nextPacketId();
    }

    try {
        send(mqtt::encodePublish(message));
    } catch (const std::exception &error) {
        setLastError(QString::fromUtf8(error.what()));
        return false;
    }

    m_messages.addMessage(MessageModel::Outgoing, topic.trimmed(), payload,
                          static_cast<int>(message.qos), retain, message.packetId);
    setLastError({});
    return true;
}

void MqttClient::onSocketConnected()
{
    send(mqtt::encodeConnect(m_options));
}

void MqttClient::onReadyRead()
{
    const QByteArray data = m_socket.readAll();
    m_decoder.feed(reinterpret_cast<const std::uint8_t *>(data.constData()),
                   static_cast<std::size_t>(data.size()));
    try {
        // A packet handler may close the connection, which resets the
        // decoder and ends this loop.
        while (auto packet = m_decoder.next()) {
            std::visit([this](const auto &p) { handle(p); }, *packet);
        }
    } catch (const mqtt::ProtocolError &error) {
        fail(tr("Protocol error: %1").arg(QString::fromUtf8(error.what())));
    }
}

void MqttClient::onSocketError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error)
    if (m_state != Disconnected) {
        fail(m_socket.errorString());
    }
}

void MqttClient::onSocketDisconnected()
{
    if (m_state != Disconnected) {
        if (m_lastError.isEmpty()) {
            setLastError(tr("The broker closed the connection"));
        }
        resetSession();
    }
}

void MqttClient::onKeepAliveTick()
{
    if (m_pingOutstanding) {
        fail(tr("The broker stopped answering (keep-alive timeout)"));
        return;
    }
    m_pingOutstanding = true;
    send(mqtt::encodePingReq());
}

void MqttClient::handle(const mqtt::ConnAck &ack)
{
    if (m_state != Connecting) {
        fail(tr("Protocol error: unexpected CONNACK"));
        return;
    }
    m_connectTimeout.stop();
    if (ack.returnCode != 0) {
        fail(tr("The broker refused the connection: %1")
                 .arg(QString::fromLatin1(mqtt::connAckReturnCodeText(ack.returnCode))));
        return;
    }
    m_pingOutstanding = false;
    m_keepAliveTimer.start();
    setState(Connected);
}

void MqttClient::handle(const mqtt::Publish &publish)
{
    if (m_state != Connected) {
        fail(tr("Protocol error: PUBLISH received before CONNACK"));
        return;
    }
    if (publish.qos == mqtt::QoS::ExactlyOnce) {
        // Cannot happen with a compliant broker: subscriptions ask for QoS 1 at most.
        fail(tr("Protocol error: QoS 2 message received"));
        return;
    }

    const QString payload = QString::fromUtf8(reinterpret_cast<const char *>(publish.payload.data()),
                                              static_cast<qsizetype>(publish.payload.size()));
    m_messages.addMessage(MessageModel::Incoming, QString::fromStdString(publish.topic), payload,
                          static_cast<int>(publish.qos), publish.retain, publish.packetId);

    if (publish.qos == mqtt::QoS::AtLeastOnce) {
        send(mqtt::encodePubAck(publish.packetId));
    }
}

void MqttClient::handle(const mqtt::PubAck &ack)
{
    m_messages.markAcknowledged(ack.packetId);
}

void MqttClient::handle(const mqtt::SubAck &ack)
{
    if (!m_pendingSubscribes.contains(ack.packetId)) {
        return;
    }
    const QString filter = m_pendingSubscribes.take(ack.packetId);
    if (ack.returnCodes.front() == mqtt::kSubAckFailure) {
        setLastError(tr("The broker refused the subscription to \"%1\"").arg(filter));
        return;
    }
    if (!m_subscriptions.contains(filter)) {
        m_subscriptions.append(filter);
        emit subscriptionsChanged();
    }
}

void MqttClient::handle(const mqtt::UnsubAck &ack)
{
    if (!m_pendingUnsubscribes.contains(ack.packetId)) {
        return;
    }
    if (m_subscriptions.removeAll(m_pendingUnsubscribes.take(ack.packetId)) > 0) {
        emit subscriptionsChanged();
    }
}

void MqttClient::handle(const mqtt::PingResp &)
{
    m_pingOutstanding = false;
}

bool MqttClient::requireConnected()
{
    if (m_state != Connected) {
        setLastError(tr("Connect to a broker first"));
        return false;
    }
    return true;
}

void MqttClient::send(const mqtt::Bytes &bytes)
{
    if (m_socket.state() == QAbstractSocket::ConnectedState) {
        m_socket.write(reinterpret_cast<const char *>(bytes.data()), static_cast<qint64>(bytes.size()));
    }
}

void MqttClient::fail(const QString &reason)
{
    setLastError(reason);
    m_socket.abort();
    resetSession();
}

void MqttClient::resetSession()
{
    m_connectTimeout.stop();
    m_keepAliveTimer.stop();
    m_pingOutstanding = false;
    m_decoder.reset();
    m_pendingSubscribes.clear();
    m_pendingUnsubscribes.clear();
    if (!m_subscriptions.isEmpty()) {
        m_subscriptions.clear();
        emit subscriptionsChanged();
    }
    setState(Disconnected);
}

void MqttClient::setState(State state)
{
    if (m_state != state) {
        m_state = state;
        emit stateChanged();
    }
}

void MqttClient::setLastError(const QString &error)
{
    if (m_lastError != error) {
        m_lastError = error;
        emit lastErrorChanged();
    }
}

quint16 MqttClient::nextPacketId()
{
    // Packet identifiers are 1..65535; 0 is reserved.
    if (++m_lastPacketId == 0) {
        m_lastPacketId = 1;
    }
    return m_lastPacketId;
}
