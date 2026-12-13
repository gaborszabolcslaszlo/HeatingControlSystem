#pragma once
#include <ArduinoJson.h>
void beginExtensions(JsonDocument &config);
void updateExtensions();
bool isRemoteIO(int id);
void setRemoteIO(int id, int value);
#ifdef TESTINGOVER_API
void handleExtensionTestSensors();
#endif
