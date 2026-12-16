find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui Network Qml Quick QuickControls2)

qt_standard_project_setup(REQUIRES 6.5)

qt_add_executable(mqtt_qml_client
    main.cpp
    MqttClient.cpp
    MqttClient.h
    MessageModel.cpp
    MessageModel.h
)

qt_add_qml_module(mqtt_qml_client
    URI MqttDemo
    VERSION 1.0
    QML_FILES Main.qml
)

target_link_libraries(mqtt_qml_client PRIVATE
    mqtt_core
    Qt6::Core
    Qt6::Gui
    Qt6::Network
    Qt6::Qml
    Qt6::Quick
    Qt6::QuickControls2
)

if(MSVC)
    target_compile_options(mqtt_qml_client PRIVATE /W4)
else()
    target_compile_options(mqtt_qml_client PRIVATE -Wall -Wextra -Wpedantic)
endif()

set_target_properties(mqtt_qml_client PROPERTIES
    WIN32_EXECUTABLE ON
    MACOSX_BUNDLE ON
)
