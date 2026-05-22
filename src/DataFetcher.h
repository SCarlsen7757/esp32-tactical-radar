#pragma once

#include "IRadarMode.h"
#include "display_config.h"

// Descriptor for a single scheduled HTTP fetch.
struct FetchDescriptor {
    char          url[256];       // full URL including query parameters
    unsigned long intervalMs;     // polling interval
    IRadarMode*   target;         // mode that receives onDataReady()
    unsigned long _lastFetchMs;   // internal — tracks last successful fetch time
};

// Runs on Core 0 as a FreeRTOS task.
// Polls each registered URL on its schedule and delivers parsed JSON to the
// target mode via onDataReady(). Never blocks Core 1.
class DataFetcher {
public:
    // Register a URL to poll. Call before begin().
    void addFetch(const char* url, unsigned long intervalMs, IRadarMode* target);

    // Spawn the Core 0 FreeRTOS task. Call once in setup().
    void begin();

private:
    FetchDescriptor _descriptors[MAX_FETCHERS];
    int             _count = 0;

    static void _taskEntry(void* param);
    void        _fetchLoop();
    void        _doFetch(FetchDescriptor& desc);
};
