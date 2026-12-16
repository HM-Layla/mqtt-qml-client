# MQTT QML Client

A desktop MQTT 3.1.1 client written in **modern C++17** with a **Qt 6 / QML** interface.

The MQTT protocol is implemented from scratch in a small Qt-free library (no
Qt MQTT module, no third-party MQTT library), covered by unit tests, and driven
by a `QTcpSocket`-based client exposed to QML.

![CI](https://github.com/HM-Layla/mqtt-qml-client/actions/workflows/ci.yml/badge.svg)

<!-- Add a screenshot: docs/screenshot.png -->

## Features

- Connect to any MQTT 3.1.1 broker, with optional user name and password
- Subscribe and unsubscribe with topic filters (`+` and `#` wildcards are validated)
- Publish with QoS 0 or QoS 1 and the retain flag
- QoS 1 in both directions: `PUBACK` sent for received messages, and sent
  messages tracked until the broker acknowledges them
- Keep-alive with `PINGREQ`/`PINGRESP` and detection of a silent broker
- Connection timeout and clear error messages (refused connection, refused
  subscription, protocol errors)
- Live message log (newest first, bounded to 1000 entries)

## Architecture

```
src/
├── core/                 mqtt_core: Qt-free static library
│   ├── include/mqtt/MqttPacket.h   packet types, encoders, topic validation
│   └── MqttPacket.cpp              encoding + StreamDecoder
└── app/                  Qt Quick application
    ├── MqttClient.{h,cpp}          connection state machine over QTcpSocket
    ├── MessageModel.{h,cpp}        QAbstractListModel shown by the QML ListView
    ├── Main.qml                    user interface
    └── main.cpp
tests/                    Google Test suite for mqtt_core
```

Design choices:

- **The protocol is separated from the transport.** `mqtt_core` only converts
  packets to bytes and back, so it is tested without a network or a broker,
  and could run over TLS or WebSockets without changes.
- **`StreamDecoder` handles TCP framing.** A socket read can hold half a packet
  or several packets; the decoder buffers bytes and returns complete packets,
  and rejects malformed input (invalid remaining length, reserved flags,
  truncated bodies) with a `ProtocolError`.
- **Packets are a `std::variant`.** `MqttClient` dispatches them with
  `std::visit` to one overload per packet type.
- **QML integration** uses `QML_ELEMENT`, `qt_add_qml_module`, typed
  `required property` roles in delegates, and enums exposed with `Q_ENUM`.

## Build

Requirements: CMake 3.21+, a C++17 compiler, Qt 6.5+ (Core, Network, Qml,
Quick, QuickControls2). Google Test is downloaded automatically if it is not
installed.

```bash
cmake -B build -DCMAKE_PREFIX_PATH=/path/to/Qt/6.x/<compiler>
cmake --build build
ctest --test-dir build --output-on-failure
```

Only the protocol library and its tests (no Qt needed):

```bash
cmake -B build -DMQTT_BUILD_APP=OFF
cmake --build build && ctest --test-dir build
```

## Try it

1. Run `mqtt_qml_client`. The public test broker `test.mosquitto.org:1883` is
   filled in by default.
2. Click **Connect**, subscribe to `test/#`, then publish to `test/qml-client`.
3. The message you sent and the copy delivered by the broker both appear in the
   log. With QoS 1, the sent message changes to *acknowledged by broker*.

To use a local broker instead: `docker run -p 1883:1883 eclipse-mosquitto:2 mosquitto -c /mosquitto-no-auth.conf`.

## Tests and quality

- 25+ Google Test cases cover the encoders (byte-exact against the
  specification), the remaining-length boundaries, topic validation, stream
  reassembly (byte-by-byte delivery, several packets per read) and malformed
  input.
- CI builds the library with **AddressSanitizer and UndefinedBehaviorSanitizer**
  and runs the tests, and builds the Qt application.
- The library compiles cleanly with `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`.

## Limitations

- QoS 2 is not implemented (subscriptions request QoS 1 at most).
- No TLS yet (`QSslSocket` would be the next step), no last-will message, and
  no persistent session or retransmission after a reconnect.

## License

MIT
