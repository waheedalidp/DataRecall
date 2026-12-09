#include "observation_history.hpp"
#include "hash_table.hpp"

#include <openssl/rand.h>

#include <algorithm>
#include <array>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace datarecall {
namespace {
namespace fs = std::filesystem;

constexpr std::int64_t lastEpochMs = 253402300799999LL;

bool hexString(std::string_view text, std::size_t length)
{
    return text.size() == length && std::all_of(text.begin(), text.end(), [](char value) {
        return (value >= '0' && value <= '9') || (value >= 'a' && value <= 'f');
    });
}

bool textFits(std::string_view text, std::size_t size)
{
    return text.size() <= size && text.find('\0') == std::string_view::npos;
}

std::int64_t epochMs(std::chrono::system_clock::time_point value)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(value.time_since_epoch()).count();
}

std::string configurationKey(const fs::path& root)
{
    std::error_code error;
    if (root.empty() || std::find(root.begin(), root.end(), fs::path("..")) != root.end()) {
        return "unresolved:" + root.generic_u8string();
    }
    auto path = fs::absolute(root, error);
    if (error) {
        return "unresolved:" + root.generic_u8string();
    }
    path = path.lexically_normal();
    while (path.has_relative_path() && path.filename().empty()) {
        path = path.parent_path();
    }
#ifdef _WIN32
    const auto& original = path.native();
    if (original.size() <= static_cast<std::size_t>(std::numeric_limits<int>::max())) {
        const auto count = static_cast<int>(original.size());
        const auto length = LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE,
                                          original.data(), count, nullptr, 0, nullptr, nullptr, 0);
        if (length > 0) {
            std::wstring folded(static_cast<std::size_t>(length), L'\0');
            if (LCMapStringEx(LOCALE_NAME_INVARIANT, LCMAP_LOWERCASE, original.data(), count,
                              folded.data(), length, nullptr, nullptr, 0) == length) {
                path = fs::path(folded);
            }
        }
    }
#endif
    return "local:" + path.generic_u8string();
}

bool completeAbsence(const Observation& value)
{
    return value.state == VerificationState::verifiedAbsent && value.checked &&
           !value.interrupted && !value.identityAmbiguous && value.identity &&
           value.exact.empty() && value.visual.empty() && value.gaps.empty();
}

bool samePolicy(const Observation& a, const Observation& b)
{
    return a.sha256 == b.sha256 && a.configuration == b.configuration &&
           a.policy == b.policy && a.algorithm == b.algorithm &&
           a.threshold == b.threshold && a.perceptual == b.perceptual;
}

EventAssessment assess(const std::vector<Observation>& records, const Observation& current,
                       const dsa::DoublyLinkedList* past)
{
    EventAssessment event;
    if (current.exact.empty() && current.visual.empty()) {
        event.explanation = "This observation contains no matching candidate.";
        return event;
    }
    if (!current.identity || current.identityAmbiguous) {
        event.explanation = "The current storage scope identity is unavailable or ambiguous.";
        return event;
    }

    bool priorVisual = false;
    if (past) {
        for (const auto& position : past->backward()) {
            const auto& earlier = records[static_cast<std::size_t>(std::stoull(position))];
            if (!samePolicy(earlier, current) || earlier.identityAmbiguous ||
                (earlier.identity && !(*earlier.identity == *current.identity)) ||
                earlier.completedMs >= current.startedMs) {
                event.explanation = "Earlier evidence has an incompatible reference, policy, scope identity, or time.";
                return event;
            }
            if (!earlier.identity && !earlier.exact.empty()) {
                event.explanation = "An earlier exact match could not be tied to a stable scope identity.";
                return event;
            }
            if (!earlier.exact.empty()) {
                if (!current.exact.empty()) {
                    event.type = HistoryEvent::stillPresent;
                    event.explanation = "An earlier exact match was observed without a later verified absence.";
                } else {
                    event.explanation = "A visual candidate follows an exact observation without a new absence baseline.";
                }
                return event;
            }
            if (completeAbsence(earlier)) {
                if (current.exact.empty() && priorVisual) {
                    event.explanation = "A visual candidate was already observed after this absence baseline.";
                    return event;
                }
                event.type = current.exact.empty() ? HistoryEvent::possibleVisualReappearance
                                                   : HistoryEvent::confirmedReappearance;
                event.absenceId = earlier.id;
                event.intervalStartMs = earlier.startedMs;
                event.intervalEndMs = current.completedMs;
                event.explanation = current.exact.empty()
                    ? "A possible visual match follows a comparable verified absence and requires review."
                    : "Exact content was observed after comparable verified absence within this scope.";
                if (event.evidenceGap) {
                    event.explanation += " Intervening incomplete observations do not narrow this interval.";
                }
                return event;
            }
            event.evidenceGap = true;
            priorVisual = priorVisual || !earlier.visual.empty();
        }
    }
    if (!current.exact.empty()) {
        event.type = HistoryEvent::firstDiscovery;
        event.explanation = "An exact match was observed without a comparable verified absence baseline.";
    } else {
        event.explanation = "A visual candidate is available without a comparable verified absence baseline.";
    }
    return event;
}

}  // namespace

std::string observationDigest(const std::string& bytes)
{
    std::istringstream input(bytes, std::ios::binary);
    const auto digest = Sha256::hash(input);
    if (!digest.fingerprint) {
        throw std::runtime_error("Could not calculate the history SHA-256 checksum");
    }
    return *digest.fingerprint;
}

std::string newObservationId()
{
    std::array<unsigned char, 16> bytes{};
    if (RAND_bytes(bytes.data(), static_cast<int>(bytes.size())) != 1) {
        throw std::runtime_error("Could not generate a local observation ID");
    }
    constexpr char hex[] = "0123456789abcdef";
    std::string output;
    output.reserve(32);
    for (const auto byte : bytes) {
        output += hex[byte >> 4];
        output += hex[byte & 15];
    }
    return output;
}

void Observation::validate() const
{
    const auto name = std::string_view(configuration).substr(std::min(configuration.size(), std::size_t{6}));
    const bool absolute = !name.empty() && (name.front() == '/' ||
        (name.size() >= 3 && name[1] == ':' && name[2] == '/' &&
         ((name.front() >= 'a' && name.front() <= 'z') || (name.front() >= 'A' && name.front() <= 'Z'))));
    const bool localScope = configuration.rfind("local:", 0) == 0 && absolute;
    if (!hexString(id, 32) || !hexString(referenceId, 32) || !hexString(sha256, 64) ||
        !textFits(configuration, 4096) || (!localScope && configuration.rfind("unresolved:", 0) != 0) ||
        (identity && !localScope) ||
        scopeId != observationDigest(configuration) ||
        startedMs < 0 || completedMs < startedMs || completedMs > lastEpochMs ||
        (policy != VerificationPolicy::exactOnly && policy != VerificationPolicy::exactAndVisual) ||
        (state != VerificationState::verifiedAbsent && state != VerificationState::remaining &&
         state != VerificationState::unknown) ||
        exact.size() > 256 || visual.size() > 256 || gaps.size() > 256 ||
        (identity && (identity->object == 0 || (identity->birth &&
            (identity->birth->nanoseconds < 0 || identity->birth->nanoseconds >= 1000000000)))) ||
        (!checked && (identity || !exact.empty() || !visual.empty())) ||
        ((state == VerificationState::remaining) != !exact.empty())) {
        throw std::invalid_argument("Invalid observation record");
    }
    if (policy == VerificationPolicy::exactOnly) {
        if (threshold || !algorithm.empty() || perceptual || !visual.empty()) {
            throw std::invalid_argument("Unexpected visual fields in exact observation");
        }
    } else if (!threshold || *threshold > 64 || !textFits(algorithm, 64) ||
               (perceptual && algorithm.empty()) || (!perceptual && !visual.empty())) {
        throw std::invalid_argument("Invalid visual observation policy");
    }
    if (state == VerificationState::verifiedAbsent && (!completeAbsence(*this) ||
        (policy == VerificationPolicy::exactAndVisual && !perceptual))) {
        throw std::invalid_argument("An absence observation has incomplete evidence");
    }
    for (const auto& match : exact) {
        if (match.path.empty() || !textFits(match.path, 4096) || match.distance) {
            throw std::invalid_argument("Invalid exact match evidence");
        }
    }
    for (const auto& match : visual) {
        if (match.path.empty() || !textFits(match.path, 4096) ||
            !match.distance || *match.distance > *threshold) {
            throw std::invalid_argument("Invalid visual match evidence");
        }
    }
    for (const auto& gap : gaps) {
        if (!textFits(gap.path, 4096) || gap.reason.empty() || !textFits(gap.reason, 1024)) {
            throw std::invalid_argument("Invalid observation coverage issue");
        }
    }
}

std::vector<Observation> makeObservations(const ReferenceRecord& reference,
                                          const VerificationReport& report, unsigned threshold)
{
    reference.validate();
    std::vector<Observation> observations;
    for (const auto& scope : report.scopes) {
        const auto& evidence = scope.evidence;
        Observation record;
        record.id = newObservationId();
        record.referenceId = reference.id;
        record.sha256 = reference.sha256;
        record.configuration = configurationKey(evidence.root);
        record.scopeId = observationDigest(record.configuration);
        record.identity = evidence.directoryIdentity;
        record.identityAmbiguous = evidence.identityAmbiguous;
        record.policy = scope.policy;
        if (scope.policy == VerificationPolicy::exactAndVisual) {
            record.threshold = threshold;
            record.algorithm = reference.perceptualAlgorithm;
            record.perceptual = reference.perceptual;
        }
        record.checked = evidence.checked;
        record.interrupted = evidence.interrupted;
        record.startedMs = epochMs(evidence.startedAt.value_or(report.completedAt));
        record.completedMs = epochMs(evidence.completedAt.value_or(report.completedAt));
        record.state = scope.state;
        for (const auto& match : evidence.matches) {
            auto& list = match.kind == MatchKind::exactMatch ? record.exact : record.visual;
            list.push_back({match.path.generic_u8string(), match.knownLocation, match.distance});
        }
        for (const auto& issue : evidence.issues) {
            record.gaps.push_back({issue.path.generic_u8string(), issue.message});
        }
        if (record.state == VerificationState::verifiedAbsent &&
            (!record.identity || record.identityAmbiguous)) {
            record.state = VerificationState::unknown;
            record.gaps.push_back({{}, "A stable directory identity could not be established for the timeline."});
        }
        observations.push_back(std::move(record));
    }
    return observations;
}

std::string_view historyEventName(HistoryEvent event) noexcept
{
    switch (event) {
    case HistoryEvent::confirmedReappearance: return "CONFIRMED_REAPPEARANCE";
    case HistoryEvent::possibleVisualReappearance: return "POSSIBLE_VISUAL_REAPPEARANCE";
    case HistoryEvent::firstDiscovery: return "FIRST_DISCOVERY";
    case HistoryEvent::stillPresent: return "STILL_PRESENT";
    case HistoryEvent::insufficientEvidence: return "INSUFFICIENT_EVIDENCE";
    }
    return "INSUFFICIENT_EVIDENCE";
}

void validateAppend(const std::vector<Observation>& previous, const std::vector<Observation>& added)
{
    constexpr std::size_t limit = 4096;
    if (previous.size() > limit || added.size() > limit - previous.size()) {
        throw std::invalid_argument("History observation limit reached");
    }
    dsa::HashTable ids;
    std::int64_t completed = 0;
    for (const auto* group : {&previous, &added}) {
        for (const auto& record : *group) {
            record.validate();
            if (!ids.insert(record.id, "seen")) {
                throw std::invalid_argument("Duplicate observation ID");
            }
            if (record.startedMs < completed) {
                throw std::invalid_argument("History time moved backwards or observations overlap");
            }
            completed = record.completedMs;
        }
    }
}

std::vector<EventAssessment> assessTimeline(const std::vector<Observation>& timeline)
{
    validateAppend({}, timeline);
    dsa::HashTable timelines;
    std::vector<EventAssessment> results;
    results.reserve(timeline.size());
    for (std::size_t index = 0; index < timeline.size(); ++index) {
        const auto& value = timeline[index];
        const auto key = value.referenceId + value.scopeId;
        results.push_back(assess(timeline, value, timelines.search(key)));
        timelines.insert(key, std::to_string(index));
    }
    return results;
}

}  // namespace datarecall
