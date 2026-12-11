#include "Controllers/pid.h"
#include "HeatingSystemElements/pump.h"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <map>

static unsigned long clockMs = 0;
unsigned long millis() { return clockMs; }
std::map<std::string, float> Sensor::SensorsValue;
static std::map<int, int> outputs;
static std::map<int, int> manualOutputs;
bool getManualIOValue(int id, int &value)
{
    const auto found = manualOutputs.find(id);
    if (found == manualOutputs.end()) return false;
    value = found->second;
    return true;
}
void writeIO(int id, int value)
{
    if (!manualOutputs.count(id)) outputs[id] = value;
}
void writePwmIO(int id, int value) { writeIO(id, value); }

static bool near(float a, float b) { return std::fabs(a - b) < 0.001f; }

static void test_pid_tracking(float sign)
{
    PID pid(3 * sign, 0.1f * sign, 0.3f * sign);
    pid.deadZoneMax = 9;
    const float target = 50;
    float input = target - 10 * sign;
    for (int i = 0; i < 86400; ++i)
    {
        clockMs += 1000;
        pid.trackOutput(target, input, 0);
    }
    assert(near(pid.integral, -30));
    clockMs += 1000;
    // Even a changed measurement at the release must not cause a kick.
    input -= sign;
    assert(near(pid.compute(target, input), 0));
    clockMs += 1000;
    assert(pid.compute(target, input) < 12);

    pid.trackOutput(target, input, 45);
    clockMs += 300000;
    assert(near(pid.compute(target, input - sign), 45));
    clockMs += 1000;
    assert(pid.compute(target, input - sign) < 48);
}

static void test_saturation(float sign)
{
    PID pid(10 * sign, sign, 0);
    pid.deadZoneMax = 9;
    pid.compute(50, 50 - 20 * sign);
    for (int i = 0; i < 3600; ++i)
    {
        clockMs += 1000;
        assert(near(pid.compute(50, 50 - 20 * sign), 100));
    }
    assert(near(pid.integral, 0));
    clockMs += 1000;
    assert(near(pid.compute(50, 50), 0));
    for (int i = 0; i < 3600; ++i)
    {
        clockMs += 1000;
        assert(near(pid.compute(50, 50 + 20 * sign), 0));
    }
    assert(near(pid.integral, 0));

    // A saturated controller may integrate toward its operating range.
    pid.integral = 150;
    clockMs += 1000;
    pid.compute(50, 50 + sign);
    assert(near(pid.integral, 149));
}

static void test_pump(float sign, int pwm, int relay)
{
    manualOutputs.clear();
    outputs.clear();
    PID pid(3 * sign, 0.1f * sign, 0.3f * sign);
    pid.allparamok = true;
    pid.tempSensorId = "temperature";
    pid.setPointConfig = 50;
    pid.deadZoneMax = 9;
    Sensor::SensorsValue["temperature"] = 50 - 10 * sign;
    Pump pump(pwm, "pump", "mock", 100, 0, "PWM", relay, false, pid);
    pump.enable();
    pump.update();
    manualOutputs[pwm] = 0;
    outputs[pwm] = 0;
    for (int i = 0; i < 86400; ++i)
    {
        clockMs += 1000;
        pump.update();
        assert(outputs[pwm] == 0);
    }
    manualOutputs.clear();
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] == 0);
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] < 12);

    manualOutputs[relay] = 0;
    for (int i = 0; i < 3600; ++i)
    {
        clockMs += 1000;
        pump.update();
        assert(outputs[pwm] == 0);
    }
    manualOutputs.clear();
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] == 0);

    manualOutputs[pwm] = 45;
    outputs[pwm] = 45;
    clockMs += 1000;
    pump.update();
    manualOutputs.clear();
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] == 45);

    pump.setOperationOverride(30);
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] == 30);
    pump.setOperationOverride(-1);
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] == 30);

    pump.disable();
    clockMs += 300000;
    pump.update();
    assert(outputs[pwm] == 0);
    pump.enable();
    clockMs += 1000;
    pump.update();
    assert(outputs[pwm] == 0);
}

int main()
{
    for (float sign : {1.0f, -1.0f})
    {
        test_pid_tracking(sign);
        test_saturation(sign);
        test_pump(sign, sign > 0 ? 8 : 9, sign > 0 ? 3 : 4);
    }
    std::puts("PID/manual pump tests passed (including simulated 24-hour stops)");
}
