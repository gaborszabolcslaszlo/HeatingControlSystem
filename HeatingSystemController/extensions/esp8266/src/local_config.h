#pragma once

#include <ArduinoJson.h>
#include <ESP8266WebServer.h>

namespace LocalConfig {
void begin(JsonDocument &config);
bool provisioned(const JsonDocument &config);
void registerPortal(ESP8266WebServer &server, const JsonDocument &config);
void servicePortal(ESP8266WebServer &server, const JsonDocument &config);
bool restartRequested();
}
