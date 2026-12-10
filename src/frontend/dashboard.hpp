#pragma once

#include "network.hpp"

namespace datarecall::dashboard {

class Input {
public:
    std::string id;
    std::filesystem::path path;
    bool record = false;
};

class Config {
public:
    std::filesystem::path database;
    int port = 8765;
    std::vector<Input> inputs;
    std::vector<net::ScopeConfig> scopes;
    std::optional<net::CoordinatorConfig> coordinator;
};

Config loadConfig(const std::filesystem::path& path);
int prepareDemo(const std::vector<std::filesystem::path>& args);
int runDashboard(const std::vector<std::filesystem::path>& args);

}  // namespace datarecall::dashboard
