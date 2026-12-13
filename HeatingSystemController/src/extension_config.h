#pragma once
#include <ArduinoJson.h>
#include <map>
#include <set>
#include <string>
#include "Controllers/pid_error_config.h"

// Validate first, then normalize a private copy for the existing controller.
// The persisted configuration may use physical or explicit global IO addresses.
inline bool normalizeExtensions(JsonDocument &doc, std::string &error)
{
    const auto fail = [&](const char *why) { error = why; return false; };
    std::map<std::string, int> offsets;
    std::set<std::string> devices;
    std::set<int> ranges;
    std::map<std::string, std::set<int>> channels;
    std::set<std::string> sensorIds;
    if (!doc["Extensions"].isNull() && !doc["Extensions"].is<JsonArray>())
        return fail("Extensions must be an array");
    if (doc["Extensions"].size() > 8) return fail("At most 8 extensions are supported");
    for (JsonObject ext : doc["Extensions"].as<JsonArray>())
    {
        std::string name = ext["name"] | "";
        std::string device = ext["deviceId"] | "";
        std::string token = ext["token"] | "";
        if (name.empty() || name.size() > 48 || name.find('/') != std::string::npos || device.empty() || device.size() > 48 || token.size() < 16 || token.size() > 128 ||
            !ext["ioOffset"].is<int>()) return fail("Invalid extension name, deviceId, token or ioOffset");
        int offset = ext["ioOffset"];
        if (offset < 16 || offset > 65520 || offsets.count(name) || !devices.insert(device).second)
            return fail("Duplicate extension or invalid offset");
        for (int i = offset; i < offset + 16; ++i)
            if (!ranges.insert(i).second) return fail("Overlapping extension IO ranges");
        offsets[name] = offset;
        int poll = ext["pollIntervalMs"] | 1000;
        int timeout = ext["timeoutMs"] | 5000;
        if (poll < 250 || poll > 10000 || timeout < poll * 3 || timeout > 60000)
            return fail("Invalid extension timing");
        if (!ext["outputs"].is<JsonArray>() || ext["outputs"].size() > 16)
            return fail("Extension outputs must be an array of at most 16 channels");
        for (JsonObject output : ext["outputs"].as<JsonArray>())
        {
            if (!output["channel"].is<int>()) return fail("Missing physical channel");
            int ch = output["channel"];
            std::string mode = output["mode"] | "";
            if (ch < 0 || ch > 15 || !channels[name].insert(ch).second ||
                (mode != "PWM" && mode != "ON/OFF")) return fail("Invalid or duplicate extension channel");
            for (const char *key : {"startupValue", "failsafeValue"})
                if (!output[key].is<int>() || output[key].as<int>() < 0 || output[key].as<int>() > 100)
                    return fail("Invalid extension startup/failsafe value");
        }
    }
    const auto source = [&](JsonObject obj, int &offset) {
        std::string ext = obj["extension"] | "";
        offset = 0;
        if (ext.empty()) return true;
        auto it = offsets.find(ext);
        if (it == offsets.end()) return false;
        offset = it->second;
        return true;
    };
    for (JsonPair group : doc["HeatingSystem"].as<JsonObject>())
        for (JsonObject element : group.value().as<JsonArray>())
        {
            for (JsonObject sensor : element["sensors"].as<JsonArray>())
            {
                const std::string position = sensor["position"] | "";
                if ((position == "bojler_in" || position == "bojler_out") &&
                    std::string(group.key().c_str()) != "BOJLER")
                    return fail("bojler_in and bojler_out are only valid on BOJLER");
                int offset;
                if (!source(sensor, offset)) return fail("Unknown sensor extension");
                if (offset) {
                    std::string ext = sensor["extension"];
                    std::string id = sensor["id"] | "";
                    sensor["id"] = ext + "/" + id;
                }
                sensorIds.insert(sensor["id"] | "");
            }
            for (JsonObject pump : element["pumps"].as<JsonArray>())
            {
                int offset;
                if (!source(pump, offset)) return fail("Unknown pump extension");
                int ch = pump["IOnumber"] | -1;
                // Accept an explicit global address as well as legacy physical channels.
                if (offset && ch >= offset && ch < offset + 16) ch -= offset;
                if (ch < 0 || ch > 15) return fail("Physical pump channel must be 0..15");
                if (offset) {
                    std::string ext = pump["extension"];
                    if (!channels[ext].count(ch)) return fail("Pump channel missing in extension outputs");
                    for (JsonObject module : doc["Extensions"].as<JsonArray>())
                        if (module["name"].as<std::string>() == ext)
                            for (JsonObject output : module["outputs"].as<JsonArray>())
                                if (output["channel"].as<int>() == ch &&
                                    !pump["workingMode"].isNull() &&
                                    output["mode"].as<std::string>() != pump["workingMode"].as<std::string>())
                                    return fail("Pump workingMode differs from extension channel mode");
                    pump["IOnumber"] = offset + ch;
                    if (!pump["SaftyIOnumberForAnalog"].isNull()) {
                        int relay = pump["SaftyIOnumberForAnalog"];
                        if (relay >= offset && relay < offset + 16) relay -= offset;
                        if (!channels[ext].count(relay)) return fail("Unknown extension safety relay");
                        pump["SaftyIOnumberForAnalog"] = offset + relay;
                    }
                }
                JsonObject pid = pump["pid"];
                if (!pid.isNull() && !pid.containsKey("errorExpression")) {
                    int ignored;
                    if (!source(pid, ignored)) return fail("Unknown PID sensor extension");
                    std::string ext = pid["extension"] | "";
                    if (!ext.empty()) pid["tempSensorId"] = ext + "/" + std::string(pid["tempSensorId"] | "");
                }
            }
        }
    for (JsonPair group : doc["HeatingSystem"].as<JsonObject>())
        for (JsonObject element : group.value().as<JsonArray>())
            for (JsonObject pump : element["pumps"].as<JsonArray>())
            {
                JsonObject pid = pump["pid"];
                if (!pid.containsKey("errorExpression"))
                    continue;
                std::vector<PidErrorTerm> terms;
                if (pump["workingMode"] != "PWM" ||
                    !compilePidErrorExpression(pid["errorExpression"], terms))
                    return fail("Invalid PWM PID errorExpression");
                for (const PidErrorTerm &term : terms)
                    if (term.operation == PidErrorTerm::SENSOR && !sensorIds.count(term.sensorId))
                    {
                        error = "Unknown PID expression sensor: " + term.sensorId;
                        return false;
                    }
            }
    return true;
}
