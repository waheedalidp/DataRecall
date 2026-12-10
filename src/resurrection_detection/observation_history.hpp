#pragma once

#include "deletion_verifier.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace datarecall {

class ObservedLocation {
public:
    std::string path;
    bool known = false;
    std::optional<unsigned> distance;
};

class CoverageGap {
public:
    std::string path;
    std::string reason;
};

class Observation {
public:
    std::string id;
    std::string referenceId;
    std::string sha256;
    std::string scopeId;
    std::string configuration;
    std::optional<DirectoryIdentity> identity;
    bool identityAmbiguous = false;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    std::string algorithm;
    std::optional<std::uint64_t> perceptual;
    std::optional<unsigned> threshold;
    std::int64_t startedMs = 0;
    std::int64_t completedMs = 0;
    VerificationState state = VerificationState::unknown;
    bool checked = false;
    bool interrupted = false;
    std::vector<ObservedLocation> exact;
    std::vector<ObservedLocation> visual;
    std::vector<CoverageGap> gaps;

    void validate() const;
};

std::string observationDigest(const std::string& bytes);
std::string newObservationId();
std::vector<Observation> makeObservations(const ReferenceRecord& reference,
                                          const VerificationReport& report, unsigned threshold);

enum class HistoryEvent {
    confirmedReappearance,
    possibleVisualReappearance,
    firstDiscovery,
    stillPresent,
    insufficientEvidence
};

class EventAssessment {
public:
    HistoryEvent type = HistoryEvent::insufficientEvidence;
    std::string explanation;
    std::optional<std::string> absenceId;
    std::optional<std::int64_t> intervalStartMs;
    std::optional<std::int64_t> intervalEndMs;
    bool evidenceGap = false;
};

std::string_view historyEventName(HistoryEvent event) noexcept;
// The callback yields earlier observations for the same reference and scope, newest first.
EventAssessment assessObservation(const Observation& current,
                                  const std::function<const Observation*()>& nextEarlier);
std::vector<EventAssessment> assessTimeline(const std::vector<Observation>& timeline);
void validateAppend(const std::vector<Observation>& previous, const std::vector<Observation>& added);

// Implementations must validate and append a whole batch while holding their writer transaction.
class ObservationStore {
public:
    virtual ~ObservationStore() = default;
    virtual std::vector<Observation> load() const = 0;
    virtual std::vector<EventAssessment> append(const std::vector<Observation>& added) const = 0;
};

class LocalObservationStore : public ObservationStore {
public:
    explicit LocalObservationStore(std::filesystem::path file);
    std::vector<Observation> load() const override;
    std::vector<EventAssessment> append(const std::vector<Observation>& added) const override;

private:
    std::filesystem::path file_;
};

}  // namespace datarecall
