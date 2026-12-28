#pragma once

#include <cstdint>

namespace r2mote::hal {

// Mounts LittleFS partition ("spiffs") at "/lfs", formatting automatically on first blank boot.
bool initLittleFs(uint32_t* out_total_bytes = nullptr, uint32_t* out_used_bytes = nullptr);

bool queryLittleFsUsage(uint32_t* out_total_bytes, uint32_t* out_used_bytes);

}  // namespace r2mote::hal
