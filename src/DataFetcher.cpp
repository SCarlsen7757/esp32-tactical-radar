#include "DataFetcher.h"
#include <Arduino.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

// DataFetcher runs on Core 0. The JsonDocument and HTTPClient are temporary
// heap allocations per-fetch — this is intentional and unavoidable for network I/O.
// All mode data buffers remain in statically allocated fixed-size arrays (no heap growth).

void DataFetcher::addFetch(const char* url, unsigned long intervalMs, IRadarMode* target) {
    if (_count >= MAX_FETCHERS) {
        Serial.println("[DataFetcher] Max fetchers reached");
        return;
    }
    strlcpy(_descriptors[_count].url, url, sizeof(FetchDescriptor::url));
    _descriptors[_count].intervalMs   = intervalMs;
    _descriptors[_count].target       = target;
    _descriptors[_count]._lastFetchMs = 0;  // fetch immediately on first loop
    _count++;
    Serial.printf("[DataFetcher] Registered: %s  interval=%lums\n", url, intervalMs);
}

void DataFetcher::begin() {
    xTaskCreatePinnedToCore(
        _taskEntry,
        "DataFetcher",
    16384,    // 16 KB stack — HTTPClient + ArduinoJson + onDataReady HTTP calls need headroom
        this,
        1,        // priority
        nullptr,
        0         // Core 0
    );
    Serial.println("[DataFetcher] Task started on Core 0");
}

void DataFetcher::_taskEntry(void* param) {
    static_cast<DataFetcher*>(param)->_fetchLoop();
}

void DataFetcher::_fetchLoop() {
    while (true) {
        unsigned long now = millis();
        for (int i = 0; i < _count; i++) {
            FetchDescriptor& d = _descriptors[i];
            if (now - d._lastFetchMs >= d.intervalMs) {
                _doFetch(d);
                // _lastFetchMs is updated inside _doFetch on success only.
            }
        }
        vTaskDelay(pdMS_TO_TICKS(1000));  // check schedule every second
    }
}

void DataFetcher::_doFetch(FetchDescriptor& desc) {
    // Skip fetch if mode is not currently active (saves bandwidth + CPU)
    if (!desc.target->isActive()) return;

    HTTPClient http;
    Serial.printf("[DataFetcher] GET %s\n", desc.url);
    if (!http.begin(desc.url)) {
        Serial.println("[DataFetcher] http.begin() failed");
        return;
    }
    http.setTimeout(10000);
    http.addHeader("Accept", "application/json");
    // Force HTTP/1.0 so the response is not chunked-transfer-encoded.
    // HTTPClient::getStream() does not decode chunked responses; HTTP/1.0 avoids them.
    http.useHTTP10(true);

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[DataFetcher] HTTP %d  url=%s\n", code, desc.url);
        http.end();
        return;
    }

    // Parse JSON directly from the response stream to avoid a large string copy.
    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, http.getStream());
    http.end();

    if (err) {
        Serial.printf("[DataFetcher] JSON error: %s  url=%s\n", err.c_str(), desc.url);
        return;
    }

    desc.target->onDataReady(doc);
    desc._lastFetchMs = millis();  // only mark success here — failed fetches retry next cycle
    Serial.printf("[DataFetcher] Delivered to %s\n", desc.target->name());
}
