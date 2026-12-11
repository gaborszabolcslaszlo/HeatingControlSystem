#pragma once

void writePwmIO(int id, int duty);
void writeIO(int id, int value);
void setManualPwmIO(int id, int duty);
void clearManualIO(int id);
bool getManualIOValue(int id, int &value);
