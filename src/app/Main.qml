import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import MqttDemo

ApplicationWindow {
    id: window

    readonly property bool isConnected: client.state === MqttClient.Connected
    readonly property bool isDisconnected: client.state === MqttClient.Disconnected

    width: 1120
    height: 720
    minimumWidth: 920
    minimumHeight: 560
    visible: true
    title: qsTr("MQTT QML Client")

    MqttClient {
        id: client
    }

    header: ToolBar {
        padding: 8

        RowLayout {
            anchors.fill: parent
            spacing: 8

            TextField {
                id: hostField
                Layout.preferredWidth: 190
                text: "test.mosquitto.org"
                placeholderText: qsTr("Broker host")
                enabled: window.isDisconnected
            }
            SpinBox {
                id: portField
                from: 1
                to: 65535
                value: 1883
                editable: true
                enabled: window.isDisconnected
                // Without this, the default locale shows 1883 as "1,883".
                textFromValue: (value, locale) => value.toString()
                valueFromText: (text, locale) => parseInt(text)
            }
            TextField {
                id: clientIdField
                Layout.preferredWidth: 150
                placeholderText: qsTr("Client id (auto)")
                enabled: window.isDisconnected
            }
            TextField {
                id: userField
                Layout.preferredWidth: 110
                placeholderText: qsTr("User name")
                enabled: window.isDisconnected
            }
            TextField {
                id: passwordField
                Layout.preferredWidth: 110
                placeholderText: qsTr("Password")
                echoMode: TextInput.Password
                enabled: window.isDisconnected
            }
            Button {
                text: window.isDisconnected ? qsTr("Connect") : qsTr("Disconnect")
                highlighted: window.isDisconnected
                onClicked: {
                    if (window.isDisconnected)
                        client.connectToBroker(hostField.text, portField.value, clientIdField.text,
                                               userField.text, passwordField.text)
                    else
                        client.disconnectFromBroker()
                }
            }

            Item { Layout.fillWidth: true }

            Rectangle {
                implicitWidth: 12
                implicitHeight: 12
                radius: 6
                color: window.isConnected ? "#2e9e5b" : window.isDisconnected ? "#9a9a9a" : "#e0a100"
            }
            Label {
                text: window.isConnected ? qsTr("Connected")
                                         : window.isDisconnected ? qsTr("Disconnected") : qsTr("Connecting…")
            }
        }
    }

    RowLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 12

        ColumnLayout {
            Layout.preferredWidth: 360
            Layout.maximumWidth: 360
            Layout.fillHeight: true
            spacing: 12

            GroupBox {
                title: qsTr("Subscribe")
                Layout.fillWidth: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    RowLayout {
                        TextField {
                            id: filterField
                            Layout.fillWidth: true
                            text: "test/#"
                            placeholderText: qsTr("Topic filter, e.g. sensors/+/temp")
                            onAccepted: subscribeButton.clicked()
                        }
                        ComboBox {
                            id: subscribeQos
                            model: ["QoS 0", "QoS 1"]
                        }
                    }
                    Button {
                        id: subscribeButton
                        Layout.fillWidth: true
                        text: qsTr("Subscribe")
                        enabled: window.isConnected && filterField.text.trim().length > 0
                        onClicked: client.subscribe(filterField.text, subscribeQos.currentIndex)
                    }

                    Label {
                        text: qsTr("Active subscriptions")
                        font.bold: true
                    }
                    ListView {
                        id: subscriptionList
                        Layout.fillWidth: true
                        Layout.preferredHeight: 110
                        clip: true
                        model: client.subscriptions

                        delegate: RowLayout {
                            required property string modelData
                            width: ListView.view.width

                            Label {
                                Layout.fillWidth: true
                                text: modelData
                                elide: Text.ElideRight
                            }
                            ToolButton {
                                text: "✕"
                                onClicked: client.unsubscribe(modelData)
                                ToolTip.visible: hovered
                                ToolTip.text: qsTr("Unsubscribe")
                            }
                        }

                        Label {
                            anchors.centerIn: parent
                            visible: subscriptionList.count === 0
                            text: qsTr("No subscription yet")
                            opacity: 0.6
                        }
                    }
                }
            }

            GroupBox {
                title: qsTr("Publish")
                Layout.fillWidth: true

                ColumnLayout {
                    anchors.fill: parent
                    spacing: 8

                    TextField {
                        id: topicField
                        Layout.fillWidth: true
                        text: "test/qml-client"
                        placeholderText: qsTr("Topic")
                    }
                    ScrollView {
                        Layout.fillWidth: true
                        Layout.preferredHeight: 110

                        TextArea {
                            id: payloadField
                            text: "{\"temperature\": 21.5}"
                            placeholderText: qsTr("Payload")
                            wrapMode: TextEdit.Wrap
                            font.family: "monospace"
                        }
                    }
                    RowLayout {
                        ComboBox {
                            id: publishQos
                            model: ["QoS 0", "QoS 1"]
                        }
                        CheckBox {
                            id: retainBox
                            text: qsTr("Retain")
                        }
                        Item { Layout.fillWidth: true }
                        Button {
                            text: qsTr("Publish")
                            enabled: window.isConnected && topicField.text.trim().length > 0
                            onClicked: client.publish(topicField.text, payloadField.text,
                                                      publishQos.currentIndex, retainBox.checked)
                        }
                    }
                }
            }

            Label {
                Layout.fillWidth: true
                visible: client.lastError.length > 0
                text: client.lastError
                color: "#d1242f"
                wrapMode: Text.Wrap
            }

            Item { Layout.fillHeight: true }
        }

        GroupBox {
            title: qsTr("Messages")
            Layout.fillWidth: true
            Layout.fillHeight: true

            ColumnLayout {
                anchors.fill: parent
                spacing: 8

                RowLayout {
                    Label {
                        text: qsTr("%n message(s)", "", client.messages.count)
                        opacity: 0.7
                    }
                    Item { Layout.fillWidth: true }
                    Button {
                        text: qsTr("Clear")
                        enabled: client.messages.count > 0
                        onClicked: client.messages.clear()
                    }
                }

                ListView {
                    id: messageList
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    clip: true
                    spacing: 6
                    model: client.messages
                    ScrollBar.vertical: ScrollBar {}

                    delegate: Rectangle {
                        id: card

                        required property string topic
                        required property string payload
                        required property int qos
                        required property bool retained
                        required property bool incoming
                        required property string time
                        required property string status

                        width: ListView.view.width - 12
                        implicitHeight: content.implicitHeight + 16
                        radius: 6
                        color: window.palette.alternateBase
                        border.color: window.palette.mid

                        Rectangle {
                            width: 4
                            radius: 2
                            anchors { left: parent.left; top: parent.top; bottom: parent.bottom; margins: 4 }
                            color: card.incoming ? "#2f6feb" : "#2e9e5b"
                        }

                        ColumnLayout {
                            id: content
                            anchors { left: parent.left; right: parent.right; top: parent.top; margins: 8; leftMargin: 16 }
                            spacing: 4

                            RowLayout {
                                Label {
                                    text: card.incoming ? "⬇" : "⬆"
                                    ToolTip.visible: arrowArea.containsMouse
                                    ToolTip.text: card.incoming ? qsTr("Received") : qsTr("Sent")
                                    MouseArea {
                                        id: arrowArea
                                        anchors.fill: parent
                                        hoverEnabled: true
                                    }
                                }
                                Label {
                                    Layout.fillWidth: true
                                    text: card.topic
                                    font.bold: true
                                    elide: Text.ElideMiddle
                                }
                                Label {
                                    text: "QoS " + card.qos + (card.retained ? qsTr(" · retained") : "")
                                    opacity: 0.7
                                }
                                Label {
                                    text: card.time
                                    opacity: 0.7
                                }
                            }
                            Label {
                                Layout.fillWidth: true
                                text: card.payload.length > 0 ? card.payload : qsTr("(empty payload)")
                                font.family: "monospace"
                                wrapMode: Text.WrapAnywhere
                                maximumLineCount: 6
                                elide: Text.ElideRight
                            }
                            Label {
                                visible: card.status.length > 0
                                text: card.status
                                font.pixelSize: 11
                                opacity: 0.6
                            }
                        }
                    }

                    Label {
                        anchors.centerIn: parent
                        width: parent.width - 40
                        horizontalAlignment: Text.AlignHCenter
                        wrapMode: Text.Wrap
                        visible: messageList.count === 0
                        text: qsTr("No message yet.\nConnect, subscribe to a topic such as \"test/#\", then publish to it.")
                        opacity: 0.6
                    }
                }
            }
        }
    }
}
