#include "database_cli.hpp"
#include "sqlite_observation_store.hpp"
#include "scan_cli.hpp"
#include "verification_cli.hpp"

#include <charconv>
#include <iostream>
#include <stdexcept>
#include <utility>

namespace datarecall {
namespace {
namespace fs = std::filesystem;

int usage()
{
    std::cerr << "Usage: datarecall db COMMAND DATABASE.sqlite3 [ARGUMENTS]\n"
              << "Commands: init, import-reference, import-history, references, reference, observe, history, events, backup\n";
    return 1;
}

std::string_view stateName(VerificationState state)
{
    switch (state) {
    case VerificationState::verifiedAbsent: return "VERIFIED_ABSENT";
    case VerificationState::remaining: return "REMAINING";
    case VerificationState::unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

std::int64_t epochMs(std::chrono::system_clock::time_point time)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
}

void printReference(const ReferenceRecord& reference)
{
    std::cout << reference.id << "  SHA-256: " << reference.sha256
              << "  captured Unix ms: " << reference.capturedAtMs
              << "  provenance: " << quotedPath(reference.provenance);
    if (reference.displayName) {
        std::cout << "  name: " << quotedPath(*reference.displayName);
    }
    if (reference.perceptual) {
        std::cout << "  perceptual fingerprint available (" << quotedPath(reference.perceptualAlgorithm) << ')';
    }
    std::cout << '\n';
}

void printObservation(const Observation& observation)
{
    std::cout << "Observation: " << observation.id << "  Reference: " << observation.referenceId
              << "\nScope: " << observation.scopeId << ' ' << quotedPath(observation.configuration)
              << "\nState: " << stateName(observation.state) << "  Unix ms: "
              << observation.startedMs << " to " << observation.completedMs
              << "  Policy: " << (observation.threshold ? "exact+visual" : "exact") << '\n';
    for (const auto& match : observation.exact) {
        std::cout << "  EXACT_MATCH " << quotedPath(match.path)
                  << (match.known ? " (known)" : " (newly discovered)") << '\n';
    }
    for (const auto& match : observation.visual) {
        std::cout << "  POSSIBLE_VISUAL_MATCH " << quotedPath(match.path)
                  << " (Hamming distance " << *match.distance << ")\n";
    }
    for (const auto& gap : observation.gaps) {
        std::cout << "  Coverage gap: " << quotedPath(gap.path) << ' ' << quotedPath(gap.reason) << '\n';
    }
}

void printEvent(const EventAssessment& event)
{
    std::cout << "Event: " << historyEventName(event.type) << "  " << quotedPath(event.explanation) << '\n';
    if (event.absenceId) {
        std::cout << "  Absence observation: " << *event.absenceId << ", interval Unix ms: "
                  << *event.intervalStartMs << " to " << *event.intervalEndMs << '\n';
    }
}

std::size_t parseNumber(const fs::path& value)
{
    const auto text = value.generic_u8string();
    const auto end = text.data() + text.size();
    std::size_t result = 0;
    const auto parsed = std::from_chars(text.data(), end, result);
    if (parsed.ec != std::errc{} || parsed.ptr != end) {
        throw std::invalid_argument("Pagination values must be nonnegative integers");
    }
    return result;
}

int list(const SQLiteObservationStore& store, const std::vector<fs::path>& args)
{
    const bool references = args[0] == "references";
    DatabasePage page;
    std::optional<std::string> fingerprint;
    for (std::size_t index = 2; index < args.size(); index += 2) {
        if (index + 1 == args.size()) {
            return usage();
        }
        const auto& option = args[index];
        const auto& value = args[index + 1];
        if (option == "--limit") {
            page.limit = parseNumber(value);
        } else if (option == "--offset") {
            page.offset = parseNumber(value);
        } else if (option == "--reference" && !references) {
            page.referenceId = value.generic_u8string();
        } else if (option == "--scope" && !references) {
            page.scopeId = value.generic_u8string();
        } else if (option == "--sha256" && references) {
            fingerprint = value.generic_u8string();
        } else {
            return usage();
        }
    }
    if (references) {
        const auto records = store.references(page.limit, page.offset, fingerprint
            ? std::make_optional<std::string_view>(*fingerprint) : std::nullopt);
        std::cout << "References on page: " << records.size() << '\n';
        for (const auto& record : records) {
            printReference(record);
        }
    } else {
        const auto records = store.history(page, args[0] == "events");
        std::cout << "Observations on page: " << records.size() << '\n';
        for (const auto& row : records) {
            std::cout << "Run: " << row.runId << '\n';
            printObservation(row.observation);
            printEvent(row.assessment);
        }
    }
    return std::cout ? 0 : 1;
}

int observe(const SQLiteObservationStore& store, const std::vector<fs::path>& args)
{
    std::vector<fs::path> verificationArgs(args.begin() + 2, args.end());
    auto options = parseVerificationArguments(verificationArgs);
    if (!options) {
        std::cerr << "Usage: datarecall db observe DATABASE.sqlite3 REFERENCE_ID DIRECTORY [DIRECTORY ...] "
                     "[--policy exact|visual] [--known PATH ...] [--threshold 0-64]\n";
        return 1;
    }
    const auto reference = store.reference(verificationArgs.front().generic_u8string());
    if (!reference) {
        throw std::runtime_error("Reference was not found in the database");
    }
    const CliCancellation cancellation;
    const auto report = DeletionVerifier{}.verify({*reference, std::move(options->roots), std::move(options->known),
                                                       options->policy, options->threshold},
                                                      [&] { return cancellation.requested(); });
    const auto observations = makeObservations(*reference, report, options->threshold);
    const VerificationRun run{newObservationId(), reference->id, epochMs(report.startedAt),
                              epochMs(report.completedAt), report.policy, report.state, report.interrupted};
    std::vector<EventAssessment> events;
    try {
        events = store.appendRun(run, observations);
    } catch (const std::exception& error) {
        std::cerr << "Evidence transaction failed: " << error.what() << '\n';
        for (const auto& record : observations) {
            printObservation(record);
        }
        return 1;
    }
    std::cout << "Run: " << run.id << "\nVerification state: " << stateName(report.state)
              << "\nSaved observations: " << observations.size() << '\n';
    for (std::size_t index = 0; index < observations.size(); ++index) {
        printObservation(observations[index]);
        printEvent(events[index]);
    }
    return std::cout ? (report.interrupted ? 130 : 0) : 1;
}

}  // namespace

int runDatabase(const std::vector<fs::path>& args)
{
    if (args.size() < 2) {
        return usage();
    }
    const SQLiteObservationStore store(args[1]);
    if (args[0] == "init" && args.size() == 2) {
        store.initialize();
        std::cout << "Database ready\n";
    } else if (args[0] == "import-reference" && args.size() == 3) {
        const auto reference = loadReferenceRecord(args[2]);
        store.saveReference(reference);
        std::cout << "Imported reference: " << reference.id << '\n';
    } else if (args[0] == "import-history" && args.size() == 3) {
        const auto observations = LocalObservationStore(args[2]).load();
        const auto events = store.append(observations);
        std::cout << "Imported observations: " << events.size() << '\n';
    } else if (args[0] == "reference" && args.size() == 3) {
        const auto reference = store.reference(args[2].generic_u8string());
        if (!reference) {
            throw std::runtime_error("Reference was not found in the database");
        }
        printReference(*reference);
    } else if (args[0] == "backup" && args.size() == 3) {
        store.backup(args[2]);
        std::cout << "Private database backup created\n";
    } else if (args[0] == "observe") {
        return observe(store, args);
    } else if (args[0] == "references" || args[0] == "history" || args[0] == "events") {
        return list(store, args);
    } else {
        return usage();
    }
    return std::cout ? 0 : 1;
}

}  // namespace datarecall
