#pragma once

#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace verification_test {

class Fixture {
public:
    explicit Fixture(std::string_view prefix)
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        root = std::filesystem::current_path() / (std::string(prefix) + "-" + std::to_string(nonce));
        if (!std::filesystem::create_directory(root)) {
            throw std::runtime_error("Could not create a unique verification fixture");
        }
    }

    ~Fixture()
    {
        std::error_code ignored;
        std::filesystem::remove_all(root, ignored);
    }

    Fixture(const Fixture&) = delete;
    Fixture& operator=(const Fixture&) = delete;

    std::filesystem::path root;
};

inline void write(const std::filesystem::path& path, std::string_view bytes)
{
    std::ofstream output(path, std::ios::binary);
    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    output.close();
    if (!output) {
        throw std::runtime_error("Could not create synthetic input");
    }
}

}  // namespace verification_test
