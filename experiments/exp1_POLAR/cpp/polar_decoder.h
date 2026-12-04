#pragma once

#include "polar_core.h"

#include <cstdint>
#include <vector>

// Decodes a POLR v5 stream into a 0/1 bit array.
BitArray decode_polar_stream(const std::vector<uint8_t>& stream);
