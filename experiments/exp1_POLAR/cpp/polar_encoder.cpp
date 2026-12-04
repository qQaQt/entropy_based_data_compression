#include "polar_encoder.h"

#include "polar_core.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace {
constexpr uint8_t kFormatVersion = 5;
constexpr uint32_t kProbabilityScale = std::numeric_limits<uint32_t>::max();
constexpr size_t kHeaderSize = 26;

void append_little_endian(std::vector<uint8_t>& output, uint64_t value, size_t byte_count) {
    for (size_t i = 0; i < byte_count; ++i)
        output.push_back(static_cast<uint8_t>((value >> (8 * i)) & 0xffU));
}

void append_packed_tail(std::vector<uint8_t>& output, const BitArray& bits, size_t start) {
    for (size_t i = start; i < bits.size(); i += 8) {
        uint8_t byte = 0;
        const size_t count = std::min<size_t>(8, bits.size() - i);
        for (size_t j = 0; j < count; ++j)
            byte |= static_cast<uint8_t>(bits[i + j] << (7 - j));
        output.push_back(byte);
    }
}
}

std::vector<uint8_t> encode_polar_stream(
    const BitArray& input_bits,
    double source_probability) {
    if (!std::isfinite(source_probability) || source_probability < 0.0 || source_probability > 1.0)
        throw std::invalid_argument("Source probability must be finite and in [0, 1]");
    if (input_bits.size() > std::numeric_limits<uint64_t>::max())
        throw std::length_error("Input is too large for the POLR header");
    for (uint8_t bit : input_bits) {
        if (bit > 1)
            throw std::invalid_argument("Input must contain only 0 and 1");
    }

    const uint32_t probability_q32 = static_cast<uint32_t>(std::llround(
        source_probability * static_cast<double>(kProbabilityScale)));
    const double model_probability = static_cast<double>(probability_q32) / kProbabilityScale;
    const size_t full_block_count = input_bits.size() / kPolarBlockSize;

    BinaryArithmeticEncoder arithmetic_encoder;
    for (size_t block_index = 0; block_index < full_block_count; ++block_index) {
        const size_t block_start = block_index * kPolarBlockSize;
        BitArray source_block(
            input_bits.begin() + block_start,
            input_bits.begin() + block_start + kPolarBlockSize);
        const BitArray polar_block = polar_transform(source_block);

        BitArray prefix;
        prefix.reserve(kPolarBlockSize);
        for (size_t i = 0; i < kPolarBlockSize; ++i) {
            const double probability_one = polar_source_conditional_probability_one(
                kPolarBlockSize, i, prefix, model_probability);
            arithmetic_encoder.encode(polar_block[i], probability_one);
            prefix.push_back(polar_block[i]);
        }
    }

    const std::vector<uint8_t> arithmetic_payload = arithmetic_encoder.finish();
    const size_t tail_start = full_block_count * kPolarBlockSize;
    const size_t tail_bits = input_bits.size() - tail_start;
    const size_t tail_bytes = (tail_bits + 7) / 8;

    std::vector<uint8_t> stream;
    stream.reserve(kHeaderSize + arithmetic_payload.size() + tail_bytes);
    stream.insert(stream.end(), {'P', 'O', 'L', 'R'});
    stream.push_back(kFormatVersion);
    stream.push_back(static_cast<uint8_t>(kPolarBlockSize));
    append_little_endian(stream, probability_q32, 4);
    append_little_endian(stream, static_cast<uint64_t>(input_bits.size()), 8);
    append_little_endian(stream, static_cast<uint64_t>(arithmetic_payload.size()), 8);
    stream.insert(stream.end(), arithmetic_payload.begin(), arithmetic_payload.end());
    append_packed_tail(stream, input_bits, tail_start);
    return stream;
}
