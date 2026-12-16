// MQTT 3.1.1 packet encoding and decoding.
//
// This library has no Qt dependency: it only turns packets into bytes and
// bytes back into packets, so it can be unit-tested in isolation and reused
// on any transport (TCP socket, TLS, WebSocket, test buffer...).
//
// Specification: https://docs.oasis-open.org/mqtt/mqtt/v3.1.1/mqtt-v3.1.1.html
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace mqtt {

using Bytes = std::vector<std::uint8_t>;

enum class PacketType : std::uint8_t {
    Connect = 1,
    ConnAck = 2,
    Publish = 3,
    PubAck = 4,
    PubRec = 5,
    PubRel = 6,
    PubComp = 7,
    Subscribe = 8,
    SubAck = 9,
    Unsubscribe = 10,
    UnsubAck = 11,
    PingReq = 12,
    PingResp = 13,
    Disconnect = 14,
};

enum class QoS : std::uint8_t {
    AtMostOnce = 0,
    AtLeastOnce = 1,
    ExactlyOnce = 2,
};

// Largest value the 4-byte "remaining length" field can hold (spec 2.2.3).
constexpr std::size_t kMaxRemainingLength = 268'435'455;

// SUBACK return code meaning the broker refused the subscription.
constexpr std::uint8_t kSubAckFailure = 0x80;

// Thrown when bytes received from the network do not form a valid packet.
class ProtocolError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct ConnectOptions {
    std::string clientId;
    std::uint16_t keepAliveSeconds = 60;
    bool cleanSession = true;
    std::optional<std::string> username;
    std::optional<std::string> password;
};

struct Subscription {
    std::string topicFilter;
    QoS maxQos = QoS::AtMostOnce;
};

// Packets a client can receive from a broker.
struct ConnAck {
    bool sessionPresent = false;
    std::uint8_t returnCode = 0;
};

struct Publish {
    std::string topic;
    Bytes payload;
    QoS qos = QoS::AtMostOnce;
    bool retain = false;
    bool dup = false;
    std::uint16_t packetId = 0;  // only meaningful when qos > 0
};

struct PubAck {
    std::uint16_t packetId = 0;
};

struct SubAck {
    std::uint16_t packetId = 0;
    std::vector<std::uint8_t> returnCodes;
};

struct UnsubAck {
    std::uint16_t packetId = 0;
};

struct PingResp {};

using Packet = std::variant<ConnAck, Publish, PubAck, SubAck, UnsubAck, PingResp>;

// Encoders. They throw std::invalid_argument for input the protocol forbids
// (wildcards in a published topic, missing packet id...) and std::length_error
// for strings or packets that are too large.
Bytes encodeConnect(const ConnectOptions& options);
Bytes encodePublish(const Publish& publish);
Bytes encodePubAck(std::uint16_t packetId);
Bytes encodeSubscribe(std::uint16_t packetId, const std::vector<Subscription>& subscriptions);
Bytes encodeUnsubscribe(std::uint16_t packetId, const std::vector<std::string>& topicFilters);
Bytes encodePingReq();
Bytes encodeDisconnect();

// Appends the variable-length "remaining length" field (spec 2.2.3).
void appendRemainingLength(Bytes& out, std::size_t length);

// A topic name, used to publish: non-empty, no wildcard (spec 4.7.1).
bool isValidTopicName(const std::string& topic);

// A topic filter, used to subscribe: '+' and '#' must fill a whole level,
// and '#' must be the last level (spec 4.7.1).
bool isValidTopicFilter(const std::string& filter);

// Human-readable meaning of a CONNACK return code (spec 3.2.2.3).
const char* connAckReturnCodeText(std::uint8_t returnCode);

// Rebuilds packets from a TCP byte stream, where a read can hold part of a
// packet or several packets at once.
//
//   decoder.feed(bytes);
//   while (auto packet = decoder.next()) { ... }
//
// next() throws ProtocolError on malformed input; the connection should then
// be closed and the decoder reset().
class StreamDecoder {
public:
    void feed(const std::uint8_t* data, std::size_t size);
    void feed(const Bytes& data) { feed(data.data(), data.size()); }

    std::optional<Packet> next();

    std::size_t bufferedBytes() const { return buffer_.size(); }
    void reset() { buffer_.clear(); }

private:
    Bytes buffer_;
};

}  // namespace mqtt
