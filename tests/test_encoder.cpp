#include "mqtt/MqttPacket.h"

#include <gtest/gtest.h>

#include <string>

using mqtt::Bytes;

namespace {

Bytes remainingLength(std::size_t length)
{
    Bytes out;
    mqtt::appendRemainingLength(out, length);
    return out;
}

Bytes bytesOf(const std::string& text)
{
    return Bytes(text.begin(), text.end());
}

}  // namespace

// Boundary values from the MQTT 3.1.1 specification, table 2.4.
TEST(RemainingLength, EncodesSpecificationBoundaries)
{
    EXPECT_EQ(remainingLength(0), (Bytes{0x00}));
    EXPECT_EQ(remainingLength(127), (Bytes{0x7F}));
    EXPECT_EQ(remainingLength(128), (Bytes{0x80, 0x01}));
    EXPECT_EQ(remainingLength(16'383), (Bytes{0xFF, 0x7F}));
    EXPECT_EQ(remainingLength(16'384), (Bytes{0x80, 0x80, 0x01}));
    EXPECT_EQ(remainingLength(2'097'151), (Bytes{0xFF, 0xFF, 0x7F}));
    EXPECT_EQ(remainingLength(2'097'152), (Bytes{0x80, 0x80, 0x80, 0x01}));
    EXPECT_EQ(remainingLength(268'435'455), (Bytes{0xFF, 0xFF, 0xFF, 0x7F}));
}

TEST(RemainingLength, RejectsTooLargePackets)
{
    EXPECT_THROW(remainingLength(mqtt::kMaxRemainingLength + 1), std::length_error);
}

TEST(Connect, EncodesMinimalPacket)
{
    mqtt::ConnectOptions options;
    options.clientId = "abc";
    options.keepAliveSeconds = 60;

    const Bytes expected{
        0x10, 15,                          // CONNECT, remaining length
        0x00, 0x04, 'M', 'Q', 'T', 'T',    // protocol name
        0x04,                              // protocol level 4 = 3.1.1
        0x02,                              // clean session
        0x00, 0x3C,                        // keep alive 60 s
        0x00, 0x03, 'a', 'b', 'c',         // client id
    };
    EXPECT_EQ(mqtt::encodeConnect(options), expected);
}

TEST(Connect, EncodesCredentials)
{
    mqtt::ConnectOptions options;
    options.clientId = "c";
    options.username = "u";
    options.password = "pw";

    const Bytes packet = mqtt::encodeConnect(options);
    EXPECT_EQ(packet[9], 0xC2);  // user name + password + clean session
    const Bytes tail(packet.end() - 7, packet.end());
    EXPECT_EQ(tail, (Bytes{0x00, 0x01, 'u', 0x00, 0x02, 'p', 'w'}));
}

TEST(Connect, RejectsPasswordWithoutUserName)
{
    mqtt::ConnectOptions options;
    options.clientId = "c";
    options.password = "pw";
    EXPECT_THROW(mqtt::encodeConnect(options), std::invalid_argument);
}

TEST(Connect, RejectsEmptyClientIdWithPersistentSession)
{
    mqtt::ConnectOptions options;
    options.cleanSession = false;
    EXPECT_THROW(mqtt::encodeConnect(options), std::invalid_argument);
}

TEST(Publish, EncodesQos0)
{
    mqtt::Publish publish;
    publish.topic = "a/b";
    publish.payload = bytesOf("hi");

    EXPECT_EQ(mqtt::encodePublish(publish), (Bytes{0x30, 7, 0x00, 0x03, 'a', '/', 'b', 'h', 'i'}));
}

TEST(Publish, EncodesQos1RetainedWithPacketId)
{
    mqtt::Publish publish;
    publish.topic = "t";
    publish.qos = mqtt::QoS::AtLeastOnce;
    publish.retain = true;
    publish.packetId = 0x1234;

    EXPECT_EQ(mqtt::encodePublish(publish), (Bytes{0x33, 5, 0x00, 0x01, 't', 0x12, 0x34}));
}

TEST(Publish, RejectsInvalidInput)
{
    mqtt::Publish publish;
    publish.topic = "sensors/+";
    EXPECT_THROW(mqtt::encodePublish(publish), std::invalid_argument);

    publish.topic = "sensors/1";
    publish.qos = mqtt::QoS::AtLeastOnce;
    publish.packetId = 0;
    EXPECT_THROW(mqtt::encodePublish(publish), std::invalid_argument);
}

TEST(Publish, UsesMultiByteRemainingLengthForLargePayloads)
{
    mqtt::Publish publish;
    publish.topic = "t";
    publish.payload.assign(200, 0xAB);

    const Bytes packet = mqtt::encodePublish(publish);
    ASSERT_EQ(packet.size(), 1u + 2u + 3u + 200u);
    EXPECT_EQ(packet[1], 0xCB);  // 203 = 0x4B + 1 * 128
    EXPECT_EQ(packet[2], 0x01);
}

TEST(Subscribe, EncodesOneFilter)
{
    const Bytes expected{
        0x82, 8,                      // SUBSCRIBE with reserved flags 0b0010
        0x00, 0x0A,                   // packet id 10
        0x00, 0x03, 'a', '/', '+',    // topic filter
        0x01,                         // requested QoS 1
    };
    EXPECT_EQ(mqtt::encodeSubscribe(10, {{"a/+", mqtt::QoS::AtLeastOnce}}), expected);
}

TEST(Subscribe, RejectsInvalidRequests)
{
    EXPECT_THROW(mqtt::encodeSubscribe(0, {{"a", mqtt::QoS::AtMostOnce}}), std::invalid_argument);
    EXPECT_THROW(mqtt::encodeSubscribe(1, {}), std::invalid_argument);
    EXPECT_THROW(mqtt::encodeSubscribe(1, {{"a/#/b", mqtt::QoS::AtMostOnce}}), std::invalid_argument);
}

TEST(Unsubscribe, EncodesOneFilter)
{
    EXPECT_EQ(mqtt::encodeUnsubscribe(1, {"x"}), (Bytes{0xA2, 5, 0x00, 0x01, 0x00, 0x01, 'x'}));
}

TEST(ControlPackets, EncodeFixedBytes)
{
    EXPECT_EQ(mqtt::encodePingReq(), (Bytes{0xC0, 0x00}));
    EXPECT_EQ(mqtt::encodeDisconnect(), (Bytes{0xE0, 0x00}));
    EXPECT_EQ(mqtt::encodePubAck(0x0102), (Bytes{0x40, 0x02, 0x01, 0x02}));
    EXPECT_THROW(mqtt::encodePubAck(0), std::invalid_argument);
}

TEST(Topics, ValidatesTopicNames)
{
    EXPECT_TRUE(mqtt::isValidTopicName("sensors/kitchen/temperature"));
    EXPECT_TRUE(mqtt::isValidTopicName("/leading/slash"));
    EXPECT_FALSE(mqtt::isValidTopicName(""));
    EXPECT_FALSE(mqtt::isValidTopicName("sensors/#"));
    EXPECT_FALSE(mqtt::isValidTopicName("sensors/+/temperature"));
    EXPECT_FALSE(mqtt::isValidTopicName(std::string("a\0b", 3)));
}

TEST(Topics, ValidatesTopicFilters)
{
    EXPECT_TRUE(mqtt::isValidTopicFilter("#"));
    EXPECT_TRUE(mqtt::isValidTopicFilter("+"));
    EXPECT_TRUE(mqtt::isValidTopicFilter("sensors/#"));
    EXPECT_TRUE(mqtt::isValidTopicFilter("+/temperature"));
    EXPECT_TRUE(mqtt::isValidTopicFilter("sensors/+/temperature"));
    EXPECT_TRUE(mqtt::isValidTopicFilter("a//b"));

    EXPECT_FALSE(mqtt::isValidTopicFilter(""));
    EXPECT_FALSE(mqtt::isValidTopicFilter("sensors#"));
    EXPECT_FALSE(mqtt::isValidTopicFilter("sensors/#/x"));
    EXPECT_FALSE(mqtt::isValidTopicFilter("sens+ors"));
    EXPECT_FALSE(mqtt::isValidTopicFilter("a/b+"));
}

TEST(ConnAck, DescribesReturnCodes)
{
    EXPECT_STREQ(mqtt::connAckReturnCodeText(0), "Connection accepted");
    EXPECT_STREQ(mqtt::connAckReturnCodeText(5), "Not authorized");
    EXPECT_STREQ(mqtt::connAckReturnCodeText(42), "Unknown return code");
}
