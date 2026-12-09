#pragma once

#include <filesystem>
#include <vector>

namespace datarecall {

int runRegister(const std::vector<std::filesystem::path>& arguments);
int runVerify(const std::vector<std::filesystem::path>& arguments);

}  // namespace datarecall
