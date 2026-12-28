#pragma once

#include "r2mote_nvs.h"

namespace r2mote::hal {

// Initializes ESP-IDF NVS partition ("nvs" @ 0x9000) and loads/validates namespace "r2mote".
bool initAndLoadNvsConfig(R2MoteConfig* out_cfg);

// Atomically persists validated R2MoteConfig to NVS namespace "r2mote" (< 100 ms).
bool saveNvsConfig(const R2MoteConfig& cfg);

// Thread-safe runtime config snapshot accessors.
R2MoteConfig getActiveConfig();
bool updateActiveConfigAndPersist(const R2MoteConfig& cfg);

}  // namespace r2mote::hal
