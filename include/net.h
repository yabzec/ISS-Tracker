#pragma once
#include <Arduino.h>

bool timeIsValid();
bool wifiConnect(uint32_t timeoutMs = 10000);
void wifiOff();
bool syncTime(uint32_t timeoutMs = 8000);
bool fetchTle(char* line1, char* line2, size_t len);
bool notifyLowBattery(uint8_t percent, uint32_t mv);
