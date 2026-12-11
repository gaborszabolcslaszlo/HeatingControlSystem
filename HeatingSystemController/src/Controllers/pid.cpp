
#include "pid.h"
#include <Arduino.h>

PID::PID() : PID(0.0f, 0.0f, 0.0f) {}

PID::PID(float kp, float ki, float kd)
    : Kp(kp),
      Ki(ki),
      Kd(kd),
      outMin(0.0f),
      outMax(100.0f),
      deadZoneMin(0.0f),
      deadZoneMax(0.0f),
      integral(0.0f),
      prevInput(0.0f),
      enabled(true),
      initialized(false),
      allparamok(false),
      tempSensorId(""),
      setPointConfig(0.0f)
{
}

float PID::limit(float value, float minVal, float maxVal)
{
    if (value < minVal)
        return minVal;

    if (value > maxVal)
        return maxVal;

    return value;
}

// PID felfuggesztese vagy folytatasa
void PID::setEnabled(bool state, float currentInput)
{
    if (state == enabled)
        return;

    enabled = state;
    lastComputeTime = millis();

    if (enabled)
    {
        prevInput = currentInput;
        initialized = true;
    }
}

void PID::reset(float currentInput)
{
    integral = 0.0f;
    prevInput = currentInput;
    lastComputeTime = millis();
    initialized = true;
    tracking = false;
}

void PID::trackOutput(float setpoint, float input, float appliedOutput)
{
    trackedOutput = limit(appliedOutput, outMin, outMax);
    const float offset = deadZoneMax > deadZoneMin ? deadZoneMax : 0.0f;
    const float demand = trackedOutput > offset ? trackedOutput - offset : 0.0f;
    // The integral must be signed to cancel P during a stopped manual command.
    integral = demand - Kp * (setpoint - input);
    prevInput = input;
    lastComputeTime = millis();
    initialized = true;
    tracking = true;
}

// PID szamitas valtozo idovel
float PID::compute(float setpoint, float input)
{
    unsigned long now = millis();
    unsigned long dt_ms = now - lastComputeTime;

    if (!enabled)
    {
        // A szunet ideje ne szamitson bele
        lastComputeTime = now;
        return 0.0f;
    }

    if (tracking)
    {
        // Rebase at release as the temperature may have changed since tracking.
        trackOutput(setpoint, input, trackedOutput);
        tracking = false;
        return trackedOutput;
    }

    float output = Kp * (setpoint - input) + integral;

    if (!initialized)
    {
        prevInput = input;
        initialized = true;
    }
    else if (dt_ms == 0 || dt_ms > 60000UL)
    {
        prevInput = input;
    }
    else
    {
        float dt = dt_ms * 0.001f;
        float error = setpoint - input;

        float P = Kp * error;

        float D = -Kd * (input - prevInput) / dt;

        const float increment = Ki * error * dt;
        const float candidate = P + integral + increment + D;
        const float offset = deadZoneMax > deadZoneMin ? deadZoneMax : 0.0f;
        const float upper = outMax - offset;
        const float lower = outMin > offset ? outMin - offset : 0.0f;
        // Do not integrate farther into either output limit. Always allow
        // integration back toward the controllable range (also for negative Ki).
        if (!((increment > 0.0f && candidate > upper) ||
              (increment < 0.0f && candidate < lower)))
            integral += increment;

        prevInput = input;

        output = P + integral + D;
    }

    lastComputeTime = now;

    // A szivattyú indulási eltolása a pozitív PID-igényhez adódik.
    if (deadZoneMax > deadZoneMin)
    {
        if (output <= 0.0f)
            return 0.0f;

        output += deadZoneMax;
    }

    return limit(output, outMin, outMax);
}
