#include <Arduino.h>
#include <ESP8266WiFi.h>
#include <WiFiUdp.h>
#include <LittleFS.h>
#include <ArduinoJson.h>
#include <Wire.h>
#include <PCA9685.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <memory>
#include "local_config.h"
#ifdef TESTINGOVER_API
#include "../../shared/test_sensors.h"
#endif

namespace {
constexpr uint16_t port = 42100;
WiFiUDP udp;
ESP8266WebServer server(80);
PCA9685 pwm;
JsonDocument base, outputs;
std::unique_ptr<OneWire> wire;
std::unique_ptr<DallasTemperature> sensors;
IPAddress master;
unsigned long lastCommand = 0, lastHello = 0, conversionAt = 0;
unsigned long timeoutMs = 5000;
unsigned long lastReconnect = 0;
bool wifiWasConnected = false;
uint32_t sequence = 0, challenge = 0;
bool configured = false, fault = true, pcaOk = false, conversionPending = false;
int led = -1, buzzer = -1;
bool ledActiveLow = false;
char packet[4096];
JsonDocument temperatures;

void logEvent(const char *message) {
    Serial.printf("[%lu ms] %s\n", millis(), message);
}

void logUdpIssue(const char *message) {
    static unsigned long lastLog = 0;
    static bool logged = false;
    const unsigned long now = millis();
    if (logged && now - lastLog < 5000UL) return;
    logged = true;
    lastLog = now;
    logEvent(message);
}
#ifdef TESTINGOVER_API
uint32_t testRevision = 0;
void setupTestApi() {
    server.on("/setTemp", HTTP_POST, []() {
        if (!LocalConfig::provisioned(base) ||
            server.header("X-Extension-Token") != base["token"].as<String>()) {
            server.send(401, "application/json", "{\"error\":\"Invalid extension token\"}"); return;
        }
        JsonDocument request;
        std::string error;
        if (server.arg("plain").length() > 2048 ||
            deserializeJson(request, server.arg("plain")) || !validateTestSensors(request["sensors"], error)) {
            server.send(400, "application/json", "{\"error\":\"Invalid sensors snapshot\"}"); return;
        }
        temperatures.set(request["sensors"]);
        logEvent("Test sensor snapshot applied via HTTP");
        server.send(200, "application/json", "{\"status\":\"applied\"}");
    });
}
#endif
void apply(bool failsafe) {
    if (!pcaOk) return;
    for (JsonObject o : outputs.as<JsonArray>()) {
        if (!o["channel"].is<int>() || o["channel"].as<int>() < 0 || o["channel"].as<int>() > 15) continue;
        int value = o[failsafe ? "failsafeValue" : "value"] | 0;
        if (value < 0 || value > 100) continue;
        if (o["mode"] == "ON/OFF") value = value > 0 ? 100 : 0;
#ifndef TESTINGOVER_API
        pwm.setChannelDutyCycle(o["channel"].as<int>(), value);
#endif
    }
}
void send(JsonDocument &message) {
    message["deviceId"] = base["deviceId"];
    message["token"] = base["token"];
    String data; serializeJson(message, data);
    if (data.length() >= sizeof(packet)) {
        logUdpIssue("UDP send failed: message exceeds packet limit");
        return;
    }
    if (!udp.beginPacket(master, port)) {
        logUdpIssue("UDP send failed: could not start packet");
        return;
    }
    const size_t written = udp.write(reinterpret_cast<const uint8_t *>(data.c_str()), data.length());
    if (!udp.endPacket() || written != data.length())
        logUdpIssue("UDP send failed: packet could not be sent in full");
}
void trip(const char *reason) {
    if (fault) return;
    fault = true;
    apply(true);
    sequence = 0;
    ++challenge;
    logEvent(reason);
}
}
void setup() {
    Serial.begin(115200);
    logEvent("Extension boot");
    challenge = ESP.getCycleCount();
    LocalConfig::begin(base);
    WiFi.persistent(false);
    WiFi.mode(WIFI_STA);
#ifdef TESTINGOVER_API
    server.collectHeaders("Content-Type", "X-Extension-Token");
    setupTestApi();
#else
    server.collectHeaders("Content-Type");
#endif
    LocalConfig::registerPortal(server, base);
    if (!LocalConfig::provisioned(base)) {
        logEvent("Extension is not provisioned; pull D0/GPIO16 to GND to enable the setup AP");
        return;
    }
#ifdef TESTINGOVER_API
    // The test bench has no external status LED connected to ledPin.
    led = base["testLedPin"] | LED_BUILTIN;
    ledActiveLow = base["testLedActiveLow"] | true;
#else
    led = base["ledPin"] | 12;
#endif
    buzzer = base["buzzerPin"] | 13;
    pinMode(led, OUTPUT);
    digitalWrite(led, ledActiveLow ? HIGH : LOW);
    pinMode(buzzer, OUTPUT);
#ifndef TESTINGOVER_API
    Wire.begin(base["sda"] | 4, base["scl"] | 5);
    const int address = base["pcaAddress"] | 65;
    Wire.beginTransmission(address); pcaOk = Wire.endTransmission() == 0;
    Serial.printf("[%lu ms] PCA9685 at 0x%02X: %s\n", millis(), address, pcaOk ? "ready" : "not responding");
    if (pcaOk) {
        pwm.setupSingleDevice(Wire, address);
        for (int ch = 0; ch < 16; ++ch) pwm.setChannelDutyCycle(ch, 0);
        pwm.setToFrequency(base["pwmFrequency"] | 1000);
        if (base["inverted"] | true) pwm.setAllDevicesOutputsInverted();
        // Restore the last provisioned failsafe before connecting to the master.
        File saved = LittleFS.open("/outputs.json", "r");
        if (saved && !deserializeJson(outputs, saved)) {
            configured = true; apply(true);
            logEvent("Restored saved output configuration and applied failsafe");
        } else {
            logEvent("No readable saved output configuration; waiting for master");
        }
    }
    wire.reset(new OneWire(base["oneWirePin"] | 14));
    sensors.reset(new DallasTemperature(wire.get())); sensors->begin();
    sensors->setResolution(10); sensors->setWaitForConversion(false);
    Serial.printf("[%lu ms] OneWire devices detected: %u\n", millis(), unsigned(sensors->getDeviceCount()));
#else
    pcaOk = true;
    temperatures.to<JsonObject>();
    logEvent("Test firmware: physical outputs disabled; HTTP test API enabled");
#endif
    if (!master.fromString(base["masterAddress"] | "192.168.4.1"))
        logEvent("Invalid masterAddress in configuration");
    Serial.printf("[%lu ms] Connecting Wi-Fi; master %s:%u\n", millis(), master.toString().c_str(), unsigned(port));
    WiFi.setAutoReconnect(true);
    WiFi.begin(base["masterSSID"].as<const char *>(), base["masterPassword"].as<const char *>());
    lastReconnect = millis();
}
void loop() {
    if (LocalConfig::restartRequested()) {
        trip("Failsafe applied: restarting after local configuration change");
        ESP.restart();
        return;
    }
    if (!LocalConfig::provisioned(base)) {
        LocalConfig::servicePortal(server, base);
        delay(1);
        return;
    }
    const bool connected = WiFi.status() == WL_CONNECTED;
    if (connected != wifiWasConnected) {
        udp.stop();
        if (connected) {
            const bool bound = udp.begin(port);
            lastHello = millis() - 1000UL;
            Serial.printf("[%lu ms] Wi-Fi connected, local IP %s; UDP listener %s\n",
                          millis(), WiFi.localIP().toString().c_str(), bound ? "ready" : "failed to bind");
        } else {
            logEvent("Master Wi-Fi lost");
        }
        wifiWasConnected = connected;
    }
    if (!connected && millis() - lastReconnect >= 10000UL) {
        Serial.printf("[%lu ms] Wi-Fi reconnect attempt (status=%d)\n", millis(), int(WiFi.status()));
        WiFi.reconnect();
        lastReconnect = millis();
    }
    if (!connected) trip("Failsafe applied: Wi-Fi disconnected");
    else if (millis() - lastCommand >= timeoutMs) trip("Failsafe applied: master command timed out");
    LocalConfig::servicePortal(server, base);
    const unsigned long now = millis();
    // Slow heartbeat during normal operation; fast blink in failsafe.
    const bool ledOn = fault ? (now % 500UL >= 250UL) : (now % 2000UL < 150UL);
    digitalWrite(led, ledOn != ledActiveLow ? HIGH : LOW);
    digitalWrite(buzzer, fault && (millis() % 2000 < 200) ? HIGH : LOW);
#ifndef TESTINGOVER_API
    if (!conversionPending) { sensors->requestTemperatures(); conversionAt = millis(); conversionPending = true; }
    if (conversionPending && millis() - conversionAt >= 200) {
        temperatures.clear();
        for (int i = 0; i < sensors->getDeviceCount() && i < 32; ++i) {
            DeviceAddress address;
            if (!sensors->getAddress(address, i)) continue;
            float value = sensors->getTempC(address);
            if (value == DEVICE_DISCONNECTED_C || !isfinite(value)) continue;
            char id[17]; for (int j = 0; j < 8; ++j) snprintf(id + j * 2, 3, "%02X", address[j]);
            temperatures[id] = value;
        }
        conversionPending = false;
    }
#endif
    if (WiFi.status() == WL_CONNECTED && millis() - lastHello >= 1000) {
        JsonDocument hello; hello["kind"] = "hello"; hello["challenge"] = challenge; send(hello); lastHello = millis();
    }
    static unsigned long lastSummary = 0;
    if (millis() - lastSummary >= 30000UL) {
        lastSummary = millis();
        Serial.printf("[%lu ms] Status: Wi-Fi=%s, mode=%s, last sequence=%lu, valid sensors=%u, outputs=%u\n",
                      lastSummary, connected ? "connected" : "disconnected", fault ? "failsafe" : "active",
                      static_cast<unsigned long>(sequence), unsigned(temperatures.size()), unsigned(outputs.size()));
    }
    int size = udp.parsePacket();
    if (size > 0) {
        const IPAddress peer = udp.remoteIP();
        int bytes = udp.read(packet, sizeof(packet));
        JsonDocument msg;
        if (peer != master) { logUdpIssue("Command ignored: sender IP is not masterAddress"); return; }
        if (size >= static_cast<int>(sizeof(packet)) || bytes != size || deserializeJson(msg, packet, bytes)) {
            logUdpIssue("Command ignored: invalid UDP packet size or JSON"); return;
        }
        if (msg["kind"] != "command" ||
            msg["deviceId"].as<String>() != base["deviceId"].as<String>() ||
            msg["token"].as<String>() != base["token"].as<String>()) {
            logUdpIssue("Command ignored: wrong message kind, device ID or token"); return;
        }
        if (!pcaOk) { logUdpIssue("Command ignored: PCA9685 unavailable"); return; }
        if (msg["challenge"].as<uint32_t>() != challenge || !msg["sequence"].is<uint32_t>() || msg["sequence"].as<uint32_t>() <= sequence ||
            !msg["outputs"].is<JsonArray>() || msg["outputs"].size() > 16) {
            logUdpIssue("Command ignored: challenge, sequence or output list invalid"); return;
        }
        const unsigned long timeout = msg["timeoutMs"] | 0UL;
        if (timeout < 750 || timeout > 60000) { logUdpIssue("Command ignored: timeout out of range"); return; }
        bool used[16] = {};
        for (JsonObject o : msg["outputs"].as<JsonArray>()) {
            int ch = o["channel"] | -1;
            if (ch < 0 || ch > 15 || used[ch] || (o["mode"] != "PWM" && o["mode"] != "ON/OFF")) {
                logUdpIssue("Command ignored: invalid or duplicate output channel or mode"); return;
            }
            used[ch] = true;
            for (const char *key : {"value", "startupValue", "failsafeValue"})
                if (!o[key].is<int>() || o[key].as<int>() < 0 || o[key].as<int>() > 100) {
                    logUdpIssue("Command ignored: output value outside 0-100 or missing"); return;
                }
        }
#ifdef TESTINGOVER_API
        if (!msg["testSensors"].isNull()) {
            std::string error;
            if (!msg["testRevision"].is<uint32_t>() || !validateTestSensors(msg["testSensors"], error)) {
                logUdpIssue("Command ignored: invalid test sensor snapshot"); return;
            }
            temperatures.set(msg["testSensors"]);
            const uint32_t revision = msg["testRevision"].as<uint32_t>();
            if (revision != testRevision)
                Serial.printf("[%lu ms] Test sensor snapshot applied via UDP (revision=%lu)\n",
                              millis(), static_cast<unsigned long>(revision));
            testRevision = revision;
        }
#endif
        JsonDocument persisted;
        persisted.set(msg["outputs"]);
        for (JsonObject o : persisted.as<JsonArray>()) o.remove("value");
        JsonDocument previous;
        previous.set(outputs);
        for (JsonObject o : previous.as<JsonArray>()) o.remove("value");
        String a, b; serializeJson(persisted, a); serializeJson(previous, b);
#ifndef TESTINGOVER_API
        if (a != b || !configured) {
            File out = LittleFS.open("/outputs.tmp", "w");
            if (!out || serializeJson(persisted, out) != a.length()) {
                trip("Failsafe applied: cannot save output configuration");
                logUdpIssue("Command ignored: failed to write /outputs.tmp"); return;
            }
            out.close();
            if (!LittleFS.rename("/outputs.tmp", "/outputs.json")) {
                trip("Failsafe applied: cannot store output configuration");
                logUdpIssue("Command ignored: failed to rename /outputs.tmp"); return;
            }
            logEvent("Output configuration saved");
        }
#endif
        if (a != b) apply(true);
        const bool recovering = fault;
        outputs.set(msg["outputs"]); configured = true;
        sequence = msg["sequence"]; timeoutMs = timeout; lastCommand = millis(); fault = false;
        apply(false);
        if (recovering)
            Serial.printf("[%lu ms] Master command accepted; failsafe cleared (sequence=%lu, timeout=%lu ms)\n",
                          millis(), static_cast<unsigned long>(sequence), timeoutMs);
        JsonDocument state;
        state["kind"] = "state"; state["challenge"] = challenge; state["sequence"] = sequence;
        state["sensors"].set(temperatures);
        state["outputs"].set(outputs);
#ifdef TESTINGOVER_API
        state["testOverApi"] = true;
        state["testRevision"] = testRevision;
#endif
        send(state);
    }
    delay(1);
}
