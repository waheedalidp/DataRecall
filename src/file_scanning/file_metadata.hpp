#pragma once

#include <cstdint>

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

}  // namespace datarecall
