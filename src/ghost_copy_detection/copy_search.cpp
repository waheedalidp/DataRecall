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
fs::path copyLocationKey(const fs::path& path)
{
    std::error_code error;
    const auto absolute = fs::absolute(path, error);
    return (error ? path : absolute).lexically_normal().make_preferred();
}

bool CopyLocationLess::operator()(const fs::path& first, const fs::path& second) const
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

namespace {

bool sameLocation(const fs::path& first, const fs::path& second)
{
    const CopyLocationLess less;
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

namespace {

void scanCopies(const std::vector<fs::path>& authorizedRoots,
                const std::vector<fs::path>& knownLocations, unsigned threshold,
                const std::optional<fs::path>& excludedPath,
                std::optional<std::uint64_t> visualReference, const CancelCheck& cancelled,
                CopySearchResult& result)
{
    if (authorizedRoots.empty() || threshold > 64) {
        throw std::invalid_argument("Specify at least one authorized directory and a threshold from 0 to 64");
    }
    const FileScanner scanner;
    const CapturePolicy imageCapture{PerceptualHash::maxEncodedBytes, PerceptualHash::imageCandidate};
    std::set<fs::path, CopyLocationLess> known;
    std::map<fs::path, std::size_t, CopyLocationLess> matchPositions;
    for (const auto& location : knownLocations) {
        known.insert(copyLocationKey(location));
    }
    for (const auto& root : authorizedRoots) {
        CopyScope scope;
        scope.root = root;
        if (result.interrupted || (cancelled && cancelled())) {
            result.interrupted = true;
            scope.interrupted = true;
            scope.issues.push_back({root, "Location not checked because the search was interrupted"});
        } else if (!result.referenceFingerprint) {
            scope.issues.push_back({root, "Location not checked because the reference is unavailable"});
        } else {
            scope.checked = true;
            scope.startedAt = std::chrono::system_clock::now();
            dsa::BKTree index;
            FileVisitor visitor;
            const auto rootKey = copyLocationKey(root);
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
            scope.observedFiles = scanned.files.size();
            scope.fingerprintedFiles = scanned.fingerprinted;
            scope.directoryIdentity = scanned.directoryIdentity;
            scope.identityAmbiguous = scanned.directoryIdentityAmbiguous;
            scope.interrupted = scanned.interrupted;
            result.interrupted = scanned.interrupted;
#ifdef _WIN32
            if (!excludedPath) {
                std::set<fs::path, CopyLocationLess> observedNames;
                const auto checkName = [&](fs::path relative) {
                    relative.make_preferred();
                    const auto [existing, inserted] = observedNames.insert(relative);
                    if (!inserted && *existing != relative) {
                        scope.identityAmbiguous = true;
                        scope.issues.push_back({scanned.root / relative,
                                               "Case-distinct names make Windows location evidence ambiguous"});
                    }
                };
                for (const auto& name : scanned.hierarchy().depthFirst()) {
                    checkName(fs::u8path(name));
                }
                for (const auto& file : scanned.files) {
                    checkName(file.relativePath);
                }
            }
#endif
            for (const auto& issue : scanned.issues) {
                scope.issues.push_back({scanned.root / issue.relativePath, issue.message});
            }
            if (const auto* exact = scanned.fingerprintIndex().search(*result.referenceFingerprint)) {
                auto locations = exact->forward();
                std::sort(locations.begin(), locations.end());
                for (const auto& relative : locations) {
                    auto path = copyLocationKey(scanned.root / fs::u8path(relative));
                    if (!excludedPath || !sameLocation(path, *excludedPath)) {
                        const bool registered = known.count(path) != 0;
                        scope.matches.push_back({std::move(path), MatchKind::exactMatch, registered, {}});
                    }
                }
            }
            if (visualReference) {
                for (const auto& match : index.search(*visualReference, threshold)) {
                    auto path = copyLocationKey(scanned.root / fs::u8path(match.location));
                    if (excludedPath && sameLocation(path, *excludedPath)) {
                        continue;
                    }
                    const bool registered = known.count(path) != 0;
                    scope.matches.push_back({std::move(path), MatchKind::possibleVisualMatch,
                                             registered, match.distance});
                }
            } else if (!result.referenceIssues.empty()) {
                scope.issues.push_back({scope.root, "Visual comparison unavailable for the reference"});
            }
            scope.completedAt = std::chrono::system_clock::now();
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
}

}  // namespace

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
    std::optional<fs::path> referencePath;
    if (reference.file) {
        referencePath = copyLocationKey(reference.file->relativePath);
        result.referenceFingerprint = reference.file->fingerprint;
        if (reference.bytes.selected) {
            auto visual = visualFingerprint(reference.bytes);
            visualReference = visual.fingerprint;
            if (!visualReference) {
                result.referenceIssues.push_back({*referencePath, std::move(visual.error)});
            }
        }
    } else {
        result.interrupted = reference.interrupted;
        result.referenceIssues.push_back({request.reference,
            reference.interrupted ? "Reference read interrupted" : reference.error});
    }
    reference.bytes = {};

    scanCopies(request.authorizedRoots, request.knownLocations, request.threshold, referencePath,
               visualReference, cancelled, result);
    result.elapsed = std::chrono::steady_clock::now() - start;
    return result;
}

CopySearchResult CopySearch::find(const SavedCopySearchRequest& request,
                                  const CancelCheck& cancelled) const
{
    const auto start = std::chrono::steady_clock::now();
    request.reference.validate();
    CopySearchResult result;
    result.referenceFingerprint = request.reference.sha256;
    std::optional<std::uint64_t> visual;
    if (request.policy == VerificationPolicy::exactAndVisual) {
        if (!request.reference.visualCaptured()) {
            result.referenceIssues.push_back({{}, "Saved reference has no usable perceptual fingerprint"});
        } else if (!PerceptualHash::decoderAvailable()) {
            result.referenceIssues.push_back({{}, "PNG/JPEG decoding is unavailable in this build"});
        } else {
            visual = request.reference.perceptual;
        }
    }
    scanCopies(request.authorizedRoots, request.knownLocations, request.threshold, std::nullopt,
               visual, cancelled, result);
    result.elapsed = std::chrono::steady_clock::now() - start;
    return result;
}

}  // namespace datarecall
