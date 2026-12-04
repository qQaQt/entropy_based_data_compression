#include "polar_core.h"
#include "polar_decoder.h"
#include "polar_encoder.h"

#include <iomanip>
#include <exception>
#include <iostream>
#include <random>
#include <vector>

int main() {
    try {
        constexpr double source_probability = 0.1;
        constexpr size_t input_size_bytes = 1024*16;
        constexpr size_t input_size_bits = input_size_bytes * 8;

        std::mt19937_64 random_engine(std::random_device{}());
        std::bernoulli_distribution source_bit(source_probability);

        BitArray input_bits(input_size_bits);
        size_t one_count = 0;
        for (uint8_t& bit : input_bits) {
            bit = static_cast<uint8_t>(source_bit(random_engine));
            one_count += bit;
        }

        const std::vector<uint8_t> encoded =
            encode_polar_stream(input_bits, source_probability);
        const BitArray decoded_bits = decode_polar_stream(encoded);

        size_t bit_errors = 0;
        for (size_t i = 0; i < input_bits.size(); ++i)
            bit_errors += input_bits[i] != decoded_bits[i];

        const double empirical_probability =
            static_cast<double>(one_count) / input_bits.size();
        const double encoded_ratio = input_bits.empty()
            ? 0.0
            : 100.0 * encoded.size() * 8.0 / input_bits.size();

        std::cout << std::fixed << std::setprecision(6)
                  << "Generated input: " << input_bits.size() << " bits ("
                  << input_size_bytes << " bytes)\n"
                  << "Theoretical entropy: " << binary_entropy(source_probability)
                  << " bits/source bit\n"
                  << "Empirical entropy: " << binary_entropy(empirical_probability)
                  << " bits/source bit (observed p = " << empirical_probability << ")\n"
                  << "Coding method: polar transform + SC arithmetic coding\n"
                  << "Encoded stream: " << encoded.size() << " bytes\n"
                  << "Encoded/input size: " << encoded_ratio << "%\n"
                  << "Decoded output: " << decoded_bits.size() << " bits\n"
                  << "Bit errors after decoding: " << bit_errors << '\n';
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        return 1;
    }
}
