#pragma once

#include "sha256.hpp"

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <optional>
#include <string>

namespace datarecall {

class ReferenceRecord {
public:
    std::string id;
    std::optional<std::string> displayName;
    std::string sha256;
    std::optional<std::uint64_t> perceptual;
    std::string perceptualAlgorithm;
    bool visualRequested = false;
    std::uint64_t size = 0;
    std::int64_t capturedAtMs = 0;
    std::string provenance;
    std::optional<std::string> originalLocation;
    std::string limitation;

    bool visualCaptured() const noexcept { return perceptual.has_value(); }
    void validate() const;
};

class RegistrationOptions {
public:
    std::optional<std::string> displayName;
    bool visual = false;
    bool rememberPath = false;
};

class RegistrationResult {
public:
    std::optional<ReferenceRecord> record;
    std::string error;
    bool interrupted = false;
};

RegistrationResult registerReference(const std::filesystem::path& source,
                                     const RegistrationOptions& options,
                                     const CancelCheck& cancelled = {});
ReferenceRecord readReferenceRecord(std::istream& input);
ReferenceRecord loadReferenceRecord(const std::filesystem::path& path);
void saveReferenceRecord(const std::filesystem::path& path, const ReferenceRecord& record);

}  // namespace datarecall
