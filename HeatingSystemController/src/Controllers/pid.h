
#ifndef PID_H
#define PID_H

#include <string>
#include <vector>

struct PidErrorTerm
{
    enum Operation { CONSTANT, SENSOR, ADD, SUBTRACT, MULTIPLY, DIVIDE };
    Operation operation;
    float constant;
    std::string sensorId;
};

constexpr unsigned int maxPidErrorTerms = 31;

class PID
{
public:
    float Kp;
    float Ki;
    float Kd;

    float outMin;
    float outMax;

    // Ha deadZoneMax > deadZoneMin, a pozitív PID-igényhez deadZoneMax
    // indulási eltolás adódik. Nulla vagy negatív igénynél 0 PWM a kimenet.
    float deadZoneMin;
    float deadZoneMax;

    float integral;
    float prevInput;

    bool enabled;
    bool initialized;

    bool allparamok;

    std::string tempSensorId;
    std::vector<PidErrorTerm> errorExpression;

    float setPointConfig;

    unsigned long lastComputeTime = 0;

    PID();

    PID(float kp, float ki, float kd);

    static float limit(float value,
                       float minVal,
                       float maxVal);

    void setEnabled(bool state, float currentInput);

    void reset(float currentInput);

    // Track the applied command while another controller owns the actuator.
    void trackOutput(float setpoint, float input, float appliedOutput);

    float compute(float setpoint,
                  float input);

private:
    bool tracking = false;
    float trackedOutput = 0.0f;
};

#endif
