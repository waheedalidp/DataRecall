#include "history_cli.hpp"
#include "observation_history.hpp"
#include "scan_cli.hpp"
#include "verification_cli.hpp"

#include <exception>
#include <iostream>
#include <utility>

namespace datarecall {
namespace {
namespace fs = std::filesystem;

std::string_view stateName(VerificationState state)
{
    switch (state) {
    case VerificationState::verifiedAbsent: return "VERIFIED_ABSENT";
    case VerificationState::remaining: return "REMAINING";
    case VerificationState::unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

void printObservation(const Observation& value)
{
    std::cout << "Observation " << value.id << "\n  Reference: " << value.referenceId
              << "\n  Scope: " << value.scopeId << ' ' << quotedPath(value.configuration)
              << "\n  State: " << stateName(value.state)
              << "\n  Policy: " << (value.policy == VerificationPolicy::exactOnly ? "exact" : "exact+visual")
              << "\n  Time window (Unix ms): " << value.startedMs << " to " << value.completedMs
              << "\n  Checked: " << (value.checked ? "yes" : "no")
              << ", interrupted: " << (value.interrupted ? "yes" : "no") << '\n';
    for (const auto& match : value.exact) {
        std::cout << "  EXACT_MATCH " << quotedPath(match.path)
                  << (match.known ? " (known)" : " (newly discovered)") << '\n';
    }
    for (const auto& match : value.visual) {
        std::cout << "  POSSIBLE_VISUAL_MATCH " << quotedPath(match.path)
                  << " (Hamming distance " << *match.distance << ")\n";
    }
    for (const auto& gap : value.gaps) {
        std::cout << "  Coverage gap: " << quotedPath(gap.path) << ' ' << quotedPath(gap.reason) << '\n';
    }
}

void printEvent(const EventAssessment& event)
{
    std::cout << "  Event: " << historyEventName(event.type) << '\n'
              << "  " << event.explanation << '\n';
    if (event.absenceId) {
        std::cout << "  Absence observation: " << *event.absenceId
                  << "\n  Observation interval (Unix ms): " << *event.intervalStartMs
                  << " to " << *event.intervalEndMs << '\n';
    }
}

int observe(const std::vector<fs::path>& args)
{
    auto options = parseVerificationArguments(args, true);
    if (!options) {
        std::cerr << "Usage: datarecall observe REFERENCE.drr DIRECTORY [DIRECTORY ...] --history HISTORY.drh "
                     "[--policy exact|visual] [--known PATH ...] [--threshold 0-64]\n";
        return 1;
    }
    const LocalObservationStore store(*options->history);
    const auto reference = loadReferenceRecord(args.front());
    const CliCancellation cancellation;
    const auto report = DeletionVerifier{}.verify({reference, std::move(options->roots), std::move(options->known),
                                                   options->policy, options->threshold},
                                                  [&] { return cancellation.requested(); });
    const auto observations = makeObservations(reference, report, options->threshold);
    std::vector<EventAssessment> events;
    try {
        events = store.append(observations);
    } catch (const std::exception& error) {
        std::cerr << "Could not complete the history transaction: " << error.what() << '\n';
        std::cout << "Current verification evidence:\n";
        for (const auto& value : observations) {
            printObservation(value);
        }
        return 1;
    }
    std::cout << "Saved observations: " << observations.size() << '\n';
    for (std::size_t index = 0; index < observations.size(); ++index) {
        printObservation(observations[index]);
        printEvent(events[index]);
    }
    return std::cout ? (report.interrupted ? 130 : 0) : 1;
}

}  // namespace

int runHistoryCommand(std::string_view command, const std::vector<fs::path>& arguments)
{
    if (command == "observe") {
        return observe(arguments);
    }
    if (arguments.size() != 1) {
        std::cerr << "Usage: datarecall " << command << " HISTORY.drh\n";
        return 1;
    }
    const auto observations = LocalObservationStore(arguments.front()).load();
    std::cout << "Stored observations: " << observations.size() << '\n';
    if (command == "history") {
        for (const auto& value : observations) {
            printObservation(value);
        }
    } else {
        const auto events = assessTimeline(observations);
        for (std::size_t index = 0; index < observations.size(); ++index) {
            const auto& value = observations[index];
            if (value.exact.empty() && value.visual.empty()) {
                continue;
            }
            printObservation(value);
            printEvent(events[index]);
        }
    }
    return std::cout ? 0 : 1;
}

}  // namespace datarecall
