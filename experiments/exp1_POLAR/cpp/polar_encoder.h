#pragma once

#include "polar_core.h"

#include <cstdint>
#include <vector>

// Encodes a 0/1 bit array using 64-bit polar blocks and SC-probability
// arithmetic coding. Any final block shorter than 64 bits is packed raw.
// The POLR v5 header stores the source probability, source bit count, and
// arithmetic payload size.
std::vector<uint8_t> encode_polar_stream(
    const BitArray& input_bits,
    double source_probability);
