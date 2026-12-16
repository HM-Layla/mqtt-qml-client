cmake_minimum_required(VERSION 3.21)

project(MqttQmlClient
    VERSION 1.0.0
    DESCRIPTION "MQTT 3.1.1 client with a Qt Quick interface"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(MQTT_BUILD_APP "Build the Qt Quick application (needs Qt 6.5+)" ON)
option(MQTT_BUILD_TESTS "Build the unit tests (Google Test)" ON)

add_subdirectory(src/core)

if(MQTT_BUILD_APP)
    add_subdirectory(src/app)
endif()

if(MQTT_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
