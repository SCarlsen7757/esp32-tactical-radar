#pragma once

#include <Arduino.h>

// Extension point for future peripheral services (RGB LEDs, WebServer, REST API, etc.).
// Each service should run its own FreeRTOS task on Core 0, started inside begin().
//
// Usage in main.cpp (example):
//   static LedService ledService;
//   ledService.begin();
//
// Services are entirely decoupled from IRadarMode and ModeController.
class IService {
public:
    virtual void begin()                   = 0;
    virtual void loop(unsigned long nowMs) = 0;
    virtual const char* name() const       = 0;
    virtual ~IService() = default;
};
