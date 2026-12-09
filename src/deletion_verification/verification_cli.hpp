#pragma once

#include "copy_search.hpp"

#include <filesystem>
#include <vector>

namespace datarecall {

class VerificationArguments {
public:
    std::vector<std::filesystem::path> roots;
    std::vector<std::filesystem::path> known;
    std::optional<std::filesystem::path> history;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    unsigned threshold = 8;
};

std::optional<VerificationArguments> parseVerificationArguments(
    const std::vector<std::filesystem::path>& arguments, bool requireHistory = false);

int runRegister(const std::vector<std::filesystem::path>& arguments);
int runVerify(const std::vector<std::filesystem::path>& arguments);

}  // namespace datarecall
