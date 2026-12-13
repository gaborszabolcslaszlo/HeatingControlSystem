#include "hardware_io.h"

#include "app_globals.h"
#include "extension_bus.h"

namespace
{
void applyPwmIO(int id, int duty)
{
#ifndef TESTINGOVER_API
  // A PCA9685 könyvtár százalékos értéket vár (0..100), és maga alakítja
  // át 12 bites számlálóértékre. Itt nem szabad újra 0..4096 tartományra
  // skálázni.
  if (id < 16) pwmController.setChannelDutyCycle(id, static_cast<double>(duty));
#endif
  if (isRemoteIO(id)) setRemoteIO(id, duty);
  IOMap[id] = duty;
  isDataNew = true;
}
}

void writePwmIO(int id, int duty)
{
  if (id < 0 || id > static_cast<int>(MAX_IO_ID) || (id >= 16 && !isRemoteIO(id)))
  {
    return;
  }
  if (manualIOOverrides.count(id) && manualIOOverrides[id])
  {
    return;
  }
  applyPwmIO(id, duty);
}

void writeIO(int id, int value)
{
  if (id < 0 || id > static_cast<int>(MAX_IO_ID) || (id >= 16 && !isRemoteIO(id)))
  {
    return;
  }
  if (manualIOOverrides.count(id) && manualIOOverrides[id])
  {
    return;
  }

  applyPwmIO(id, value > 0 ? 100 : 0);
}

void setManualPwmIO(int id, int duty)
{
  if (id < 0 || id > static_cast<int>(MAX_IO_ID) || (id >= 16 && !isRemoteIO(id)))
  {
    return;
  }
  manualIOOverrides[static_cast<size_t>(id)] = true;
  applyPwmIO(id, duty);
}

void clearManualIO(int id)
{
  if (id >= 0)
  {
    manualIOOverrides.erase(id);
  }
}

bool getManualIOValue(int id, int &value)
{
  if (id < 0 || !manualIOOverrides.count(id) || !manualIOOverrides[id])
    return false;
  const auto found = IOMap.find(id);
  value = found == IOMap.end() ? 0 : found->second;
  return true;
}

