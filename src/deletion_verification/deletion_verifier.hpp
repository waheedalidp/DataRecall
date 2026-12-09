#pragma once

#include "copy_search.hpp"

namespace datarecall {

enum class VerificationState { verifiedAbsent, remaining, unknown };

class VerifiedScope {
public:
    std::string id;
    VerificationPolicy policy;
    VerificationState state;
    std::string explanation;
    CopyScope evidence;
};

class VerificationReport {
public:
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    VerificationState state = VerificationState::unknown;
    std::string explanation;
    std::vector<VerifiedScope> scopes;
    std::vector<CopyMatch> matches;
    std::vector<CopyIssue> referenceIssues;
    std::size_t verifiedAbsentScopes = 0;
    std::size_t remainingScopes = 0;
    std::size_t unknownScopes = 0;
    std::size_t exactLocations = 0;
    std::size_t visualLocations = 0;
    bool interrupted = false;
    std::chrono::system_clock::time_point startedAt;
    std::chrono::system_clock::time_point completedAt;
    std::optional<double> verifiedScopePercent() const noexcept;
};

class DeletionVerifier {
public:
    VerificationReport verify(const SavedCopySearchRequest& request,
                              const CancelCheck& cancelled = {}) const;
};

}  // namespace datarecall
