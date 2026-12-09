#include "check.hpp"
#include "synthetic_observation.hpp"

#include <stdexcept>

using datarecall::HistoryEvent;
using datarecall::VerificationState;
using datarecall::assessTimeline;
using history_test::record;

namespace {
bool rejected(const std::vector<datarecall::Observation>& values)
{
    try {
        static_cast<void>(assessTimeline(values));
        return false;
    } catch (const std::invalid_argument&) {
        return true;
    }
}
}  // namespace

int main()
{
    CHECK(assessTimeline({}).empty());
    const auto absent = record(10, VerificationState::verifiedAbsent);
    const auto remaining = record(20, VerificationState::remaining);
    const auto gap = record(15, VerificationState::unknown);
    const auto later = record(30, VerificationState::remaining);
    const auto absentAgain = record(40, VerificationState::verifiedAbsent);
    const auto reappearedAgain = record(50, VerificationState::remaining);
    CHECK(assessTimeline({absent}).front().type == HistoryEvent::insufficientEvidence);
    CHECK(assessTimeline({remaining}).front().type == HistoryEvent::firstDiscovery);
    CHECK(assessTimeline({gap, remaining}).back().type == HistoryEvent::firstDiscovery);

    auto events = assessTimeline({absent, remaining, later, absentAgain, reappearedAgain});
    CHECK(events[1].type == HistoryEvent::confirmedReappearance && events[1].absenceId == absent.id);
    CHECK(events[2].type == HistoryEvent::stillPresent);
    CHECK(events[4].type == HistoryEvent::confirmedReappearance && events[4].absenceId == absentAgain.id);
    auto missingIdentity = gap;
    missingIdentity.identity.reset();
    missingIdentity.interrupted = true;
    auto incompleteExact = remaining;
    incompleteExact.interrupted = true;
    incompleteExact.gaps.push_back({{}, "Synthetic skipped subtree"});
    const auto bridged = assessTimeline({absent, missingIdentity, incompleteExact}).back();
    CHECK(bridged.type == HistoryEvent::confirmedReappearance && bridged.evidenceGap);
    CHECK(bridged.intervalStartMs == absent.startedMs && bridged.intervalEndMs == remaining.completedMs);

    auto visualAbsent = absent;
    history_test::visualPolicy(visualAbsent);
    auto candidate = gap;
    history_test::visualPolicy(candidate);
    candidate.visual.push_back({"synthetic/resized.png", false, 1});
    auto visualAgain = record(20, VerificationState::unknown);
    history_test::visualPolicy(visualAgain);
    visualAgain.visual = candidate.visual;
    auto visualExact = later;
    history_test::visualPolicy(visualExact);
    events = assessTimeline({visualAbsent, candidate, visualAgain, visualExact});
    CHECK(events[1].type == HistoryEvent::possibleVisualReappearance);
    CHECK(events[2].type == HistoryEvent::insufficientEvidence);
    CHECK(events[3].type == HistoryEvent::confirmedReappearance && events[3].evidenceGap);

    auto changed = remaining;
    changed.identity->object = 99;
    CHECK(assessTimeline({absent, changed}).back().type == HistoryEvent::insufficientEvidence);
    changed = gap;
    changed.identity->birth->seconds = 19;
    CHECK(assessTimeline({absent, changed, remaining}).back().type == HistoryEvent::insufficientEvidence);
    changed = remaining;
    changed.identityAmbiguous = true;
    CHECK(assessTimeline({absent, changed}).back().type == HistoryEvent::insufficientEvidence);
    changed = remaining;
    changed.referenceId = std::string(32, 'c');
    CHECK(assessTimeline({absent, changed}).back().type == HistoryEvent::firstDiscovery);
    changed = remaining;
    changed.sha256 = std::string(64, 'c');
    CHECK(assessTimeline({absent, changed}).back().type == HistoryEvent::insufficientEvidence);
    changed = remaining;
    changed.configuration += "/other";
    changed.scopeId = datarecall::observationDigest(changed.configuration);
    CHECK(assessTimeline({absent, changed}).back().type == HistoryEvent::firstDiscovery);
    CHECK(assessTimeline({visualAbsent, remaining}).back().type == HistoryEvent::insufficientEvidence);
    changed = visualExact;
    changed.threshold = 4;
    CHECK(assessTimeline({visualAbsent, changed}).back().type == HistoryEvent::insufficientEvidence);
    changed = visualExact;
    changed.algorithm = "datarecall-dct64-v2";
    CHECK(assessTimeline({visualAbsent, changed}).back().type == HistoryEvent::insufficientEvidence);

    CHECK(rejected({absent, absent}) && rejected({remaining, absent}));
    changed = remaining;
    changed.startedMs = absent.completedMs - 1;
    CHECK(rejected({absent, changed}));
    changed.startedMs = absent.completedMs;
    CHECK(assessTimeline({absent, changed}).back().type == HistoryEvent::insufficientEvidence);
    changed.completedMs = changed.startedMs - 1;
    CHECK(rejected({changed}));
    changed = absent;
    changed.interrupted = true;
    CHECK(rejected({changed}));
}
