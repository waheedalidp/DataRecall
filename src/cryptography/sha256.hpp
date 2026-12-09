#pragma once

#include <cstdint>
#include <functional>
#include <iosfwd>
#include <optional>
#include <string>

namespace datarecall {

using CancelCheck = std::function<bool()>;

class Sha256Result {
public:
    std::optional<std::string> fingerprint;
    std::uintmax_t bytesRead = 0;
    std::string error;
    bool interrupted = false;
};

class Sha256 {
public:
    static Sha256Result hash(std::istream& input, const CancelCheck& cancelled = {});
};

}  // namespace datarecall
