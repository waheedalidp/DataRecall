#pragma once

#include <filesystem>
#include <vector>

namespace datarecall {

int runDatabase(const std::vector<std::filesystem::path>& arguments);

}  // namespace datarecall
