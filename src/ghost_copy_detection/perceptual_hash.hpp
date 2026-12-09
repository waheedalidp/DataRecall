#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace datarecall {

class PerceptualResult {
public:
    std::optional<std::uint64_t> fingerprint;
    std::string error;
};

class PerceptualHash {
public:
    static constexpr std::size_t maxEncodedBytes = 8 * 1024 * 1024;
    static constexpr unsigned maxDimension = 4096;
    static constexpr unsigned maxPixels = 4 * 1024 * 1024;

    static bool decoderAvailable() noexcept;
    static bool imageCandidate(const std::filesystem::path& path, std::string_view prefix);
    static PerceptualResult fromEncoded(const std::vector<unsigned char>& bytes);
    static PerceptualResult fromGray(const std::vector<unsigned char>& pixels,
                                     unsigned width, unsigned height);
};

}  // namespace datarecall
