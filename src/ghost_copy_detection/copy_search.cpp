#include "copy_search.hpp"
#include "bk_tree.hpp"
#include "file_scanner.hpp"
#include "perceptual_hash.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <limits>
#endif

namespace datarecall {
namespace fs = std::filesystem;
namespace {

fs::path locationKey(const fs::path& path)
{
    std::error_code error;
    const auto absolute = fs::absolute(path, error);
    return (error ? path : absolute).lexically_normal().make_preferred();
}

class LocationLess {
public:
    bool operator()(const fs::path& first, const fs::path& second) const
    {
#ifdef _WIN32
        constexpr auto maxLength = static_cast<std::size_t>(std::numeric_limits<int>::max());
        const auto& a = first.native();
        const auto& b = second.native();
        if (a.size() <= maxLength && b.size() <= maxLength && !a.empty() && !b.empty()) {
            const auto order = CompareStringOrdinal(a.data(), static_cast<int>(a.size()),
                                                    b.data(), static_cast<int>(b.size()), TRUE);
            if (order != 0) {
                return order == CSTR_LESS_THAN;
            }
        }
#endif
        return first < second;
    }
};

bool sameLocation(const fs::path& first, const fs::path& second)
{
    const LocationLess less;
    return !less(first, second) && !less(second, first);
}

PerceptualResult visualFingerprint(const CapturedBytes& bytes)
{
    if (bytes.overLimit) {
        return {{}, "Visual matching skipped because the image exceeds 8 MiB"};
    }
    return PerceptualHash::fromEncoded(bytes.data);
}

}  // namespace

bool CopyScope::complete() const noexcept
{
    return checked && issues.empty();
}

MatchKind CopyScope::status() const noexcept
{
    if (!complete()) {
        return MatchKind::unknown;
    }
    if (matches.empty()) {
        return MatchKind::noMatchObserved;
    }
    return matches.front().kind;
}

bool CopySearchResult::complete() const noexcept
{
    return referenceFingerprint && referenceIssues.empty() && !interrupted &&
           std::all_of(scopes.begin(), scopes.end(), [](const auto& scope) { return scope.complete(); });
}

CopySearchResult CopySearch::find(const CopySearchRequest& request, const CancelCheck& cancelled) const
{
    if (request.authorizedRoots.empty() || request.threshold > 64) {
        throw std::invalid_argument("Specify at least one authorized directory and a threshold from 0 to 64");
    }
    const auto start = std::chrono::steady_clock::now();
    CopySearchResult result;
    const CapturePolicy imageCapture{PerceptualHash::maxEncodedBytes, PerceptualHash::imageCandidate};
    const FileScanner scanner;
    auto reference = scanner.inspect(request.reference, cancelled, imageCapture);
    std::optional<std::uint64_t> visualReference;
    fs::path referencePath;
    if (reference.file) {
        referencePath = locationKey(reference.file->relativePath);
        result.referenceFingerprint = reference.file->fingerprint;
        if (reference.bytes.selected) {
            auto visual = visualFingerprint(reference.bytes);
            visualReference = visual.fingerprint;
            if (!visualReference) {
                result.referenceIssues.push_back({referencePath, std::move(visual.error)});
            }
        }
    } else {
        result.interrupted = reference.interrupted;
        result.referenceIssues.push_back({request.reference,
            reference.interrupted ? "Reference read interrupted" : reference.error});
    }
    reference.bytes = {};

    std::set<fs::path, LocationLess> known;
    std::map<fs::path, std::size_t, LocationLess> matchPositions;
    for (const auto& location : request.knownLocations) {
        known.insert(locationKey(location));
    }
    for (const auto& root : request.authorizedRoots) {
        CopyScope scope;
        scope.root = root;
        if (result.interrupted || (cancelled && cancelled())) {
            result.interrupted = true;
            scope.issues.push_back({root, "Location not checked because the search was interrupted"});
        } else if (!result.referenceFingerprint) {
            scope.issues.push_back({root, "Location not checked because the reference is unavailable"});
        } else {
            scope.checked = true;
            dsa::BKTree index;
            FileVisitor visitor;
            const auto rootKey = locationKey(root);
            if (visualReference) {
                visitor = [&](const FileRecord& file, const CapturedBytes& bytes) {
                    if (!bytes.selected || file.fingerprint == result.referenceFingerprint) {
                        return;
                    }
                    auto visual = visualFingerprint(bytes);
                    if (visual.fingerprint) {
                        index.insert(*visual.fingerprint, file.relativePath.generic_u8string());
                    } else {
                        scope.issues.push_back({rootKey / file.relativePath, std::move(visual.error)});
                    }
                };
            }
            const auto scanned = scanner.scan(root, cancelled,
                                              visualReference ? imageCapture : CapturePolicy{}, visitor);
            scope.root = scanned.root;
            result.interrupted = scanned.interrupted;
            for (const auto& issue : scanned.issues) {
                scope.issues.push_back({scanned.root / issue.relativePath, issue.message});
            }
            if (const auto* exact = scanned.fingerprintIndex().search(*result.referenceFingerprint)) {
                auto locations = exact->forward();
                std::sort(locations.begin(), locations.end());
                for (const auto& relative : locations) {
                    auto path = locationKey(scanned.root / fs::u8path(relative));
                    if (!sameLocation(path, referencePath)) {
                        const bool registered = known.count(path) != 0;
                        scope.matches.push_back({std::move(path), MatchKind::exactMatch, registered, {}});
                    }
                }
            }
            if (visualReference) {
                for (const auto& match : index.search(*visualReference, request.threshold)) {
                    auto path = locationKey(scanned.root / fs::u8path(match.location));
                    if (sameLocation(path, referencePath)) {
                        continue;
                    }
                    const bool registered = known.count(path) != 0;
                    scope.matches.push_back({std::move(path), MatchKind::possibleVisualMatch,
                                             registered, match.distance});
                }
            } else if (!result.referenceIssues.empty()) {
                scope.issues.push_back({scope.root, "Visual comparison unavailable for the reference"});
            }
        }
        for (const auto& match : scope.matches) {
            const auto [position, inserted] = matchPositions.try_emplace(match.path, result.matches.size());
            if (inserted) {
                result.matches.push_back(match);
            } else {
                auto& previous = result.matches[position->second];
                if (previous.kind == MatchKind::possibleVisualMatch && match.kind == MatchKind::exactMatch) {
                    previous = match;
                }
            }
        }
        result.scopes.push_back(std::move(scope));
    }
    if (!result.interrupted && cancelled && cancelled()) {
        result.interrupted = true;
    }
    result.elapsed = std::chrono::steady_clock::now() - start;
    return result;
}

}  // namespace datarecall
