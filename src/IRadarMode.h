#pragma once

#include <ArduinoJson.h>

// Forward declaration — modes never access the display object directly.
class RenderEngine;

// Every display mode implements this interface.
// Modes are completely unaware of how or why they are switched.
class IRadarMode {
public:
    // Called once when this mode becomes active. Reset state, timers, etc.
    virtual void begin() = 0;

    // Called every loop tick on Core 1. Advance animation state only — no drawing.
    virtual void update(unsigned long nowMs) = 0;

    // Render the current frame into the RenderEngine back-buffer.
    // Must call canvas().fillScreen() at the start to clear the previous frame.
    virtual void draw(RenderEngine& gfx) = 0;

    // Called by DataFetcher (Core 0) when fresh API data arrives.
    // Copy only the required fields into the mode's own fixed-size buffer.
    // Guard the copy with the mode's mutex. Do NOT store the JsonDocument.
    virtual void onDataReady(const JsonDocument& doc) = 0;

    // Human-readable mode name (used for logging).
    virtual const char* name() const = 0;

    // Returns false if this mode requires credentials that are not configured.
    // ModeController will skip unavailable modes when switching.
    virtual bool isAvailable() const { return true; }

    virtual ~IRadarMode() = default;
};
