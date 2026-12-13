
#include "Bojler.h"

Bojler::Bojler(MessageBus &bus, std::string name) : HeatingElement(bus, name) {}

void Bojler::updatePumps()
{
    const auto runPump = [](Pump &pump, bool requested)
    {
        if (requested != pump.active)
        {
            if (requested)
                pump.enable();
            else
                pump.disable();
        }
        pump.update();
    };

    bool pwmDemand = false;
    for (Pump &pump : pumps)
        if (pump.workingMode == PumpWorkingMode::PWM)
        {
            runPump(pump, needHeating);
            pwmDemand |= pump.getControlSignal() > 0;
        }

    // The ON/OFF pump follows an active PWM heat demand, not invalid measurements.
    isActive = needHeating && pwmDemand;
    for (Pump &pump : pumps)
        if (pump.workingMode == PumpWorkingMode::ONOFF)
            runPump(pump, isActive);

    setStateValue(name, "state", isActive ? "HEATING" : "STANDBY");
}

// Bojler vezérlése melegvíz igény esetén
void Bojler::manageHotWater(float hotWaterDemandTemp)
{
}
