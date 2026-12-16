#include "mqtt/MqttPacket.h"

#include <limits>

namespace mqtt {
namespace {

constexpr std::uint8_t kProtocolLevel = 4;  // MQTT 3.1.1

// Connect flags (spec 3.1.2.3)
constexpr std::uint8_t kFlagCleanSession = 0x02;
constexpr std::uint8_t kFlagPassword = 0x40;
constexpr std::uint8_t kFlagUsername = 0x80;

// SUBSCRIBE and UNSUBSCRIBE must set the reserved header flags to 0b0010.
constexpr std::uint8_t kRequiredFlagsSubscribe = 0x02;

void appendU16(Bytes& out, std::uint16_t value)
{
    out.push_back(static_cast<std::uint8_t>(value >> 8));
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
}

void appendString(Bytes& out, const std::string& text)
{
    if (text.size() > std::numeric_limits<std::uint16_t>::max()) {
        throw std::length_error("MQTT strings are limited to 65535 bytes");
    }
    appendU16(out, static_cast<std::uint16_t>(text.size()));
    out.insert(out.end(), text.begin(), text.end());
}

Bytes frame(PacketType type, std::uint8_t flags, const Bytes& body)
{
    Bytes out;
    out.reserve(body.size() + 5);
    out.push_back(static_cast<std::uint8_t>((static_cast<std::uint8_t>(type) << 4) | (flags & 0x0F)));
    appendRemainingLength(out, body.size());
    out.insert(out.end(), body.begin(), body.end());
    return out;
}

// Bounds-checked reader over the body of one packet.
class Reader {
public:
    Reader(const std::uint8_t* data, std::size_t size) : data_(data), size_(size) {}

    std::uint8_t u8()
    {
        require(1);
        return data_[pos_++];
    }

    std::uint16_t u16()
    {
        require(2);
        const auto value = static_cast<std::uint16_t>((data_[pos_] << 8) | data_[pos_ + 1]);
        pos_ += 2;
        return value;
    }

    std::string string()
    {
        const std::size_t length = u16();
        require(length);
        std::string text(reinterpret_cast<const char*>(data_ + pos_), length);
        pos_ += length;
        return text;
    }

    Bytes rest()
    {
        Bytes bytes(data_ + pos_, data_ + size_);
        pos_ = size_;
        return bytes;
    }

    std::size_t remaining() const { return size_ - pos_; }

private:
    void require(std::size_t count) const
    {
        if (remaining() < count) {
            throw ProtocolError("Malformed packet: body is truncated");
        }
    }

    const std::uint8_t* data_;
    std::size_t size_;
    std::size_t pos_ = 0;
};

void expectNoFlags(std::uint8_t flags, const char* packetName)
{
    if (flags != 0) {
        throw ProtocolError(std::string("Malformed ") + packetName + ": reserved header flags are set");
    }
}

void expectLength(std::size_t actual, std::size_t expected, const char* packetName)
{
    if (actual != expected) {
        throw ProtocolError(std::string("Malformed ") + packetName + ": unexpected remaining length");
    }
}

Packet decodeBody(std::uint8_t header, const std::uint8_t* body, std::size_t size)
{
    const auto typeValue = static_cast<std::uint8_t>(header >> 4);
    const auto flags = static_cast<std::uint8_t>(header & 0x0F);
    Reader reader(body, size);

    switch (static_cast<PacketType>(typeValue)) {
    case PacketType::ConnAck: {
        expectNoFlags(flags, "CONNACK");
        expectLength(size, 2, "CONNACK");
        ConnAck ack;
        ack.sessionPresent = (reader.u8() & 0x01) != 0;
        ack.returnCode = reader.u8();
        return ack;
    }
    case PacketType::Publish: {
        const auto qos = static_cast<std::uint8_t>((flags >> 1) & 0x03);
        if (qos == 3) {
            throw ProtocolError("Malformed PUBLISH: QoS 3 does not exist");
        }
        Publish publish;
        publish.dup = (flags & 0x08) != 0;
        publish.retain = (flags & 0x01) != 0;
        publish.qos = static_cast<QoS>(qos);
        publish.topic = reader.string();
        if (publish.qos != QoS::AtMostOnce) {
            publish.packetId = reader.u16();
        }
        publish.payload = reader.rest();
        return publish;
    }
    case PacketType::PubAck: {
        expectNoFlags(flags, "PUBACK");
        expectLength(size, 2, "PUBACK");
        return PubAck{reader.u16()};
    }
    case PacketType::SubAck: {
        expectNoFlags(flags, "SUBACK");
        SubAck ack;
        ack.packetId = reader.u16();
        if (reader.remaining() == 0) {
            throw ProtocolError("Malformed SUBACK: no return code");
        }
        while (reader.remaining() > 0) {
            ack.returnCodes.push_back(reader.u8());
        }
        return ack;
    }
    case PacketType::UnsubAck: {
        expectNoFlags(flags, "UNSUBACK");
        expectLength(size, 2, "UNSUBACK");
        return UnsubAck{reader.u16()};
    }
    case PacketType::PingResp: {
        expectNoFlags(flags, "PINGRESP");
        expectLength(size, 0, "PINGRESP");
        return PingResp{};
    }
    default:
        throw ProtocolError("Unexpected packet type from broker: " + std::to_string(typeValue));
    }
}

void checkPacketId(std::uint16_t packetId)
{
    if (packetId == 0) {
        throw std::invalid_argument("Packet identifiers must be non-zero");
    }
}

}  // namespace

void appendRemainingLength(Bytes& out, std::size_t length)
{
    if (length > kMaxRemainingLength) {
        throw std::length_error("Packet is larger than MQTT allows (256 MB)");
    }
    do {
        auto encoded = static_cast<std::uint8_t>(length % 128);
        length /= 128;
        if (length > 0) {
            encoded |= 0x80;
        }
        out.push_back(encoded);
    } while (length > 0);
}

bool isValidTopicName(const std::string& topic)
{
    return !topic.empty() && topic.size() <= std::numeric_limits<std::uint16_t>::max()
        && topic.find_first_of(std::string("+#\0", 3)) == std::string::npos;
}

bool isValidTopicFilter(const std::string& filter)
{
    if (filter.empty() || filter.size() > std::numeric_limits<std::uint16_t>::max()
        || filter.find('\0') != std::string::npos) {
        return false;
    }

    std::size_t levelStart = 0;
    while (true) {
        const std::size_t levelEnd = filter.find('/', levelStart);
        const bool lastLevel = levelEnd == std::string::npos;
        const std::string level = filter.substr(levelStart, lastLevel ? std::string::npos : levelEnd - levelStart);

        if (level.find('+') != std::string::npos && level != "+") {
            return false;
        }
        if (level.find('#') != std::string::npos && (level != "#" || !lastLevel)) {
            return false;
        }
        if (lastLevel) {
            return true;
        }
        levelStart = levelEnd + 1;
    }
}

const char* connAckReturnCodeText(std::uint8_t returnCode)
{
    switch (returnCode) {
    case 0: return "Connection accepted";
    case 1: return "Unacceptable protocol version";
    case 2: return "Client identifier rejected";
    case 3: return "Server unavailable";
    case 4: return "Bad user name or password";
    case 5: return "Not authorized";
    default: return "Unknown return code";
    }
}

Bytes encodeConnect(const ConnectOptions& options)
{
    if (options.password && !options.username) {
        throw std::invalid_argument("MQTT 3.1.1 needs a user name when a password is set");
    }
    if (options.clientId.empty() && !options.cleanSession) {
        throw std::invalid_argument("An empty client id is only allowed with a clean session");
    }

    std::uint8_t flags = 0;
    if (options.cleanSession) flags |= kFlagCleanSession;
    if (options.username) flags |= kFlagUsername;
    if (options.password) flags |= kFlagPassword;

    Bytes body;
    appendString(body, "MQTT");
    body.push_back(kProtocolLevel);
    body.push_back(flags);
    appendU16(body, options.keepAliveSeconds);
    appendString(body, options.clientId);
    if (options.username) appendString(body, *options.username);
    if (options.password) appendString(body, *options.password);
    return frame(PacketType::Connect, 0, body);
}

Bytes encodePublish(const Publish& publish)
{
    if (!isValidTopicName(publish.topic)) {
        throw std::invalid_argument("Invalid topic name: '" + publish.topic + "'");
    }
    if (publish.qos != QoS::AtMostOnce) {
        checkPacketId(publish.packetId);
    }

    Bytes body;
    appendString(body, publish.topic);
    if (publish.qos != QoS::AtMostOnce) {
        appendU16(body, publish.packetId);
    }
    body.insert(body.end(), publish.payload.begin(), publish.payload.end());

    std::uint8_t flags = static_cast<std::uint8_t>(static_cast<std::uint8_t>(publish.qos) << 1);
    if (publish.dup) flags |= 0x08;
    if (publish.retain) flags |= 0x01;
    return frame(PacketType::Publish, flags, body);
}

Bytes encodePubAck(std::uint16_t packetId)
{
    checkPacketId(packetId);
    Bytes body;
    appendU16(body, packetId);
    return frame(PacketType::PubAck, 0, body);
}

Bytes encodeSubscribe(std::uint16_t packetId, const std::vector<Subscription>& subscriptions)
{
    checkPacketId(packetId);
    if (subscriptions.empty()) {
        throw std::invalid_argument("SUBSCRIBE needs at least one topic filter");
    }

    Bytes body;
    appendU16(body, packetId);
    for (const Subscription& subscription : subscriptions) {
        if (!isValidTopicFilter(subscription.topicFilter)) {
            throw std::invalid_argument("Invalid topic filter: '" + subscription.topicFilter + "'");
        }
        appendString(body, subscription.topicFilter);
        body.push_back(static_cast<std::uint8_t>(subscription.maxQos));
    }
    return frame(PacketType::Subscribe, kRequiredFlagsSubscribe, body);
}

Bytes encodeUnsubscribe(std::uint16_t packetId, const std::vector<std::string>& topicFilters)
{
    checkPacketId(packetId);
    if (topicFilters.empty()) {
        throw std::invalid_argument("UNSUBSCRIBE needs at least one topic filter");
    }

    Bytes body;
    appendU16(body, packetId);
    for (const std::string& filter : topicFilters) {
        if (!isValidTopicFilter(filter)) {
            throw std::invalid_argument("Invalid topic filter: '" + filter + "'");
        }
        appendString(body, filter);
    }
    return frame(PacketType::Unsubscribe, kRequiredFlagsSubscribe, body);
}

Bytes encodePingReq()
{
    return frame(PacketType::PingReq, 0, {});
}

Bytes encodeDisconnect()
{
    return frame(PacketType::Disconnect, 0, {});
}

void StreamDecoder::feed(const std::uint8_t* data, std::size_t size)
{
    buffer_.insert(buffer_.end(), data, data + size);
}

std::optional<Packet> StreamDecoder::next()
{
    // Fixed header: 1 byte of type and flags, then 1 to 4 bytes of remaining length.
    std::size_t remainingLength = 0;
    std::size_t multiplier = 1;
    std::size_t pos = 1;
    while (true) {
        if (pos >= buffer_.size()) {
            return std::nullopt;  // header not complete yet
        }
        if (pos > 4) {
            throw ProtocolError("Malformed remaining length: more than 4 bytes");
        }
        const std::uint8_t encoded = buffer_[pos++];
        remainingLength += static_cast<std::size_t>(encoded & 0x7F) * multiplier;
        if ((encoded & 0x80) == 0) {
            break;
        }
        multiplier *= 128;
    }

    if (buffer_.size() - pos < remainingLength) {
        return std::nullopt;  // body not complete yet
    }

    Packet packet = decodeBody(buffer_[0], buffer_.data() + pos, remainingLength);
    buffer_.erase(buffer_.begin(), buffer_.begin() + static_cast<std::ptrdiff_t>(pos + remainingLength));
    return packet;
}

}  // namespace mqtt
