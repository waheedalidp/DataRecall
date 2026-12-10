#pragma once

#include "observation_history.hpp"
#include "sqlite_connection.hpp"

namespace datarecall {

class DatabasePage {
public:
    std::size_t limit = 100;
    std::size_t offset = 0;
    std::optional<std::string> referenceId;
    std::optional<std::string> scopeId;
    std::optional<std::string> runId = std::nullopt;
    bool newestFirst = false;
};

class VerificationRun {
public:
    std::string id;
    std::string referenceId;
    std::int64_t startedMs = 0;
    std::int64_t completedMs = 0;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    VerificationState state = VerificationState::unknown;
    bool interrupted = false;
};

class DatabaseObservation {
public:
    Observation observation;
    EventAssessment assessment;
    std::string runId;
};

class SQLiteObservationStore : public ObservationStore {
public:
    explicit SQLiteObservationStore(std::filesystem::path file, db::Limits limits = {});

    void initialize() const;
    void saveReference(const ReferenceRecord& reference) const;
    std::optional<ReferenceRecord> reference(std::string_view id) const;
    std::size_t referenceCount() const;
    std::vector<ReferenceRecord> references(std::size_t limit = 100, std::size_t offset = 0,
                                            std::optional<std::string_view> sha256 = {}) const;
    std::optional<std::string> scope(std::string_view id) const;

    std::vector<DatabaseObservation> history(const DatabasePage& page = {}, bool eventsOnly = false) const;
    std::vector<Observation> load() const override;
    std::vector<EventAssessment> append(const std::vector<Observation>& added) const override;
    std::vector<EventAssessment> appendRun(const VerificationRun& run,
                                          const std::vector<Observation>& added) const;
    void backup(const std::filesystem::path& newFile) const;

private:
    std::filesystem::path file_;
    db::Limits limits_;
    std::vector<EventAssessment> appendBatch(const std::optional<VerificationRun>& run,
                                             const std::vector<Observation>& added) const;
};

}  // namespace datarecall
