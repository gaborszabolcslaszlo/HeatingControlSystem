#include "extension_bus.h"
#include "app_globals.h"
#include "system_health.h"
#include <WiFiUdp.h>
#include <cmath>
#include <memory>
#ifdef TESTINGOVER_API
#include "../extensions/shared/test_sensors.h"
#include "web_api.h"
#endif

namespace {
struct Node {
    String name, device, token;
    int offset;
    unsigned long poll, timeout, sent = 0, received = 0;
    uint32_t sequence = 0, challenge = 0;
    bool online = false, pending = false;
    IPAddress ip;
    JsonDocument config;
#ifdef TESTINGOVER_API
    JsonDocument testSensors;
    uint32_t testRevision = 0, acknowledgedTestRevision = 0;
    bool testCapable = false;
#endif
};
std::vector<std::unique_ptr<Node>> nodes;
WiFiUDP socket;
constexpr uint16_t port = 42100;
char buffer[4096];

void invalidateSensors(const std::string &name)
{
    const std::string prefix = name + "/";
    for (const auto &location : Sensor::LocationsById)
        if (location.first.compare(0, prefix.size(), prefix) == 0)
            Sensor::SensorsValue[location.first] = NAN;
}

void updateReportedOutputs(const Node &node, JsonArrayConst outputs)
{
    const std::string name(node.name.c_str());
    float values[16];
    for (float &value : values) value = NAN;
    for (JsonObjectConst output : outputs) {
        const int channel = output["channel"] | -1;
        if (channel >= 0 && channel < 16 && output["value"].is<float>())
            values[channel] = output["value"].as<float>();
    }
    for (JsonObjectConst output : node.config["outputs"].as<JsonArrayConst>()) {
        const int channel = output["channel"].as<int>();
        const std::string key = "io" + std::to_string(channel);
        if (std::isfinite(values[channel]))
            HeatingElement::setStateValue(name, key, values[channel]);
        else
            HeatingElement::setStateValue(name, key, "unavailable");
    }
}
#ifdef TESTINGOVER_API
#ifdef ESP32
SemaphoreHandle_t testMutex = nullptr;
#endif
struct TestLock {
    TestLock() {
#ifdef ESP32
        if (testMutex) xSemaphoreTake(testMutex, portMAX_DELAY);
#endif
    }
    ~TestLock() {
#ifdef ESP32
        if (testMutex) xSemaphoreGive(testMutex);
#endif
    }
};
#endif
}
void beginExtensions(JsonDocument &config)
{
#if defined(TESTINGOVER_API) && defined(ESP32)
    if (!testMutex) testMutex = xSemaphoreCreateMutex();
#endif
    nodes.clear();
    for (JsonObject ext : config["Extensions"].as<JsonArray>()) {
        std::unique_ptr<Node> n(new Node);
        n->name = ext["name"].as<String>(); n->device = ext["deviceId"].as<String>();
        n->token = ext["token"].as<String>(); n->offset = ext["ioOffset"];
        n->poll = ext["pollIntervalMs"] | 1000UL; n->timeout = ext["timeoutMs"] | 5000UL;
        n->config.set(ext);
        for (JsonObject out : ext["outputs"].as<JsonArray>()) IOMap[n->offset + out["channel"].as<int>()] = out["startupValue"];
        const std::string name(n->name.c_str());
        HeatingElement::setStateValue(name, "online", "false");
        updateReportedOutputs(*n, JsonArrayConst{});
        invalidateSensors(name);
        isDataNew = true;
        nodes.push_back(std::move(n));
    }
    if (!nodes.empty()) socket.begin(port);
}
bool isRemoteIO(int id) {
    for (const auto &n : nodes)
        for (JsonObject o : n->config["outputs"].as<JsonArray>())
            if (id == n->offset + o["channel"].as<int>()) return true;
    return false;
}
void setRemoteIO(int id, int value) { IOMap[id] = value; isDataNew = true; }
void updateExtensions()
{
    if (nodes.empty()) return;
    // Bounded work per loop; UDP avoids blocking TCP connect/read timeouts.
    for (int count = 0; count < 4; ++count) {
        int size = socket.parsePacket();
        if (!size) break;
        IPAddress peer = socket.remoteIP();
        int bytes = socket.read(buffer, sizeof(buffer));
        if (size >= static_cast<int>(sizeof(buffer)) || bytes != size) continue;
        JsonDocument msg;
        if (deserializeJson(msg, buffer, bytes)) continue;
        for (auto &n : nodes) {
            if (msg["deviceId"].as<String>() != n->device || msg["token"].as<String>() != n->token) continue;
            if (msg["kind"] == "hello") { n->ip = peer; n->challenge = msg["challenge"] | 0U; }
            else if (msg["kind"] == "state" && n->pending && peer == n->ip &&
                     msg["challenge"].as<uint32_t>() == n->challenge && msg["sequence"].is<uint32_t>() && msg["sequence"].as<uint32_t>() == n->sequence) {
                n->pending = false;
#ifdef TESTINGOVER_API
                {
                    TestLock lock;
                    n->testCapable = msg["testOverApi"] | false;
                    n->acknowledgedTestRevision = msg["testRevision"] | 0U;
                }
                HeatingElement::setStateValue(std::string(n->name.c_str()), "testRevision",
                    std::to_string(msg["testRevision"] | 0U).c_str());
                HeatingElement::setStateValue(std::string(n->name.c_str()), "testOverApi",
                    (msg["testOverApi"] | false) ? "true" : "false");
#endif
                n->received = millis(); n->online = true;
                invalidateSensors(n->name.c_str());
                updateReportedOutputs(*n, msg["outputs"].as<JsonArrayConst>());
                for (JsonPair p : msg["sensors"].as<JsonObject>()) {
                    const std::string key = std::string(n->name.c_str()) + "/" + p.key().c_str();
                    if (!p.value().is<float>() || !std::isfinite(p.value().as<float>())) continue;
                    if (Sensor::LocationsById.count(key)) Sensor::SensorsValue[key] = p.value().as<float>();
                }
                HeatingElement::setStateValue(std::string(n->name.c_str()), "online", "true");
                isDataNew = true;
            }
        }
    }
    bool unavailable = false;
    for (auto &n : nodes) {
        if (!n->online || millis() - n->received > n->timeout) {
            unavailable = true;
            if (n->online) {
                n->online = false;
                HeatingElement::setStateValue(std::string(n->name.c_str()), "online", "false");
                updateReportedOutputs(*n, JsonArrayConst{});
                isDataNew = true;
            }
            // Preserve a non-finite invalid marker, never a plausible stale value.
            invalidateSensors(n->name.c_str());
        }
        for (const auto &location : Sensor::LocationsById)
            if (location.first.compare(0, n->name.length() + 1, std::string(n->name.c_str()) + "/") == 0) {
                auto value = Sensor::SensorsValue.find(location.first);
                if (value == Sensor::SensorsValue.end() || !std::isfinite(value->second)) unavailable = true;
            }
        if (n->ip == IPAddress() || millis() - n->sent < n->poll) continue;
        JsonDocument request;
        request["kind"] = "command"; request["deviceId"] = n->device; request["token"] = n->token;
        request["sequence"] = ++n->sequence; request["challenge"] = n->challenge;
        request["timeoutMs"] = n->timeout;
        request["outputs"].set(n->config["outputs"]);
#ifdef TESTINGOVER_API
        {
            TestLock lock;
            if (n->testRevision) {
                request["testSensors"].set(n->testSensors);
                request["testRevision"] = n->testRevision;
            }
        }
#endif
        for (JsonObject output : request["outputs"].as<JsonArray>())
            output["value"] = IOMap[n->offset + output["channel"].as<int>()];
        String payload; serializeJson(request, payload);
        if (payload.length() < sizeof(buffer)) {
            socket.beginPacket(n->ip, port); socket.write(reinterpret_cast<const uint8_t *>(payload.c_str()), payload.length()); socket.endPacket();
            n->pending = true;
        }
        n->sent = millis();
    }
    setHealthCondition(HEALTH_EXTENSION_UNAVAILABLE, unavailable);
}

#ifdef TESTINGOVER_API
void handleExtensionTestSensors()
{
    if (!allowApiRequest()) return;
    JsonDocument request;
    if (server.arg("plain").length() > 2048 ||
        deserializeJson(request, server.arg("plain")) || !request["extension"].is<const char *>()) {
        server.send(400, "application/json", "{\"error\":\"Expected extension and sensors\"}"); return;
    }
    std::string error;
    if (!validateTestSensors(request["sensors"], error)) {
        JsonDocument reply; reply["error"] = error;
        String body; serializeJson(reply, body); server.send(400, "application/json", body); return;
    }
    for (auto &n : nodes) {
        if (n->name != request["extension"].as<String>()) continue;
        for (JsonPair sensor : request["sensors"].as<JsonObject>()) {
            std::string key = std::string(n->name.c_str()) + "/" + sensor.key().c_str();
            if (!Sensor::LocationsById.count(key)) {
                server.send(400, "application/json", "{\"error\":\"Sensor is not configured on this extension\"}"); return;
            }
        }
        JsonDocument reply;
        {
            TestLock lock;
            if (!n->testCapable) {
                server.send(409, "application/json", "{\"error\":\"Extension has not confirmed TESTINGOVER_API support\"}"); return;
            }
            n->testSensors.set(request["sensors"]);
            if (++n->testRevision == 0) ++n->testRevision;
            reply["status"] = "queued";
            reply["revision"] = n->testRevision;
        }
        String body; serializeJson(reply, body);
        server.send(202, "application/json", body); return;
    }
    server.send(404, "application/json", "{\"error\":\"Unknown extension\"}");
}
#endif
