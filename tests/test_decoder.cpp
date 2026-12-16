#include "mqtt/MqttPacket.h"

#include <gtest/gtest.h>

#include <variant>

using mqtt::Bytes;

TEST(StreamDecoder, WaitsForACompletePacket)
{
    mqtt::StreamDecoder decoder;
    EXPECT_FALSE(decoder.next().has_value());

    decoder.feed(Bytes{0x20});
    EXPECT_FALSE(decoder.next().has_value());
    decoder.feed(Bytes{0x02, 0x01});
    EXPECT_FALSE(decoder.next().has_value());
    decoder.feed(Bytes{0x00});

    const auto packet = decoder.next();
    ASSERT_TRUE(packet.has_value());
    const auto* ack = std::get_if<mqtt::ConnAck>(&*packet);
    ASSERT_NE(ack, nullptr);
    EXPECT_TRUE(ack->sessionPresent);
    EXPECT_EQ(ack->returnCode, 0);
    EXPECT_EQ(decoder.bufferedBytes(), 0u);
}

TEST(StreamDecoder, SplitsSeveralPacketsReadAtOnce)
{
    mqtt::StreamDecoder decoder;
    decoder.feed(Bytes{
        0xD0, 0x00,                    // PINGRESP
        0x40, 0x02, 0x00, 0x07,        // PUBACK 7
        0x90, 0x04, 0x00, 0x09, 0x01, 0x80,  // SUBACK 9: granted QoS 1, then failure
        0xB0, 0x02, 0x00, 0x0B,        // UNSUBACK 11
        0x20,                          // start of a next packet
    });

    auto packet = decoder.next();
    ASSERT_TRUE(packet && std::holds_alternative<mqtt::PingResp>(*packet));

    packet = decoder.next();
    ASSERT_TRUE(packet && std::holds_alternative<mqtt::PubAck>(*packet));
    EXPECT_EQ(std::get<mqtt::PubAck>(*packet).packetId, 7);

    packet = decoder.next();
    ASSERT_TRUE(packet && std::holds_alternative<mqtt::SubAck>(*packet));
    EXPECT_EQ(std::get<mqtt::SubAck>(*packet).packetId, 9);
    EXPECT_EQ(std::get<mqtt::SubAck>(*packet).returnCodes, (std::vector<std::uint8_t>{0x01, mqtt::kSubAckFailure}));

    packet = decoder.next();
    ASSERT_TRUE(packet && std::holds_alternative<mqtt::UnsubAck>(*packet));
    EXPECT_EQ(std::get<mqtt::UnsubAck>(*packet).packetId, 11);

    EXPECT_FALSE(decoder.next().has_value());
    EXPECT_EQ(decoder.bufferedBytes(), 1u);
}

TEST(StreamDecoder, DecodesWhatTheEncoderProduces)
{
    mqtt::Publish original;
    original.topic = "home/livingroom/lamp";
    original.payload.assign(300, 0x5A);  // needs a 2-byte remaining length
    original.qos = mqtt::QoS::AtLeastOnce;
    original.retain = true;
    original.dup = true;
    original.packetId = 4242;

    mqtt::StreamDecoder decoder;
    const Bytes encoded = mqtt::encodePublish(original);
    // Worst case for a TCP stream: the packet arrives one byte per read.
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        decoder.feed(&encoded[i], 1);
        if (i + 1 < encoded.size()) {
            ASSERT_FALSE(decoder.next().has_value()) << "packet decoded too early, at byte " << i;
        }
    }

    const auto packet = decoder.next();
    ASSERT_TRUE(packet.has_value());
    const auto& decoded = std::get<mqtt::Publish>(*packet);
    EXPECT_EQ(decoded.topic, original.topic);
    EXPECT_EQ(decoded.payload, original.payload);
    EXPECT_EQ(decoded.qos, original.qos);
    EXPECT_EQ(decoded.retain, original.retain);
    EXPECT_EQ(decoded.dup, original.dup);
    EXPECT_EQ(decoded.packetId, original.packetId);
}

TEST(StreamDecoder, AcceptsEmptyPayload)
{
    mqtt::StreamDecoder decoder;
    decoder.feed(Bytes{0x30, 0x03, 0x00, 0x01, 'x'});
    const auto packet = decoder.next();
    ASSERT_TRUE(packet.has_value());
    EXPECT_TRUE(std::get<mqtt::Publish>(*packet).payload.empty());
}

TEST(StreamDecoder, RejectsMalformedRemainingLength)
{
    mqtt::StreamDecoder decoder;
    decoder.feed(Bytes{0x30, 0xFF, 0xFF, 0xFF, 0xFF, 0x01});
    EXPECT_THROW(decoder.next(), mqtt::ProtocolError);
}

TEST(StreamDecoder, RejectsPacketsABrokerMustNotSend)
{
    mqtt::StreamDecoder decoder;
    decoder.feed(Bytes{0x10, 0x00});  // CONNECT
    EXPECT_THROW(decoder.next(), mqtt::ProtocolError);
}

TEST(StreamDecoder, RejectsInvalidPackets)
{
    const Bytes invalidPackets[] = {
        {0x36, 0x03, 0x00, 0x01, 'x'},  // PUBLISH with QoS 3
        {0x20, 0x03, 0x00, 0x00, 0x00}, // CONNACK too long
        {0x21, 0x02, 0x00, 0x00},       // CONNACK with reserved flags set
        {0x90, 0x02, 0x00, 0x01},       // SUBACK without return code
        {0x30, 0x02, 0x00, 0x05},       // topic longer than the packet
        {0x32, 0x03, 0x00, 0x01, 't'},  // QoS 1 PUBLISH without packet id
    };
    for (const Bytes& bytes : invalidPackets) {
        mqtt::StreamDecoder decoder;
        decoder.feed(bytes);
        EXPECT_THROW(decoder.next(), mqtt::ProtocolError) << "first byte " << int(bytes[0]);
    }
}

TEST(StreamDecoder, ResetDropsBufferedBytes)
{
    mqtt::StreamDecoder decoder;
    decoder.feed(Bytes{0x30, 0x10, 0x00});
    decoder.reset();
    EXPECT_EQ(decoder.bufferedBytes(), 0u);
    decoder.feed(Bytes{0xD0, 0x00});
    EXPECT_TRUE(decoder.next().has_value());
}
