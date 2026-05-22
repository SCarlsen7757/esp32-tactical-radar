#include "ModeController.h"
#include <Arduino.h>

void ModeController::addMode(IRadarMode* mode) {
    if (_count >= MAX_MODES) {
        Serial.println("[ModeCtrl] Max modes reached — addMode() ignored");
        return;
    }
    _modes[_count++] = mode;
}

void ModeController::begin() {
    if (_count == 0) return;
    // Start on the first available mode
    for (int i = 0; i < _count; i++) {
        if (_modes[i]->isAvailable()) {
            _activeIdx = i;
            _modes[_activeIdx]->setActive(true);
            _modes[_activeIdx]->begin();
            Serial.printf("[ModeCtrl] Active: %s\n", _modes[_activeIdx]->name());
            return;
        }
    }
    Serial.println("[ModeCtrl] No available modes!");
}

void ModeController::switchToNext() {
    if (_count == 0) return;
    // Walk forward until we find an available mode (skip unavailable ones)
    for (int i = 1; i <= _count; i++) {
        int candidate = (_activeIdx + i) % _count;
        if (_modes[candidate]->isAvailable()) {
            _modes[_activeIdx]->setActive(false);
            _modes[_activeIdx]->end();
            _activeIdx = candidate;
            _modes[_activeIdx]->setActive(true);
            _modes[_activeIdx]->begin();
            Serial.printf("[ModeCtrl] Switched to: %s\n", _modes[_activeIdx]->name());
            return;
        }
    }
    // No other available mode — stay on current
    Serial.println("[ModeCtrl] No other available mode — staying on current");
}

IRadarMode* ModeController::active() {
    if (_count == 0) return nullptr;
    return _modes[_activeIdx];
}
