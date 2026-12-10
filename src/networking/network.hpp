#pragma once

#include "remote_store.hpp"
#include "hash_table.hpp"

namespace datarecall::net {

class Credentials {
public:
    std::string certificate;
    std::string key;
    std::string trust;
};

class ScopeConfig {
public:
    std::string id;
    std::filesystem::path directory;
    std::vector<std::filesystem::path> known;
};

class AgentConfig {
public:
    std::string id;
    int port = 0;
    Credentials tls;
    std::string coordinatorPin;
    std::filesystem::path ledger;
    std::vector<ScopeConfig> scopes;
    unsigned scanSeconds = 0;
};

class Enrollment {
public:
    std::string id;
    int port = 0;
    std::string pin;
    std::vector<std::string> scopes;
};

class CoordinatorConfig {
public:
    Credentials tls;
    std::filesystem::path database;
    std::string referenceId;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    unsigned threshold = 0;
    std::vector<Enrollment> agents;
};

AgentConfig loadAgentConfig(const std::filesystem::path& file);
CoordinatorConfig loadCoordinatorConfig(const std::filesystem::path& file);
void serve(const AgentConfig& config, const CancelCheck& cancelled = {});

class Coordinator {
public:
    explicit Coordinator(CoordinatorConfig config);
    std::vector<std::pair<std::string, std::string>> status(const CancelCheck& cancelled = {}) const;
    std::vector<RemoteCheck> verify(const CancelCheck& cancelled = {}, std::string_view runId = {}) const;

private:
    CoordinatorConfig config_;
};

bool reliableHttpDeadline() noexcept;

int runNetwork(bool agent, const std::vector<std::filesystem::path>& args);

}  // namespace datarecall::net
