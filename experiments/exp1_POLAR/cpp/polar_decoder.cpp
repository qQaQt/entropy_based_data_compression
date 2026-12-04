#include "polar_decoder.h"

#include "polar_core.h"

#include <limits>
#include <stdexcept>

namespace {
constexpr uint8_t kFormatVersion = 5;
constexpr size_t kHeaderSize = 26;
constexpr uint32_t kProbabilityScale = std::numeric_limits<uint32_t>::max();

uint64_t read_little_endian(
    const std::vector<uint8_t>& input,
    size_t offset,
    size_t byte_count) {
    uint64_t value = 0;
    for (size_t i = 0; i < byte_count; ++i)
        value |= static_cast<uint64_t>(input[offset + i]) << (8 * i);
    return value;
}
}

BitArray decode_polar_stream(const std::vector<uint8_t>& stream) {
    if (stream.size() < kHeaderSize)
        throw std::runtime_error("POLR stream is shorter than its header");
    if (stream[0] != 'P' || stream[1] != 'O' || stream[2] != 'L' || stream[3] != 'R')
        throw std::runtime_error("Invalid POLR signature");
    if (stream[4] != kFormatVersion || stream[5] != kPolarBlockSize)
        throw std::runtime_error("Unsupported POLR version or block size");

    const uint32_t probability_q32 = static_cast<uint32_t>(read_little_endian(stream, 6, 4));
    const double source_probability =
        static_cast<double>(probability_q32) / kProbabilityScale;
    const uint64_t source_bit_count_u64 = read_little_endian(stream, 10, 8);
    const uint64_t arithmetic_size_u64 = read_little_endian(stream, 18, 8);
    if (source_bit_count_u64 > std::numeric_limits<size_t>::max() ||
        arithmetic_size_u64 > std::numeric_limits<size_t>::max())
        throw std::length_error("POLR stream is too large for this platform");

    const size_t source_bit_count = static_cast<size_t>(source_bit_count_u64);
    const size_t arithmetic_size = static_cast<size_t>(arithmetic_size_u64);
    const size_t tail_bit_count = source_bit_count % kPolarBlockSize;
    const size_t tail_byte_count = (tail_bit_count + 7) / 8;
    const size_t available_payload = stream.size() - kHeaderSize;
    if (arithmetic_size > available_payload ||
        available_payload - arithmetic_size != tail_byte_count)
        throw std::runtime_error("POLR payload length does not match the header");

    const size_t full_block_count = source_bit_count / kPolarBlockSize;
    if (full_block_count != 0 && arithmetic_size == 0)
        throw std::runtime_error("POLR arithmetic payload is missing");

    const size_t tail_offset = kHeaderSize + arithmetic_size;
    if (tail_bit_count % 8 != 0 && tail_byte_count != 0) {
        const uint8_t padding_mask = static_cast<uint8_t>(
            (1U << (8 - (tail_bit_count % 8))) - 1U);
        if ((stream.back() & padding_mask) != 0)
            throw std::runtime_error("POLR tail has nonzero padding bits");
    }

    BinaryArithmeticDecoder arithmetic_decoder(stream, kHeaderSize, arithmetic_size);
    BitArray decoded;
    decoded.reserve(source_bit_count);

    for (size_t block_index = 0; block_index < full_block_count; ++block_index) {
        BitArray polar_block;
        BitArray prefix;
        polar_block.reserve(kPolarBlockSize);
        prefix.reserve(kPolarBlockSize);

        for (size_t i = 0; i < kPolarBlockSize; ++i) {
            const double probability_one = polar_source_conditional_probability_one(
                kPolarBlockSize, i, prefix, source_probability);
            const uint8_t bit = arithmetic_decoder.decode(probability_one);
            polar_block.push_back(bit);
            prefix.push_back(bit);
        }

        const BitArray source_block = inverse_polar_transform(polar_block);
        decoded.insert(decoded.end(), source_block.begin(), source_block.end());
    }

    for (size_t i = 0; i < tail_bit_count; ++i) {
        const uint8_t byte = stream[tail_offset + i / 8];
        decoded.push_back(static_cast<uint8_t>((byte >> (7 - (i % 8))) & 1U));
    }
    return decoded;
}
