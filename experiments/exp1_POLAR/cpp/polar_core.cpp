#include "polar_core.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace {
constexpr uint64_t kArithmeticTotal = uint64_t{1} << 20;
constexpr uint64_t kArithmeticTop = 0xffffffffULL;
constexpr uint64_t kArithmeticHalf = 0x80000000ULL;
constexpr uint64_t kArithmeticQuarter = 0x40000000ULL;
constexpr uint64_t kArithmeticThreeQuarters = 0xc0000000ULL;
constexpr double kCertainLlr = 1e6;

size_t reverse_bits(size_t value, size_t width) {
    size_t result = 0;
    for (size_t i = 0; i < width; ++i) {
        result = (result << 1) | (value & 1U);
        value >>= 1;
    }
    return result;
}

void validate_polar_block(const BitArray& block) {
    if (block.empty() || (block.size() & (block.size() - 1)) != 0)
        throw std::invalid_argument("Polar block length must be a nonzero power of two");
    for (uint8_t bit : block) {
        if (bit > 1)
            throw std::invalid_argument("Polar block must contain only 0 and 1");
    }
}

void apply_polar_kernel(BitArray& values) {
    const size_t length = values.size();
    for (size_t span = 1; span < length; span *= 2) {
        const size_t group_size = span * 2;
        for (size_t group = 0; group < length; group += group_size) {
            for (size_t offset = 0; offset < span; ++offset)
                values[group + offset] ^= values[group + span + offset];
        }
    }
}

uint64_t zero_frequency(double probability_one) {
    if (!std::isfinite(probability_one) || probability_one < 0.0 || probability_one > 1.0)
        throw std::invalid_argument("Arithmetic model probability must be in [0, 1]");

    uint64_t frequency_one = static_cast<uint64_t>(
        std::llround(probability_one * static_cast<double>(kArithmeticTotal)));
    frequency_one = std::max<uint64_t>(
        1, std::min<uint64_t>(kArithmeticTotal - 1, frequency_one));
    return kArithmeticTotal - frequency_one;
}

double log_add_exp(double a, double b) {
    const double high = std::max(a, b);
    const double low = std::min(a, b);
    return high + std::log1p(std::exp(low - high));
}

double source_prior_llr(double probability_one) {
    if (probability_one <= 0.0)
        return kCertainLlr;
    if (probability_one >= 1.0)
        return -kCertainLlr;
    return std::log((1.0 - probability_one) / probability_one);
}

double source_llr_recursive(
    size_t block_length,
    size_t index,
    const BitArray& prefix,
    double source_llr) {
    if (block_length == 1)
        return source_llr;

    const size_t used_prefix_length = (index & 1U) ? index - 1 : index;
    if (prefix.size() < index || (used_prefix_length & 1U) != 0)
        throw std::logic_error("Invalid prefix for source SC recursion");

    BitArray odd_prefix;
    BitArray even_prefix;
    BitArray xor_prefix;
    odd_prefix.reserve(used_prefix_length / 2);
    even_prefix.reserve(used_prefix_length / 2);
    xor_prefix.reserve(used_prefix_length / 2);
    for (size_t i = 0; i < used_prefix_length; i += 2) {
        odd_prefix.push_back(prefix[i]);
        even_prefix.push_back(prefix[i + 1]);
        xor_prefix.push_back(prefix[i] ^ prefix[i + 1]);
    }

    const size_t child_index = index / 2;
    const double odd_likelihood = source_llr_recursive(
        block_length / 2, child_index, xor_prefix, source_llr);
    const double even_likelihood = source_llr_recursive(
        block_length / 2, child_index, even_prefix, source_llr);

    if ((index & 1U) == 0) {
        return log_add_exp(0.0, odd_likelihood + even_likelihood)
             - log_add_exp(odd_likelihood, even_likelihood);
    }

    const double sign = prefix[index - 1] ? -1.0 : 1.0;
    return sign * odd_likelihood + even_likelihood;
}
}

BitArray polar_transform(const BitArray& source_block) {
    validate_polar_block(source_block);

    size_t stages = 0;
    for (size_t length = source_block.size(); length > 1; length >>= 1)
        ++stages;

    BitArray transformed(source_block.size());
    for (size_t i = 0; i < transformed.size(); ++i)
        transformed[i] = source_block[reverse_bits(i, stages)];

    apply_polar_kernel(transformed);
    return transformed;
}

BitArray inverse_polar_transform(const BitArray& polar_block) {
    validate_polar_block(polar_block);

    size_t stages = 0;
    for (size_t length = polar_block.size(); length > 1; length >>= 1)
        ++stages;

    BitArray unpermuted = polar_block;
    apply_polar_kernel(unpermuted);

    BitArray source(polar_block.size());
    for (size_t i = 0; i < unpermuted.size(); ++i)
        source[reverse_bits(i, stages)] = unpermuted[i];
    return source;
}

double binary_entropy(double probability_one) {
    if (probability_one <= 0.0 || probability_one >= 1.0)
        return 0.0;
    return -probability_one * std::log2(probability_one)
           - (1.0 - probability_one) * std::log2(1.0 - probability_one);
}

double polar_source_conditional_probability_one(
    size_t block_length,
    size_t index,
    const BitArray& prefix,
    double source_probability) {
    if (!std::isfinite(source_probability) || source_probability < 0.0 || source_probability > 1.0)
        throw std::invalid_argument("Source probability must be finite and in [0, 1]");
    if (block_length == 0 || (block_length & (block_length - 1)) != 0 || index >= block_length)
        throw std::invalid_argument("SC block length must be a power of two and index must be in range");
    if (prefix.size() != index)
        throw std::invalid_argument("SC prefix length must equal the requested index");

    const double llr = source_llr_recursive(
        block_length, index, prefix, source_prior_llr(source_probability));
    if (llr >= 0.0) {
        const double exponent = std::exp(-llr);
        return exponent / (1.0 + exponent);
    }
    return 1.0 / (1.0 + std::exp(llr));
}

void BinaryArithmeticEncoder::write_bit(uint8_t bit) {
    if ((bit_count_ & 7U) == 0)
        bytes_.push_back(0);
    if (bit & 1U)
        bytes_.back() |= static_cast<uint8_t>(1U << (7U - (bit_count_ & 7U)));
    ++bit_count_;
}

void BinaryArithmeticEncoder::write_bit_with_pending(uint8_t bit) {
    write_bit(bit);
    while (pending_bits_ != 0) {
        write_bit(static_cast<uint8_t>(bit ^ 1U));
        --pending_bits_;
    }
}

void BinaryArithmeticEncoder::renormalize() {
    for (;;) {
        if (high_ < kArithmeticHalf) {
            write_bit_with_pending(0);
        } else if (low_ >= kArithmeticHalf) {
            write_bit_with_pending(1);
            low_ -= kArithmeticHalf;
            high_ -= kArithmeticHalf;
        } else if (low_ >= kArithmeticQuarter && high_ < kArithmeticThreeQuarters) {
            ++pending_bits_;
            low_ -= kArithmeticQuarter;
            high_ -= kArithmeticQuarter;
        } else {
            break;
        }

        low_ <<= 1;
        high_ = ((high_ << 1) | 1U) & kArithmeticTop;
    }
}

void BinaryArithmeticEncoder::encode(uint8_t bit, double probability_one) {
    if (finished_)
        throw std::logic_error("Cannot encode after arithmetic coder finalization");
    if (bit > 1)
        throw std::invalid_argument("Arithmetic coder accepts only binary symbols");

    const uint64_t frequency_zero = zero_frequency(probability_one);
    const uint64_t range = high_ - low_ + 1;
    const uint64_t zero_range = (range * frequency_zero) / kArithmeticTotal;
    if (bit == 0)
        high_ = low_ + zero_range - 1;
    else
        low_ += zero_range;

    has_symbols_ = true;
    renormalize();
}

std::vector<uint8_t> BinaryArithmeticEncoder::finish() {
    if (finished_)
        return bytes_;
    finished_ = true;
    if (!has_symbols_)
        return {};

    ++pending_bits_;
    write_bit_with_pending(low_ < kArithmeticQuarter ? 0 : 1);
    return bytes_;
}

BinaryArithmeticDecoder::BinaryArithmeticDecoder(
    const std::vector<uint8_t>& bytes,
    size_t offset,
    size_t length)
    : bytes_(bytes), offset_(offset), length_(length) {
    if (offset_ > bytes_.size() || length_ > bytes_.size() - offset_)
        throw std::invalid_argument("Arithmetic payload lies outside the input stream");
    for (size_t i = 0; i < 32; ++i)
        code_ = (code_ << 1) | read_bit();
}

uint8_t BinaryArithmeticDecoder::read_bit() {
    const size_t byte_position = bit_position_ / 8;
    if (byte_position >= length_) {
        ++bit_position_;
        return 0;
    }

    const uint8_t bit = static_cast<uint8_t>(
        (bytes_[offset_ + byte_position] >> (7U - (bit_position_ & 7U))) & 1U);
    ++bit_position_;
    return bit;
}

void BinaryArithmeticDecoder::renormalize() {
    for (;;) {
        if (high_ < kArithmeticHalf) {
            // The interval is in the lower half; no offset adjustment is needed.
        } else if (low_ >= kArithmeticHalf) {
            low_ -= kArithmeticHalf;
            high_ -= kArithmeticHalf;
            code_ -= kArithmeticHalf;
        } else if (low_ >= kArithmeticQuarter && high_ < kArithmeticThreeQuarters) {
            low_ -= kArithmeticQuarter;
            high_ -= kArithmeticQuarter;
            code_ -= kArithmeticQuarter;
        } else {
            break;
        }

        low_ <<= 1;
        high_ = ((high_ << 1) | 1U) & kArithmeticTop;
        code_ = ((code_ << 1) | read_bit()) & kArithmeticTop;
    }
}

uint8_t BinaryArithmeticDecoder::decode(double probability_one) {
    const uint64_t frequency_zero = zero_frequency(probability_one);
    const uint64_t range = high_ - low_ + 1;
    const uint64_t scaled_value =
        (((code_ - low_ + 1) * kArithmeticTotal) - 1) / range;

    uint8_t bit;
    const uint64_t zero_range = (range * frequency_zero) / kArithmeticTotal;
    if (scaled_value < frequency_zero) {
        bit = 0;
        high_ = low_ + zero_range - 1;
    } else {
        bit = 1;
        low_ += zero_range;
    }

    renormalize();
    return bit;
}
