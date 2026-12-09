#include "deletion_verifier.hpp"
#include "local_entry.hpp"

#include <algorithm>
#include <map>
#include <stdexcept>
#include <utility>

namespace datarecall {
namespace {
namespace fs = std::filesystem;

class RegisteredScope {
public:
    fs::path requested;
    fs::path key;
    bool validPath;
    bool ambiguous = false;
};

#ifdef _WIN32
bool sameGuardedDirectory(const fs::path& first, const fs::path& second)
{
    std::error_code error;
    auto left = detail::LocalEntry::openRoot(first, error);
    const auto a = error ? detail::EntryMetadata{} : left.metadata(error);
    if (error || a.type != detail::EntryType::directory || a.identity == 0) {
        return false;
    }
    auto right = detail::LocalEntry::openRoot(second, error);
    const auto b = error ? detail::EntryMetadata{} : right.metadata(error);
    return !error && a.sameIdentity(b);
}
#endif

std::vector<RegisteredScope> registerScopes(const std::vector<fs::path>& roots,
                                             const CancelCheck& cancelled)
{
#ifndef _WIN32
    static_cast<void>(cancelled);
#endif
    std::vector<RegisteredScope> registered;
    std::map<fs::path, std::vector<std::size_t>, CopyLocationLess> positions;
    for (const auto& root : roots) {
        std::error_code error;
        const bool safeSyntax = !root.empty() &&
            std::find(root.begin(), root.end(), fs::path("..")) == root.end();
        auto key = safeSyntax ? fs::absolute(root, error) : root;
        const bool validPath = safeSyntax && !error;
        if (validPath) {
            key = key.lexically_normal();
            while (key.has_relative_path() && key.filename().empty()) {
                key = key.parent_path();
            }
            key.make_preferred();
        } else {
            key = root;
        }

        auto& candidates = positions[key];
        bool duplicate = false;
        bool ambiguous = false;
        for (const auto position : candidates) {
            auto& existing = registered[position];
            if (validPath == existing.validPath && key == existing.key) {
                duplicate = true;
                break;
            }
#ifdef _WIN32
            if (validPath && existing.validPath) {
                if ((!cancelled || !cancelled()) && sameGuardedDirectory(existing.key, key)) {
                    duplicate = true;
                    break;
                }
                existing.ambiguous = true;
                ambiguous = true;
            }
#endif
        }
        if (!duplicate) {
            candidates.push_back(registered.size());
            registered.push_back({root, std::move(key), validPath, ambiguous});
        }
    }
    return registered;
}

VerificationState classify(const CopyScope& evidence, std::string& explanation)
{
    if (std::any_of(evidence.matches.begin(), evidence.matches.end(), [](const auto& match) {
        return match.kind == MatchKind::exactMatch;
    })) {
        explanation = "At least one exact matching file was observed in this scope.";
        return VerificationState::remaining;
    }
    if (!evidence.complete()) {
        explanation = "Coverage or reference evidence is incomplete for this scope.";
        return VerificationState::unknown;
    }
    if (!evidence.matches.empty()) {
        explanation = "Possible visual matches remain unresolved in this scope.";
        return VerificationState::unknown;
    }
    explanation = "The completed authorized checks observed no matching file under this policy.";
    return VerificationState::verifiedAbsent;
}

}  // namespace

std::optional<double> VerificationReport::verifiedScopePercent() const noexcept
{
    if (scopes.empty()) {
        return std::nullopt;
    }
    return 100.0 * static_cast<double>(verifiedAbsentScopes) / static_cast<double>(scopes.size());
}

VerificationReport DeletionVerifier::verify(const SavedCopySearchRequest& request,
                                             const CancelCheck& cancelled) const
{
    request.reference.validate();
    if (request.threshold > 64) {
        throw std::invalid_argument("Hamming distance threshold must be between 0 and 64");
    }
    VerificationReport report;
    report.policy = request.policy;
    report.startedAt = std::chrono::system_clock::now();
    bool stopped = false;
    const CancelCheck stop = [&] {
        stopped = stopped || (cancelled && cancelled());
        return stopped;
    };
    const auto registered = registerScopes(request.authorizedRoots, stop);
    if (registered.empty()) {
        report.explanation = "No authorized scopes were registered.";
        report.completedAt = std::chrono::system_clock::now();
        return report;
    }
    std::vector<fs::path> roots;
    for (const auto& scope : registered) {
        roots.push_back(scope.requested);
    }
    auto searched = CopySearch{}.find({request.reference, std::move(roots), request.knownLocations,
                                       request.policy, request.threshold}, stop);
    report.interrupted = searched.interrupted;
    report.referenceIssues = std::move(searched.referenceIssues);
    report.matches = std::move(searched.matches);
    for (const auto& match : report.matches) {
        if (match.kind == MatchKind::exactMatch) {
            ++report.exactLocations;
        } else if (match.kind == MatchKind::possibleVisualMatch) {
            ++report.visualLocations;
        }
    }
    for (std::size_t index = 0; index < registered.size(); ++index) {
        auto evidence = std::move(searched.scopes[index]);
        if (registered[index].ambiguous) {
            evidence.identityAmbiguous = true;
            evidence.issues.push_back({evidence.root, "Windows scope aliases could not be proven to identify the same directory"});
        }
        std::string explanation;
        const auto state = classify(evidence, explanation);
        switch (state) {
        case VerificationState::remaining: ++report.remainingScopes; break;
        case VerificationState::unknown: ++report.unknownScopes; break;
        case VerificationState::verifiedAbsent: ++report.verifiedAbsentScopes; break;
        }
        report.scopes.push_back({"scope-" + std::to_string(index + 1), request.policy, state,
                                 std::move(explanation), std::move(evidence)});
    }
    if (report.remainingScopes != 0) {
        report.state = VerificationState::remaining;
        report.explanation = "Exact matching files were observed within the registered scopes.";
    } else if (report.interrupted) {
        report.explanation = "Verification was interrupted before an absence result could be finalized.";
    } else if (report.unknownScopes != 0) {
        report.explanation = "Registered scopes contain incomplete evidence or unresolved visual matches.";
    } else {
        report.state = VerificationState::verifiedAbsent;
        report.explanation = "Every registered scope completed the selected policy without a matching observation.";
    }
    report.completedAt = std::chrono::system_clock::now();
    return report;
}

}  // namespace datarecall
