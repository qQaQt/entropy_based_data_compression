#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

using BitArray = std::vector<uint8_t>;
constexpr size_t kPolarBlockSize = 64;

// Forward and inverse polar transforms. Both use the Kronecker structure of
// the Arikan matrix and do not materialize the full generator matrix.
BitArray polar_transform(const BitArray& source_block);
BitArray inverse_polar_transform(const BitArray& polar_block);

double binary_entropy(double probability_one);

// Exact SC probability for a binary memoryless Bernoulli source.
// `index` is zero-based; `prefix` contains exactly U[0..index-1].
double polar_source_conditional_probability_one(
    size_t block_length,
    size_t index,
    const BitArray& prefix,
    double source_probability);

// Arithmetic coder shared by the stream encoder and decoder.
class BinaryArithmeticEncoder {
public:
    void encode(uint8_t bit, double probability_one);
    std::vector<uint8_t> finish();

private:
    void write_bit(uint8_t bit);
    void write_bit_with_pending(uint8_t bit);
    void renormalize();

    uint64_t low_ = 0;
    uint64_t high_ = 0xffffffffULL;
    size_t pending_bits_ = 0;
    size_t bit_count_ = 0;
    bool has_symbols_ = false;
    bool finished_ = false;
    std::vector<uint8_t> bytes_;
};

class BinaryArithmeticDecoder {
public:
    BinaryArithmeticDecoder(
        const std::vector<uint8_t>& bytes,
        size_t offset,
        size_t length);

    uint8_t decode(double probability_one);

private:
    uint8_t read_bit();
    void renormalize();

    const std::vector<uint8_t>& bytes_;
    size_t offset_;
    size_t length_;
    size_t bit_position_ = 0;
    uint64_t low_ = 0;
    uint64_t high_ = 0xffffffffULL;
    uint64_t code_ = 0;
};
