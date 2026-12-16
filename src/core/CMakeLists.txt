add_library(mqtt_core STATIC
    MqttPacket.cpp
    include/mqtt/MqttPacket.h
)

target_include_directories(mqtt_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(mqtt_core PUBLIC cxx_std_17)

if(MSVC)
    target_compile_options(mqtt_core PRIVATE /W4 /permissive-)
else()
    target_compile_options(mqtt_core PRIVATE -Wall -Wextra -Wpedantic -Wshadow -Wconversion)
endif()
