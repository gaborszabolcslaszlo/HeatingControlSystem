#include "local_config.h"

#include <ESP8266WiFi.h>
#include <LittleFS.h>

namespace {
constexpr char configPath[] = "/config.json";
constexpr char tempPath[] = "/config.tmp";
constexpr char defaultApPassword[] = "HeatingSetup";
constexpr int resetPin = 0; // NodeMCU FLASH button, active low while running.
constexpr int setupPin = 16; // D0, external pull-up to 3.3 V; jumper to GND.
constexpr unsigned long setupDebounceMs = 50;
constexpr unsigned long apRetryMs = 5000;
constexpr size_t maxConfigSize = 2048;
constexpr unsigned long resetHoldMs = 5000;
const IPAddress apAddress(192, 168, 50, 1);
const IPAddress apNetmask(255, 255, 255, 0);
bool fsReady = false, restartPending = false;
unsigned long restartAt = 0;

constexpr char portalHtml[] PROGMEM = R"HTML(
<!doctype html>
<html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Heating extension setup</title>
<style>
body{font:16px system-ui,sans-serif;max-width:48rem;margin:2rem auto;padding:0 1rem}
textarea{box-sizing:border-box;width:100%;font:14px monospace;min-height:20rem}
label{display:block;margin:.75rem 0} input,button{font:inherit;padding:.45rem}
input{max-width:100%} button{margin-top:.75rem}
</style>
<h1>Heating extension setup</h1>
<form id="form">
<label for="cfg">Local configuration (JSON)</label>
<textarea id="cfg" required spellcheck="false"></textarea>
<label>Master Wi-Fi password <input id="masterPassword" type="password" autocomplete="new-password"></label>
<label>Shared device token <input id="token" type="password" autocomplete="new-password"></label>
<label>Setup AP password <input id="setupPassword" type="password" autocomplete="new-password"></label>
<p>Leave password fields blank to keep their saved values. For an open master
network, add <code>"masterPassword": ""</code> to the JSON.</p>
<button id="save" type="submit" disabled>Save and restart</button>
<p id="status" role="status"></p>
</form>
<script>
const editor = document.querySelector('#cfg');
const save = document.querySelector('#save');
const status = document.querySelector('#status');
fetch('/config').then(async response => {
  if (!response.ok) throw new Error('Current configuration could not be loaded.');
  editor.value = JSON.stringify(await response.json(), null, 2);
  save.disabled = false;
}).catch(error => { status.textContent = error.message; });
document.querySelector('#form').addEventListener('submit', async event => {
  event.preventDefault();
  save.disabled = true;
  try {
    const config = JSON.parse(editor.value);
    if (!config || Array.isArray(config) || typeof config !== 'object')
      throw new Error('Expected a JSON object.');
    for (const key of ['masterPassword', 'token', 'setupPassword']) {
      const input = document.getElementById(key);
      if (input.value) config[key] = input.value;
    }
    const response = await fetch('/config', {
      method:'POST', headers:{'Content-Type':'application/json'}, body:JSON.stringify(config)
    });
    const result = await response.json();
    if (!response.ok) throw new Error(result.error || 'Save failed.');
    status.textContent = 'Saved. The extension will restart. Reconnect to its setup access point.';
  } catch (error) {
    status.textContent = error.message;
    save.disabled = false;
  }
});
</script></html>
)HTML";

String chipName(const char *prefix) {
    char name[32];
    snprintf(name, sizeof(name), "%s%06lX", prefix, static_cast<unsigned long>(ESP.getChipId()));
    return String(name);
}

void factoryConfig(JsonDocument &config) {
    config.clear();
    config["deviceId"] = chipName("extension-");
    config["masterSSID"] = "";
    config["masterPassword"] = "";
    config["token"] = "";
    config["masterAddress"] = "192.168.4.1";
    config["setupPassword"] = defaultApPassword;
    config["sda"] = 4;
    config["scl"] = 5;
    config["oneWirePin"] = 14;
    config["ledPin"] = 12;
    config["buzzerPin"] = 13;
    config["pcaAddress"] = 65;
    config["pwmFrequency"] = 1000;
    config["inverted"] = true;
}

bool validPin(int pin) {
    // Keep GPIO0 and GPIO16 free for reset/setup, and leave UART and flash alone.
    return pin == 2 || pin == 4 || pin == 5 || (pin >= 12 && pin <= 15);
}

const char *validate(const JsonDocument &config) {
    if (!config.is<JsonObjectConst>()) return "Expected a JSON object";
    for (const char *key : {"deviceId", "masterSSID", "masterPassword", "token", "masterAddress", "setupPassword"})
        if (!config[key].is<const char *>()) return "Device and Wi-Fi fields must be strings";
    const String device = config["deviceId"].as<String>();
    const String ssid = config["masterSSID"].as<String>();
    const String password = config["masterPassword"].as<String>();
    const String token = config["token"].as<String>();
    const String apPassword = config["setupPassword"].as<String>();
    if (device.isEmpty() || device.length() > 48 || ssid.length() > 32 ||
        (!password.isEmpty() && (password.length() < 8 || password.length() > 63)))
        return "Invalid device ID, SSID or Wi-Fi password length";
    if ((!ssid.isEmpty() || !token.isEmpty()) && (ssid.isEmpty() || token.length() < 16 || token.length() > 128))
        return "Provisioning needs both a master SSID and a 16-128 character token";
    if (apPassword.length() < 8 || apPassword.length() > 63) return "Setup password must be 8-63 characters";
    IPAddress master;
    if (!master.fromString(config["masterAddress"].as<const char *>()) || master == IPAddress())
        return "Invalid master IPv4 address";

    bool used[17] = {};
    for (const char *key : {"sda", "scl", "oneWirePin", "ledPin", "buzzerPin"}) {
        const int pin = config[key] | -1;
        if (!validPin(pin) || used[pin]) return "Invalid or duplicate hardware GPIO";
        used[pin] = true;
    }
    if (!config["testLedPin"].isNull()) {
        const int testLedPin = config["testLedPin"] | -1;
        if (!validPin(testLedPin) || testLedPin == config["buzzerPin"].as<int>())
            return "Invalid test LED GPIO";
    }
    const int address = config["pcaAddress"] | -1;
    const int frequency = config["pwmFrequency"] | -1;
    if (address < 0x40 || address > 0x7F || frequency < 24 || frequency > 1526 ||
        !config["inverted"].is<bool>() ||
        (!config["testLedActiveLow"].isNull() && !config["testLedActiveLow"].is<bool>()))
        return "Invalid PCA9685 settings or LED polarity";
    return nullptr;
}

bool persist(const JsonDocument &config) {
    if (!fsReady || config.overflowed() || measureJson(config) > maxConfigSize) return false;
    File file = LittleFS.open(tempPath, "w");
    if (!file) return false;
    const bool complete = serializeJson(config, file) == measureJson(config);
    file.close();
    if (complete && LittleFS.rename(tempPath, configPath)) return true;
    LittleFS.remove(tempPath);
    return false;
}

void scheduleRestart() {
    restartAt = millis();
    restartPending = true;
}

bool fromSetupAp(ESP8266WebServer &server) {
    auto client = server.client();
    if (client.localIP() == apAddress &&
        (uint32_t(client.remoteIP()) & uint32_t(apNetmask)) == (uint32_t(apAddress) & uint32_t(apNetmask))) return true;
    server.send(403, "application/json", "{\"error\":\"Connect to the extension setup access point\"}");
    return false;
}

void errorResponse(ESP8266WebServer &server, int status, const char *error) {
    JsonDocument result;
    result["error"] = error;
    String body;
    serializeJson(result, body);
    server.send(status, "application/json", body);
}
}

void LocalConfig::begin(JsonDocument &config) {
    pinMode(resetPin, INPUT_PULLUP);
    pinMode(setupPin, INPUT);
    factoryConfig(config);
    LittleFSConfig fsConfig;
    fsConfig.setAutoFormat(false);
    LittleFS.setConfig(fsConfig);
    fsReady = LittleFS.begin();
    if (!fsReady) {
        Serial.println("LittleFS unavailable; setup is read-only");
        return;
    }
    File file = LittleFS.open(configPath, "r");
    JsonDocument saved;
    if (!file || file.size() > maxConfigSize || deserializeJson(saved, file) || !saved.is<JsonObject>()) {
        Serial.println("No readable local config; using setup defaults");
        return;
    }
    // Merge defaults for configurations from older firmware versions.
    for (JsonPair entry : saved.as<JsonObject>()) config[entry.key().c_str()].set(entry.value());
    if (const char *error = validate(config)) {
        Serial.printf("Invalid local config: %s; using setup defaults\n", error);
        factoryConfig(config);
    }
}

bool LocalConfig::provisioned(const JsonDocument &config) {
    return config["masterSSID"].as<const char *>()[0] != '\0';
}

void LocalConfig::registerPortal(ESP8266WebServer &server, const JsonDocument &config) {
    server.on("/", HTTP_GET, [&server]() {
        if (!fromSetupAp(server)) return;
        server.sendHeader("Cache-Control", "no-store");
        server.send_P(200, PSTR("text/html; charset=utf-8"), portalHtml);
    });
    server.on("/config", HTTP_GET, [&server, &config]() {
        if (!fromSetupAp(server)) return;
        JsonDocument visible;
        visible.set(config);
        for (const char *key : {"masterPassword", "token", "setupPassword"}) visible.remove(key);
        String body;
        serializeJson(visible, body);
        server.sendHeader("Cache-Control", "no-store");
        server.send(200, "application/json", body);
    });
    server.on("/config", HTTP_POST, [&server, &config]() {
        if (!fromSetupAp(server)) return;
        if (restartPending) { errorResponse(server, 409, "Restart already pending"); return; }
        // A JSON body alone is not enough: cross-origin forms can send text/plain.
        String contentType = server.header("Content-Type");
        const int separator = contentType.indexOf(';');
        if (separator >= 0) contentType.remove(separator);
        contentType.trim();
        if (!contentType.equalsIgnoreCase("application/json")) {
            errorResponse(server, 415, "Content-Type must be application/json"); return;
        }
        const String body = server.arg("plain");
        JsonDocument updated;
        if (body.length() > maxConfigSize || deserializeJson(updated, body) || !updated.is<JsonObject>()) {
            errorResponse(server, 400, "Expected a JSON object up to 2048 bytes"); return;
        }
        JsonDocument candidate;
        candidate.set(config);
        for (JsonPair entry : updated.as<JsonObject>()) candidate[entry.key().c_str()].set(entry.value());
        if (const char *error = validate(candidate)) { errorResponse(server, 400, error); return; }
        if (measureJson(candidate) > maxConfigSize) { errorResponse(server, 400, "Configuration is too large"); return; }
        if (!persist(candidate)) { errorResponse(server, 503, "LittleFS write failed"); return; }
        Serial.println("Local configuration saved; restarting");
        server.send(202, "application/json", "{\"status\":\"saved\"}");
        scheduleRestart();
    });
}

void LocalConfig::servicePortal(ESP8266WebServer &server, const JsonDocument &config) {
    static bool lastReading = false, requested = false, active = false;
    static unsigned long changedAt = 0, lastAttempt = 0;
    const unsigned long now = millis();
    const bool grounded = digitalRead(setupPin) == LOW;
    if (grounded != lastReading) {
        lastReading = grounded;
        changedAt = now;
    }
    if (grounded != requested && now - changedAt >= setupDebounceMs) {
        requested = grounded;
        lastAttempt = now - apRetryMs;
    }

    if (!requested) {
        if (active) {
            server.stop();
            active = false;
        }
        if ((WiFi.getMode() & WIFI_AP) && now - lastAttempt >= apRetryMs) {
            lastAttempt = now;
            Serial.println(WiFi.enableAP(false) ? "Setup AP stopped" : "Setup AP stop failed");
        }
        return;
    }

    if (!active && now - lastAttempt >= apRetryMs) {
        lastAttempt = now;
        const String name = chipName("Heating-");
        if (!WiFi.softAPConfig(apAddress, apAddress, apNetmask) ||
            !WiFi.softAP(name.c_str(), config["setupPassword"].as<const char *>())) {
            WiFi.enableAP(false);
            Serial.println("Setup AP failed to start");
            return;
        }
        server.begin();
        active = true;
        Serial.printf("Setup AP %s: http://%s/\n", name.c_str(), WiFi.softAPIP().toString().c_str());
    }
    if (active)
        server.handleClient();
}

bool LocalConfig::restartRequested() {
    if (restartPending) return millis() - restartAt >= 500;
    static bool pressed = false;
    static unsigned long pressedAt = 0;
    if (digitalRead(resetPin) == LOW) {
        if (!pressed) {
            pressed = true;
            pressedAt = millis();
        }
        return false;
    }
    if (!pressed) return false;
    pressed = false;
    if (millis() - pressedAt < resetHoldMs) return false;
    JsonDocument defaults;
    factoryConfig(defaults);
    if (!persist(defaults)) {
        Serial.println("Factory reset failed: could not save defaults");
        return false;
    }
    Serial.println("Factory settings restored; restarting");
    return true;
}
