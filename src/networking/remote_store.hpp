#pragma once

#include "protocol.hpp"

namespace datarecall::net {

class RemoteCheck {
public:
    std::string requestId;
    std::string agentId;
    std::string peerPin;
    std::string scope;
    std::string referenceId;
    std::string sha256;
    std::int64_t sentMs = 0;
    std::int64_t receivedMs = 0;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    unsigned threshold = 0;
    std::optional<Observation> observation;
    std::string failure;
    EventAssessment assessment;

    VerificationState state() const noexcept;
    std::string stableScopeId() const;
    void validate() const;
};

class RemoteStore {
public:
    explicit RemoteStore(std::filesystem::path file);
    void migrate() const;
    void enableReports() const;
    // Uses a durable ledger so accepted requests cannot be replayed after restart.
    bool reserve(std::string_view requestId, std::int64_t sent, std::int64_t now) const;
    void append(std::vector<RemoteCheck>& reports, std::string_view runId = {}) const;
    std::vector<RemoteCheck> report(std::string_view runId) const;
    std::optional<std::string> latestReportId() const;
    std::vector<RemoteCheck> history(std::size_t limit = 50, std::size_t offset = 0) const;

private:
    std::filesystem::path file_;
};

}  // namespace datarecall::net
