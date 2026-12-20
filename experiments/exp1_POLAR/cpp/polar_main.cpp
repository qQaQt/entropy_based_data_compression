#include "polar_core.h"
#include "polar_decoder.h"
#include "polar_encoder.h"

#include <exception>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <random>
#include <sstream>
#include <stdexcept>
#include <vector>

namespace {
constexpr double kSourceProbability = 0.1;
constexpr size_t kInputSizeBytes = 16'384;
constexpr uint64_t kRandomSeed = 20261209;

struct RunResult {
    size_t input_bits = 0;
    size_t encoded_bytes = 0;
    size_t decoded_bits = 0;
    size_t bit_errors = 0;
    double empirical_probability = 0.0;
    double theoretical_entropy = 0.0;
    double empirical_entropy = 0.0;
    double bits_per_source_bit = 0.0;
};

std::string make_log(const RunResult& result) {
    std::ostringstream output;
    output << std::fixed << std::setprecision(6)
           << "\n============================================================\n"
           << "Source: Bernoulli(p = " << kSourceProbability << ")\n"
           << "============================================================\n"
           << "Original length: " << result.input_bits << " bits\n"
           << "Theoretical entropy: " << result.theoretical_entropy
           << " bits/source bit\n"
           << "Empirical entropy: " << result.empirical_entropy
           << " bits/source bit (observed p = " << result.empirical_probability << ")\n"
           << "Polar block size: " << kPolarBlockSize << " bits\n"
           << "Bits per source bit: " << result.bits_per_source_bit << '\n'
           << "Decoded length: " << result.decoded_bits << " bits\n";

    if (result.bit_errors == 0)
        output << "BIT STREAMS ARE IDENTICAL (" << result.input_bits << " bits)\n";
    else
        output << "BIT STREAMS DIFFER: " << result.bit_errors << " bit errors\n";
    return output.str();
}

void write_results_markdown(const std::filesystem::path& path, const RunResult& result) {
    std::ofstream report(path, std::ios::binary | std::ios::trunc);
    if (!report)
        throw std::runtime_error("Cannot write RESULTS.md: " + path.string());

    report << std::fixed << std::setprecision(6)
           << "# Результаты сжатия Polar\n\n"
           << "Тест выполнен на синтетическом двоичном источнике без памяти "
           << "с вероятностью единицы `p = " << kSourceProbability << "`.\n\n"
           << "Теоретическая энтропия: " << result.theoretical_entropy
           << " бит на исходный бит. Практическая скорость включает заголовок "
           << "POLR и арифметически закодированный payload.\n\n"
           << "| Источник | Длина, бит | Теоретическая энтропия, бит/бит "
           << "| Эмпирическая энтропия, бит/бит | Закодировано, бит/бит "
           << "|\n"
           << "| --- | ---: | ---: | ---: | ---: |\n"
           << "| Bernoulli (`p = " << kSourceProbability << "`) | "
           << result.input_bits << " | " << result.theoretical_entropy << " | "
           << result.empirical_entropy << " | " << result.bits_per_source_bit << " |\n\n"
           << "- Размер потока: " << result.encoded_bytes << " байт "
           << "(включая заголовок).\n"
           << "- Доля единиц в выборке: `p̂ = " << result.empirical_probability << "`.\n"
           << "- Вход сгенерирован генератором `mt19937_64`, seed: `"
           << kRandomSeed << "`.\n"
           << "- Практическая скорость считается как `8 × размер потока / число "
           << "исходных битов`; процент сжатия — `100% − поток/вход`.\n"
           << "- Восстановлено бит: " << result.decoded_bits << ".\n"
           << "- Проверка: "
           << (result.bit_errors == 0 ? "исходный и декодированный массивы совпадают.\n"
                                      : "обнаружены ошибки декодирования.\n");
}
}

int main(int argc, char** argv) {
    try {
        std::mt19937_64 random_engine(kRandomSeed);
        std::bernoulli_distribution source_bit(kSourceProbability);

        BitArray input_bits(kInputSizeBytes * 8);
        size_t input_ones = 0;
        for (uint8_t& bit : input_bits) {
            bit = static_cast<uint8_t>(source_bit(random_engine));
            input_ones += bit;
        }

        const std::vector<uint8_t> encoded =
            encode_polar_stream(input_bits, kSourceProbability);
        const BitArray decoded_bits = decode_polar_stream(encoded);

        if (decoded_bits.size() != input_bits.size())
            throw std::runtime_error("Decoded bit count differs from the input bit count");

        size_t bit_errors = 0;
        for (size_t i = 0; i < input_bits.size(); ++i)
            bit_errors += input_bits[i] != decoded_bits[i];

        RunResult result;
        result.input_bits = input_bits.size();
        result.encoded_bytes = encoded.size();
        result.decoded_bits = decoded_bits.size();
        result.bit_errors = bit_errors;
        result.empirical_probability =
            static_cast<double>(input_ones) / input_bits.size();
        result.theoretical_entropy = binary_entropy(kSourceProbability);
        result.empirical_entropy = binary_entropy(result.empirical_probability);
        result.bits_per_source_bit =
            static_cast<double>(encoded.size()) * 8.0 / input_bits.size();

        const std::filesystem::path executable_path =
            std::filesystem::absolute(argc > 0 ? argv[0] : "polar_main.exe");
        const std::filesystem::path executable_directory = executable_path.parent_path();
        const std::filesystem::path project_directory =
            executable_directory.filename() == "cpp"
                ? executable_directory.parent_path()
                : executable_directory;
        const std::filesystem::path log_path = executable_directory / "POLAR.log";
        const std::filesystem::path results_path = project_directory / "RESULTS.md";

        const std::string log_text = make_log(result);
        std::cout << log_text;

        std::ofstream log_file(log_path, std::ios::binary | std::ios::trunc);
        if (!log_file)
            throw std::runtime_error("Cannot write log file: " + log_path.string());
        log_file << log_text;
        if (!log_file)
            throw std::runtime_error("Failed while writing log file: " + log_path.string());

        write_results_markdown(results_path, result);
        std::cout << "Log file: " << log_path.string() << '\n'
                  << "Markdown results: " << results_path.string() << '\n';
        return bit_errors == 0 ? 0 : 2;
    } catch (const std::exception& error) {
        std::cerr << "ERROR: " << error.what() << '\n';
        return 1;
    }
}
