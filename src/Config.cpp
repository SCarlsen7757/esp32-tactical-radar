#include "Config.h"
#include <LittleFS.h>
#include <ArduinoJson.h>

Config appConfig;

bool Config::load() {
    // Note: on ESP32-S3 Arduino core v2+ LittleFS is built-in.
    // If the lorol/LittleFS_esp32 lib conflicts, remove it from platformio.ini lib_deps.
    if (!LittleFS.begin(false)) {
        Serial.println("[Config] LittleFS mount failed — create /config.json from config.json.example");
        return false;
    }

    File file = LittleFS.open("/config.json", "r");
    if (!file) {
        Serial.println("[Config] /config.json not found");
        LittleFS.end();
        return false;
    }

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, file);
    file.close();
    LittleFS.end();

    if (err) {
        Serial.printf("[Config] JSON parse error: %s\n", err.c_str());
        return false;
    }

    strlcpy(wifiSsid,       doc["wifi_ssid"]       | "", sizeof(wifiSsid));
    strlcpy(wifiPassword,   doc["wifi_password"]    | "", sizeof(wifiPassword));
    locationLat           = doc["location_lat"]     | 0.0f;
    locationLon           = doc["location_lon"]     | 0.0f;
    strlcpy(apiKeyN2yo,    doc["api_key_n2yo"]      | "", sizeof(apiKeyN2yo));
    strlcpy(aishubUsername,doc["aishub_username"]   | "", sizeof(aishubUsername));

    Serial.printf("[Config] Loaded — SSID: %s  Lat: %.4f  Lon: %.4f\n",
                  wifiSsid, locationLat, locationLon);
    return true;
}
