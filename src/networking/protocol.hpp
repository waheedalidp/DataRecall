#pragma once

#include "observation_history.hpp"

#include <nlohmann/json.hpp>

namespace datarecall::net {

using Json = nlohmann::json;
inline constexpr std::size_t requestBytes = 16384;
inline constexpr std::size_t responseBytes = 131072;
inline constexpr std::int64_t lastEpoch = 253402300799999LL;
inline constexpr std::int64_t requestAgeMs = 60000;
inline constexpr char algorithm[] = "datarecall-dct64-v1";

Json parse(std::string_view bytes, std::size_t limit);
void fields(const Json& value, std::initializer_list<std::string_view> keys);
std::string stringField(const Json& value, std::size_t maximum);
std::int64_t number(const Json& value, std::int64_t min, std::int64_t max);
bool flag(const Json& value);
bool hex(std::string_view value, std::size_t size);
std::string identifier(const Json& value);
std::int64_t nowMs();
void version(const Json& value);
VerificationPolicy decodePolicy(const Json& value);
const char* stateName(VerificationState value);
Json fingerprint(const ReferenceRecord& reference, VerificationPolicy policy);
ReferenceRecord readFingerprint(const Json& value, VerificationPolicy policy);
void boundEvidence(Observation& observation);
Json encode(const Observation& observation);
Observation decode(const Json& value);

}  // namespace datarecall::net
