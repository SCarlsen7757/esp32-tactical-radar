#pragma once

#include <Arduino.h>

// Loaded once at boot from LittleFS /config.json.
// Never hardcode credentials — always read from config.
struct Config {
    char  wifiSsid[64];
    char  wifiPassword[64];
    float locationLat;
    float locationLon;
    char  apiKeyN2yo[64];      // N2YO satellite API key
    char  aishubUsername[64];  // AISHub username (used in URL, no separate secret)

    // Mounts LittleFS and parses /config.json into this struct.
    // Returns true on success. On failure the struct fields hold empty/zero defaults.
    bool load();
};

// Single global config instance — populated in setup() before any mode starts.
extern Config appConfig;
