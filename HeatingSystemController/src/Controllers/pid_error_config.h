#pragma once

#include "pid.h"
#include <ArduinoJson.h>
#include <cmath>
#include <utility>
// Leave room for configuration containers around the expression tree.
constexpr int configJsonNestingLimit = maxPidErrorTerms + 12;

// Compile a JSON expression tree to postfix terms once, during config loading.
inline bool compilePidErrorExpression(JsonVariantConst node, std::vector<PidErrorTerm> &terms,
                                      unsigned int depth = 0)
{
    if (depth >= maxPidErrorTerms || terms.size() >= maxPidErrorTerms)
        return false;
    if (node.is<float>())
    {
        const float value = node.as<float>();
        if (!std::isfinite(value))
            return false;
        terms.push_back({PidErrorTerm::CONSTANT, value, {}});
        return true;
    }

    const JsonObjectConst object = node.as<JsonObjectConst>();
    if (object.size() == 1 && object["sensorId"].is<const char *>())
    {
        std::string id = object["sensorId"].as<const char *>();
        if (id.empty())
            return false;
        terms.push_back({PidErrorTerm::SENSOR, 0, std::move(id)});
        return true;
    }

    const char *op = object["op"] | "";
    if (object.size() != 3 || op[0] == '\0' || op[1] != '\0')
        return false;
    PidErrorTerm::Operation operation;
    switch (op[0])
    {
    case '+': operation = PidErrorTerm::ADD; break;
    case '-': operation = PidErrorTerm::SUBTRACT; break;
    case '*': operation = PidErrorTerm::MULTIPLY; break;
    case '/': operation = PidErrorTerm::DIVIDE; break;
    default: return false;
    }
    if (!compilePidErrorExpression(object["left"], terms, depth + 1) ||
        !compilePidErrorExpression(object["right"], terms, depth + 1) ||
        terms.size() >= maxPidErrorTerms)
        return false;
    terms.push_back({operation, 0, {}});
    return true;
}
