#pragma once

#include <cstdint>
#include <optional>

namespace datarecall {

class FileTimestamp {
public:
    // Seconds since Unix epoch, plus a fraction in [0, 1 billion).
    std::int64_t seconds = 0;
    std::int32_t nanoseconds = 0;

    bool operator==(const FileTimestamp& other) const noexcept
    {
        return seconds == other.seconds && nanoseconds == other.nanoseconds;
    }
};

class DirectoryIdentity {
public:
    std::uint64_t device = 0;
    std::uint64_t object = 0;
    std::optional<FileTimestamp> birth;

    bool operator==(const DirectoryIdentity& other) const noexcept
    {
        return device == other.device && object == other.object && birth == other.birth;
    }
};

}  // namespace datarecall
