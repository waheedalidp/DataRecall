#pragma once

#include "sha256.hpp"
#include "reference_record.hpp"
#include "file_metadata.hpp"

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace datarecall {

enum class MatchKind { exactMatch, possibleVisualMatch, noMatchObserved, unknown };
enum class VerificationPolicy { exactOnly, exactAndVisual };

std::filesystem::path copyLocationKey(const std::filesystem::path& path);
class CopyLocationLess {
public:
    bool operator()(const std::filesystem::path& first, const std::filesystem::path& second) const;
};

class CopyMatch {
public:
    std::filesystem::path path;
    MatchKind kind;
    bool knownLocation;
    std::optional<unsigned> distance;
};

class CopyIssue {
public:
    std::filesystem::path path;
    std::string message;
};

class CopyScope {
public:
    std::filesystem::path root;
    bool checked = false;
    std::optional<std::chrono::system_clock::time_point> startedAt;
    std::optional<std::chrono::system_clock::time_point> completedAt;
    std::size_t observedFiles = 0;
    std::size_t fingerprintedFiles = 0;
    std::optional<DirectoryIdentity> directoryIdentity;
    bool identityAmbiguous = false;
    bool interrupted = false;
    std::vector<CopyMatch> matches;
    std::vector<CopyIssue> issues;
    bool complete() const noexcept;
    MatchKind status() const noexcept;
};

class CopySearchResult {
public:
    std::optional<std::string> referenceFingerprint;
    std::vector<CopyScope> scopes;
    // One match per location across all scopes. Exact evidence takes precedence.
    std::vector<CopyMatch> matches;
    std::vector<CopyIssue> referenceIssues;
    bool interrupted = false;
    std::chrono::steady_clock::duration elapsed{};
    bool complete() const noexcept;
};

class CopySearchRequest {
public:
    std::filesystem::path reference;
    std::vector<std::filesystem::path> authorizedRoots;
    std::vector<std::filesystem::path> knownLocations;
    unsigned threshold = 8;
};

class SavedCopySearchRequest {
public:
    const ReferenceRecord& reference;
    std::vector<std::filesystem::path> authorizedRoots;
    std::vector<std::filesystem::path> knownLocations;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    unsigned threshold = 8;
};

class CopySearch {
public:
    CopySearchResult find(const CopySearchRequest& request, const CancelCheck& cancelled = {}) const;
    CopySearchResult find(const SavedCopySearchRequest& request,
                          const CancelCheck& cancelled = {}) const;
};

}  // namespace datarecall
