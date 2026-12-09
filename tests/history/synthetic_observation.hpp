#pragma once

#include "observation_history.hpp"

namespace history_test {

inline datarecall::Observation record(std::int64_t begin, datarecall::VerificationState state)
{
    datarecall::Observation value;
    value.id = datarecall::newObservationId();
    value.referenceId = std::string(32, 'a');
    value.sha256 = std::string(64, 'b');
    value.configuration = "local:/synthetic/authorized";
    value.scopeId = datarecall::observationDigest(value.configuration);
    value.identity = datarecall::DirectoryIdentity{1, 2, datarecall::FileTimestamp{3, 4}};
    value.startedMs = begin;
    value.completedMs = begin + 2;
    value.checked = true;
    value.state = state;
    if (state == datarecall::VerificationState::remaining) {
        value.exact.push_back({"synthetic/renamed.bin", false, {}});
    } else if (state == datarecall::VerificationState::unknown) {
        value.gaps.push_back({{}, "Synthetic incomplete observation"});
    }
    return value;
}

inline void visualPolicy(datarecall::Observation& value)
{
    value.policy = datarecall::VerificationPolicy::exactAndVisual;
    value.algorithm = "datarecall-dct64-v1";
    value.perceptual = 42;
    value.threshold = 8;
}

}  // namespace history_test
