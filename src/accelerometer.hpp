#pragma once
#include <string_view>

#include "klipper_client.hpp"
#include "recording.hpp"

namespace shaketune {

class AccelerometerStream {
public:
    AccelerometerStream(KlipperClient& klipper, std::string_view accelerometer);
    AccelerometerStream(const AccelerometerStream&) = delete;
    AccelerometerStream& operator=(const AccelerometerStream&) = delete;

    void wait_until_received(double print_time);
    AccelerometerRecording take_recording(double start_print_time, double end_print_time);

private:
    void store(const nlohmann::json& batch);

    KlipperClient& klipper_;
    AccelerometerRecording received_;
};

}
