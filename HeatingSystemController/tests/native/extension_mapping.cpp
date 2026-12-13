#include "extension_config.h"
#include <cassert>
#include <cstdio>
#include <fstream>
int main() {
    JsonDocument d;
    assert(!deserializeJson(d, R"({"Extensions":[{"name":"a","deviceId":"one","token":"1234567890123456","ioOffset":100,"outputs":[{"channel":0,"mode":"PWM","startupValue":0,"failsafeValue":100}]},{"name":"b","deviceId":"two","token":"1234567890123456","ioOffset":200,"outputs":[]}],"HeatingSystem":{"PUFER":[{"sensors":[{"extension":"a","id":"28ABC"}],"pumps":[{"extension":"a","IOnumber":0,"pid":{"extension":"a","tempSensorId":"28ABC"}}]}]}})"));
    JsonDocument original; original.set(d);
    std::string error;
    assert(normalizeExtensions(d,error));
    assert(d["HeatingSystem"]["PUFER"][0]["pumps"][0]["IOnumber"] == 100);
    assert(d["HeatingSystem"]["PUFER"][0]["sensors"][0]["id"] == "a/28ABC");
    assert(d["HeatingSystem"]["PUFER"][0]["pumps"][0]["pid"]["tempSensorId"] == "a/28ABC");
    d.set(original); d["Extensions"][1]["ioOffset"] = 110; assert(!normalizeExtensions(d,error));
    d.set(original); d["HeatingSystem"]["PUFER"][0]["pumps"][0]["IOnumber"] = 100;
    assert(normalizeExtensions(d,error));
    assert(d["HeatingSystem"]["PUFER"][0]["pumps"][0]["IOnumber"] == 100);
    d.set(original); d["HeatingSystem"]["PUFER"][0]["pumps"][0]["IOnumber"] = 200;
    assert(!normalizeExtensions(d,error));
    d.set(original); d["Extensions"][0]["ioOffset"] = 0; assert(!normalizeExtensions(d,error));
    d.set(original); d["HeatingSystem"]["PUFER"][0]["pumps"][0]["extension"] = "missing"; assert(!normalizeExtensions(d,error));
    d.set(original); d["HeatingSystem"]["PUFER"][0]["pumps"][0]["IOnumber"] = 1; assert(!normalizeExtensions(d,error));
    d.set(original); d["Extensions"][0]["outputs"][0]["failsafeValue"] = 101; assert(!normalizeExtensions(d,error));
    std::ifstream config("config/config.json");
    assert(!deserializeJson(d, config));
    JsonDocument installed;
    installed.set(d);
    assert(normalizeExtensions(d,error));
    d.set(installed);
    JsonObject expression = d["HeatingSystem"]["BOJLER"][0]["pumps"][0]["pid"]["errorExpression"];
    expression["right"]["sensorId"] = "missing";
    assert(!normalizeExtensions(d, error));
    assert(error == "Unknown PID expression sensor: missing");

    installed["HeatingSystem"]["KAZAN"][0]["sensors"][0]["position"] = "bojler_out";
    assert(!normalizeExtensions(installed, error));
    assert(error == "bojler_in and bojler_out are only valid on BOJLER");
    puts("Extension mapping tests passed (including existing local configuration)");
}
