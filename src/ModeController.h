#pragma once

#include "IRadarMode.h"
#include "display_config.h"

// Owns the list of registered modes and tracks the currently active one.
// Callers switch modes via switchToNext() only — modes are unaware of what
// triggered the switch (button, timer, REST call, etc.).
class ModeController {
public:
    void addMode(IRadarMode* mode);

    // Calls begin() on the first registered mode.
    void begin();

    // Advances to the next mode (wraps around) and calls begin() on it.
    void switchToNext();

    // Returns the currently active mode, or nullptr if no modes are registered.
    IRadarMode* active();

private:
    IRadarMode* _modes[MAX_MODES];
    int         _count     = 0;
    int         _activeIdx = 0;
};
