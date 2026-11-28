#include <array>
#include <cerrno>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
std::runtime_error ioError(const std::filesystem::path& path, const char* operation, int error)
{
    return std::runtime_error(path.string() + ": " + operation + " errno=" +
                              std::to_string(error) + " (" + std::strerror(error) + ")");
}

int readMilliUnits(const std::filesystem::path& path)
{
    const auto name = path.string();
    std::FILE* file = std::fopen(name.c_str(), "rb");
    if (!file) {
        const int error = errno;
        throw ioError(path, "open", error);
    }
    std::unique_ptr<std::FILE, decltype(&std::fclose)> input(file, &std::fclose);

    // IIO processed attributes contain one short, newline-terminated integer.
    std::array<char, 64> data{};
    const auto count = std::fread(data.data(), 1, data.size(), input.get());
    const int error = errno;
    if (std::ferror(input.get())) {
        throw ioError(path, "read", error);
    }
    if (count == data.size()) {
        throw std::runtime_error(path.string() + ": oversized attribute");
    }

    std::string_view value(data.data(), count);
    const auto first = value.find_first_not_of(" \r\n\t");
    if (first == std::string_view::npos) {
        throw std::runtime_error(path.string() + ": empty attribute");
    }
    value = value.substr(first, value.find_last_not_of(" \r\n\t") - first + 1);
    int result{};
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
        throw std::runtime_error(path.string() + ": expected integer milli-units");
    }
    return result;
}
} // namespace

int main()
{
    const char* device = std::getenv("HOME_IIO_DIR");
    if (!device || !*device) {
        std::cerr << "Set HOME_IIO_DIR to the DHT11 IIO device directory\n";
        return 2;
    }
    try {
        const std::filesystem::path directory(device);
        const int temperature = readMilliUnits(directory / "in_temp_input");
        const int humidity = readMilliUnits(directory / "in_humidityrelative_input");
        if (humidity < 0 || humidity > 100000) {
            throw std::runtime_error("in_humidityrelative_input: outside 0..100000");
        }
        std::cout << std::fixed << std::setprecision(3)
                  << "{\"temperature_c\":" << temperature / 1000.0
                  << ",\"humidity_pct\":" << humidity / 1000.0 << "}\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
