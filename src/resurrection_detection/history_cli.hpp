#pragma once

#include <filesystem>
#include <string_view>
#include <vector>

namespace datarecall {

int runHistoryCommand(std::string_view command, const std::vector<std::filesystem::path>& arguments);

}  // namespace datarecall
