#include "ghost_cli.hpp"
#include "copy_search.hpp"
#include "scan_cli.hpp"

#include <algorithm>
#include <charconv>
#include <iomanip>
#include <iostream>
#include <set>

namespace datarecall {
namespace {

bool parse(const std::vector<std::filesystem::path>& arguments, CopySearchRequest& request)
{
    if (arguments.empty()) {
        return false;
    }
    request.reference = arguments.front();
    bool pathsOnly = false;
    for (std::size_t index = 1; index < arguments.size(); ++index) {
        const auto& argument = arguments[index];
        if (!pathsOnly && argument == "--") {
            pathsOnly = true;
        } else if (!pathsOnly && argument == "--known") {
            if (++index == arguments.size()) {
                return false;
            }
            request.knownLocations.push_back(arguments[index]);
        } else if (!pathsOnly && argument == "--threshold") {
            if (++index == arguments.size()) {
                return false;
            }
            const auto value = arguments[index].generic_u8string();
            const auto end = value.data() + value.size();
            const auto parsed = std::from_chars(value.data(), end, request.threshold);
            if (parsed.ec != std::errc{} || parsed.ptr != end || request.threshold > 64) {
                return false;
            }
        } else {
            const auto text = argument.generic_u8string();
            if (!pathsOnly && !text.empty() && text.front() == '-') {
                return false;
            }
            request.authorizedRoots.push_back(argument);
        }
    }
    return !request.authorizedRoots.empty();
}

void displayMatches(const CopySearchResult& result, MatchKind kind)
{
    std::set<std::filesystem::path> displayed;
    for (const auto& scope : result.scopes) {
        for (const auto& match : scope.matches) {
            if (kind != match.kind || !displayed.insert(match.path).second) {
                continue;
            }
            std::cout << "  " << (kind == MatchKind::exactMatch ? "EXACT_MATCH" : "POSSIBLE_VISUAL_MATCH")
                      << ' ' << quotedPath(match.path.generic_u8string());
            if (match.distance) {
                std::cout << "  Hamming distance: " << *match.distance;
            } else {
                std::cout << "  " << (match.knownLocation ? "known location" : "newly discovered location");
            }
            std::cout << '\n';
        }
    }
    if (displayed.empty()) {
        std::cout << "  (none)\n";
    }
}

}  // namespace

int runFindCopies(const std::vector<std::filesystem::path>& arguments)
{
    CopySearchRequest request;
    if (!parse(arguments, request)) {
        std::cerr << "Usage: datarecall find-copies REFERENCE_FILE AUTHORIZED_DIRECTORY "
                     "[DIRECTORY ...] [--known PATH ...] [--threshold 0-64]\n";
        return 1;
    }

    const CliCancellation cancellation;
    const auto result = CopySearch{}.find(request, [&] { return cancellation.requested(); });
    const auto checked = std::count_if(result.scopes.begin(), result.scopes.end(),
                                       [](const auto& scope) { return scope.checked; });
    std::cout << "Reference SHA-256: " << result.referenceFingerprint.value_or("UNKNOWN")
              << "\nAuthorized locations checked: " << checked << '/' << result.scopes.size()
              << "\nExact matches:\n";
    displayMatches(result, MatchKind::exactMatch);
    std::cout << "Possible visual matches (threshold " << request.threshold << "):\n";
    displayMatches(result, MatchKind::possibleVisualMatch);

    std::cout << "Scope results:\n";
    for (const auto& scope : result.scopes) {
        std::cout << "  " << quotedPath(scope.root.generic_u8string()) << "  ";
        switch (scope.status()) {
        case MatchKind::unknown: std::cout << "UNKNOWN\n"; break;
        case MatchKind::noMatchObserved: std::cout << "NO_MATCH_OBSERVED\n"; break;
        default: std::cout << "MATCH_OBSERVED\n"; break;
        }
    }

    std::cout << "Coverage issues and inaccessible locations:\n";
    bool reported = false;
    const auto writeIssue = [&](const CopyIssue& issue) {
        reported = true;
        std::cout << "  " << quotedPath(issue.path.generic_u8string()) << "  " << issue.message << '\n';
    };
    for (const auto& issue : result.referenceIssues) {
        writeIssue(issue);
    }
    for (const auto& scope : result.scopes) {
        for (const auto& issue : scope.issues) {
            writeIssue(issue);
        }
    }
    if (!reported) {
        std::cout << "  (none)\n";
    }

    const auto elapsed = std::chrono::duration<double, std::milli>(result.elapsed).count();
    std::cout << "Scan status: " << (result.interrupted ? "INTERRUPTED" :
                                     result.complete() ? "COMPLETE" : "INCOMPLETE")
              << "\nElapsed: " << std::fixed << std::setprecision(3) << elapsed
              << " ms\n" << std::flush;
    if (!std::cout) {
        return 1;
    }
    return result.interrupted ? 130 : result.complete() ? 0 : 2;
}

}  // namespace datarecall
