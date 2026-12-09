#include "verification_cli.hpp"
#include "deletion_verifier.hpp"
#include "scan_cli.hpp"

#include <charconv>
#include <iomanip>
#include <iostream>
#include <string_view>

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

std::string_view policyName(VerificationPolicy policy)
{
    return policy == VerificationPolicy::exactAndVisual ? "exact+visual" : "exact";
}

std::string timestamp(const std::optional<std::chrono::system_clock::time_point>& time)
{
    if (!time) {
        return "(not started)";
    }
    return std::to_string(std::chrono::duration_cast<std::chrono::milliseconds>(
        time->time_since_epoch()).count());
}

void printMatch(const CopyMatch& match)
{
    std::cout << "  " << (match.kind == MatchKind::exactMatch ? "EXACT_MATCH" : "POSSIBLE_VISUAL_MATCH")
              << ' ' << quotedPath(match.path.generic_u8string());
    if (match.kind == MatchKind::exactMatch) {
        std::cout << " (" << (match.knownLocation ? "known" : "newly discovered") << ')';
    } else if (match.distance) {
        std::cout << " (Hamming distance " << *match.distance << ')';
    }
    std::cout << '\n';
}

void printIssue(const CopyIssue& issue)
{
    std::cout << "  Coverage gap: ";
    if (!issue.path.empty()) {
        std::cout << quotedPath(issue.path.generic_u8string()) << ' ';
    }
    std::cout << quotedPath(issue.message) << '\n';
}

int registerUsage()
{
    std::cerr << "Usage: datarecall register FILE --out RECORD.drr [--name NAME] [--visual] [--remember-path]\n";
    return 1;
}

int verifyUsage()
{
    std::cerr << "Usage: datarecall verify RECORD.drr DIRECTORY [DIRECTORY ...] "
                 "[--policy exact|visual] [--known PATH ...] [--threshold 0-64]\n";
    return 1;
}

}  // namespace

int runRegister(const std::vector<fs::path>& arguments)
{
    if (arguments.empty()) {
        return registerUsage();
    }
    RegistrationOptions options;
    std::optional<fs::path> output;
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const auto& option = arguments[index];
        if (option == "--visual") {
            options.visual = true;
        } else if (option == "--remember-path") {
            options.rememberPath = true;
        } else if (option == "--out" && !output && index + 1 < arguments.size()) {
            output = arguments[++index];
        } else if (option == "--name" && !options.displayName && index + 1 < arguments.size()) {
            options.displayName = arguments[++index].generic_u8string();
        } else {
            return registerUsage();
        }
    }
    if (!output || output->empty()) {
        return registerUsage();
    }
    const CliCancellation cancellation;
    const auto captured = registerReference(arguments.front(), options,
                                            [&] { return cancellation.requested(); });
    if (captured.interrupted) {
        std::cerr << "Registration interrupted\n";
        return 130;
    }
    if (!captured.record) {
        std::cerr << "Registration failed: " << captured.error << '\n';
        return 1;
    }
    saveReferenceRecord(*output, *captured.record);
    std::cout << "Reference ID: " << captured.record->id
              << "\nRecord saved: " << quotedPath(output->generic_u8string()) << '\n';
    if (!captured.record->limitation.empty()) {
        std::cout << "Visual capture unavailable: " << captured.record->limitation << '\n';
        return std::cout ? 2 : 1;
    }
    return std::cout ? 0 : 1;
}

std::optional<VerificationArguments> parseVerificationArguments(
    const std::vector<fs::path>& arguments, bool requireHistory)
{
    if (arguments.empty()) {
        return std::nullopt;
    }
    VerificationArguments parsedArguments;
    bool pathsOnly = false;
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const auto& option = arguments[index];
        if (!pathsOnly && option == "--") {
            pathsOnly = true;
        } else if (!pathsOnly && requireHistory && option == "--history" &&
                   !parsedArguments.history && index + 1 < arguments.size()) {
            parsedArguments.history = arguments[++index];
        } else if (!pathsOnly && option == "--policy" && index + 1 < arguments.size()) {
            const auto& value = arguments[++index];
            if (value == "exact") {
                parsedArguments.policy = VerificationPolicy::exactOnly;
            } else if (value == "visual") {
                parsedArguments.policy = VerificationPolicy::exactAndVisual;
            } else {
                return std::nullopt;
            }
        } else if (!pathsOnly && option == "--known" && index + 1 < arguments.size()) {
            parsedArguments.known.push_back(arguments[++index]);
        } else if (!pathsOnly && option == "--threshold" && index + 1 < arguments.size()) {
            const auto value = arguments[++index].generic_u8string();
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, parsedArguments.threshold);
            if (parsed.ec != std::errc{} || parsed.ptr != end || parsedArguments.threshold > 64) {
                return std::nullopt;
            }
        } else {
            const auto value = option.generic_u8string();
            if (value.empty() || (!pathsOnly && value.front() == '-')) {
                return std::nullopt;
            }
            parsedArguments.roots.push_back(option);
        }
    }
    if (parsedArguments.roots.empty() || (requireHistory && !parsedArguments.history)) {
        return std::nullopt;
    }
    return parsedArguments;
}

int runVerify(const std::vector<fs::path>& arguments)
{
    auto options = parseVerificationArguments(arguments);
    if (!options) {
        return verifyUsage();
    }
    const auto reference = loadReferenceRecord(arguments.front());
    const CliCancellation cancellation;
    const auto report = DeletionVerifier{}.verify({reference, std::move(options->roots), std::move(options->known),
                                                    options->policy, options->threshold},
                                                   [&] { return cancellation.requested(); });
    std::cout << "Verification state: " << stateName(report.state)
              << "\nPolicy: " << policyName(report.policy)
              << "\nVerification started (Unix ms): " << timestamp(report.startedAt)
              << "\nVerification completed (Unix ms): " << timestamp(report.completedAt)
              << "\nRegistered scopes: " << report.scopes.size()
              << "\nVerified-absent scopes: " << report.verifiedAbsentScopes
              << "\nRemaining scopes: " << report.remainingScopes
              << "\nUnknown scopes: " << report.unknownScopes
              << "\nDistinct exact matching locations: " << report.exactLocations
              << "\nDistinct possible visual locations: " << report.visualLocations
              << "\nPercentage of registered scopes verified absent under this policy: ";
    if (const auto percent = report.verifiedScopePercent()) {
        std::cout << std::fixed << std::setprecision(1) << *percent << '%';
    } else {
        std::cout << "N/A";
    }
    std::cout << '\n' << report.explanation << '\n';
    if (report.interrupted) {
        std::cout << "Verification interrupted. Completed observations are shown below.\n";
    }
    for (const auto& issue : report.referenceIssues) {
        printIssue(issue);
    }
    std::cout << "Consolidated findings:\n";
    for (const auto& match : report.matches) {
        printMatch(match);
    }
    for (const auto& scope : report.scopes) {
        const auto& evidence = scope.evidence;
        std::cout << scope.id << ' ' << quotedPath(evidence.root.generic_u8string()) << ' '
                  << stateName(scope.state) << " (" << policyName(scope.policy) << ")\n"
                  << "  " << scope.explanation << "\n  Observed files: " << evidence.observedFiles
                  << ", fingerprinted: " << evidence.fingerprintedFiles
                  << "\n  Started (Unix ms): " << timestamp(evidence.startedAt)
                  << ", completed (Unix ms): " << timestamp(evidence.completedAt) << '\n';
        for (const auto& match : evidence.matches) {
            printMatch(match);
        }
        for (const auto& issue : evidence.issues) {
            printIssue(issue);
        }
    }
    if (!std::cout) {
        return 1;
    }
    if (report.interrupted) {
        return 130;
    }
    switch (report.state) {
    case VerificationState::verifiedAbsent: return 0;
    case VerificationState::remaining: return 3;
    case VerificationState::unknown: return 2;
    }
    return 2;
}

}  // namespace datarecall
