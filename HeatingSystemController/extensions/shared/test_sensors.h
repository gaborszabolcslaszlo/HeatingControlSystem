#pragma once
#include <ArduinoJson.h>
#include <cmath>
#include <string>

// A request replaces the complete simulated sensor snapshot. Null means missing.
inline bool validateTestSensors(JsonVariantConst values, std::string &error)
{
    if (!values.is<JsonObjectConst>() || values.size() > 32) {
        error = "sensors must be an object with at most 32 entries"; return false;
    }
    for (JsonPairConst pair : values.as<JsonObjectConst>()) {
        const std::string id = pair.key().c_str();
        if (id.size() != 16) { error = "Sensor IDs must contain 16 uppercase hex digits"; return false; }
        for (char c : id)
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) {
                error = "Sensor IDs must contain 16 uppercase hex digits"; return false;
            }
        if (pair.value().isNull()) continue;
        if (!pair.value().is<float>() || !std::isfinite(pair.value().as<float>()) ||
            pair.value().as<float>() < -55 || pair.value().as<float>() > 125) {
            error = "Temperature must be a finite number in -55..125 C, or null"; return false;
        }
    }
    return true;
}
