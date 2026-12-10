#include "protocol.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <set>
#include <stdexcept>

namespace datarecall::net {
namespace {

[[noreturn]] void invalid()
{
    throw std::invalid_argument("Invalid protocol fields");
}

std::string hex64(std::uint64_t value)
{
    std::string out(16, '0');
    for (auto position = out.rbegin(); position != out.rend(); ++position) {
        *position = "0123456789abcdef"[value & 15U];
        value >>= 4U;
    }
    return out;
}

std::uint64_t readHex64(const Json& value)
{
    const auto text = stringField(value, 16);
    if (!hex(text, 16)) {
        invalid();
    }
    std::uint64_t result = 0;
    const auto conversion = std::from_chars(text.data(), text.data() + text.size(), result, 16);
    if (conversion.ec != std::errc{}) {
        invalid();
    }
    return result;
}

Json locations(const std::vector<ObservedLocation>& matches)
{
    auto items = Json::array();
    for (const auto& match : matches) {
        items.push_back({{"path", match.path}, {"known", match.known},
                         {"distance", match.distance ? Json(*match.distance) : Json(nullptr)}});
    }
    return items;
}

void checkList(const Json& value)
{
    if (!value.is_array() || value.size() > 256) {
        invalid();
    }
}

std::vector<ObservedLocation> readLocations(const Json& value)
{
    checkList(value);
    std::vector<ObservedLocation> result;
    for (const auto& item : value) {
        fields(item, {"path", "known", "distance"});
        ObservedLocation match;
        match.path = stringField(item.at("path"), 4096);
        match.known = flag(item.at("known"));
        if (!item.at("distance").is_null()) {
            match.distance = static_cast<unsigned>(number(item.at("distance"), 0, 64));
        }
        result.push_back(std::move(match));
    }
    return result;
}

}  // namespace

Json parse(std::string_view bytes, std::size_t limit)
{
    if (bytes.empty() || bytes.size() > limit) {
        invalid();
    }
    std::vector<std::set<std::string>> objects;
    return Json::parse(bytes.begin(), bytes.end(), [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > 12) {
            invalid();
        }
        switch (event) {
        case Json::parse_event_t::object_start:
            objects.emplace_back();
            break;
        case Json::parse_event_t::key:
            if (!objects.back().insert(value.get<std::string>()).second) {
                invalid();
            }
            break;
        case Json::parse_event_t::object_end:
            objects.pop_back();
            break;
        default:
            break;
        }
        return true;
    });
}

void fields(const Json& value, std::initializer_list<std::string_view> keys)
{
    if (!value.is_object() || value.size() != keys.size()) {
        invalid();
    }
    for (const auto key : keys) {
        if (!value.contains(std::string(key))) {
            invalid();
        }
    }
}

std::string stringField(const Json& value, std::size_t maximum)
{
    if (!value.is_string()) {
        invalid();
    }
    const auto& text = value.get_ref<const std::string&>();
    if (text.size() > maximum || text.find('\0') != std::string::npos) {
        invalid();
    }
    return text;
}

std::int64_t number(const Json& value, std::int64_t min, std::int64_t max)
{
    if (!value.is_number_integer() || (value.is_number_unsigned() &&
        value.get<std::uint64_t>() > static_cast<std::uint64_t>(std::numeric_limits<std::int64_t>::max()))) {
        invalid();
    }
    const auto parsed = value.get<std::int64_t>();
    if (parsed < min || parsed > max) {
        invalid();
    }
    return parsed;
}

bool flag(const Json& value)
{
    if (!value.is_boolean()) {
        invalid();
    }
    return value.get<bool>();
}

bool hex(std::string_view value, std::size_t size)
{
    return value.size() == size && std::all_of(value.begin(), value.end(), [](char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

std::string identifier(const Json& value)
{
    const auto text = stringField(value, 48);
    if (text.empty() || !std::all_of(text.begin(), text.end(), [](char ch) {
        return (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') || ch == '-';
    })) {
        invalid();
    }
    return text;
}

std::int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

void version(const Json& value)
{
    if (!value.is_number_integer() || value != 1) {
        throw std::invalid_argument("Unsupported protocol version");
    }
}

VerificationPolicy decodePolicy(const Json& value)
{
    if (value == "exact") {
        return VerificationPolicy::exactOnly;
    }
    if (value == "visual") {
        return VerificationPolicy::exactAndVisual;
    }
    invalid();
}

const char* stateName(VerificationState value)
{
    switch (value) {
    case VerificationState::verifiedAbsent: return "VERIFIED_ABSENT";
    case VerificationState::remaining: return "REMAINING";
    case VerificationState::unknown: return "UNKNOWN";
    }
    return "UNKNOWN";
}

Json fingerprint(const ReferenceRecord& reference, VerificationPolicy policy)
{
    const bool visual = policy == VerificationPolicy::exactAndVisual && reference.perceptual.has_value();
    return {{"id", reference.id}, {"sha256", reference.sha256},
            {"algorithm", visual ? reference.perceptualAlgorithm : ""},
            {"perceptual", visual ? Json(hex64(*reference.perceptual)) : Json(nullptr)}};
}

ReferenceRecord readFingerprint(const Json& value, VerificationPolicy policy)
{
    fields(value, {"id", "sha256", "algorithm", "perceptual"});
    ReferenceRecord result;
    result.id = stringField(value.at("id"), 32);
    result.sha256 = stringField(value.at("sha256"), 64);
    result.perceptualAlgorithm = stringField(value.at("algorithm"), 64);
    result.provenance = "guarded-local-file";
    if (!value.at("perceptual").is_null()) {
        if (policy != VerificationPolicy::exactAndVisual || result.perceptualAlgorithm != algorithm) {
            invalid();
        }
        result.perceptual = readHex64(value.at("perceptual"));
        result.visualRequested = true;
    } else if (!result.perceptualAlgorithm.empty()) {
        invalid();
    }
    result.validate();
    return result;
}

Json encode(const Observation& value)
{
    value.validate();
    auto identity = Json(nullptr);
    if (value.identity) {
        auto birth = Json(nullptr);
        if (value.identity->birth) {
            birth = Json::array({value.identity->birth->seconds, value.identity->birth->nanoseconds});
        }
        identity = {{"device", hex64(value.identity->device)}, {"object", hex64(value.identity->object)},
                    {"birth", birth}};
    }
    auto gaps = Json::array();
    for (const auto& gap : value.gaps) {
        gaps.push_back({{"path", gap.path}, {"reason", gap.reason}});
    }
    return {{"id", value.id}, {"reference", value.referenceId}, {"sha256", value.sha256},
            {"configuration", value.configuration}, {"scope_id", value.scopeId}, {"identity", identity},
            {"ambiguous", value.identityAmbiguous},
            {"policy", value.policy == VerificationPolicy::exactOnly ? "exact" : "visual"},
            {"algorithm", value.algorithm},
            {"perceptual", value.perceptual ? Json(hex64(*value.perceptual)) : Json(nullptr)},
            {"threshold", value.threshold ? Json(*value.threshold) : Json(nullptr)},
            {"started_ms", value.startedMs}, {"completed_ms", value.completedMs}, {"state", stateName(value.state)},
            {"checked", value.checked}, {"interrupted", value.interrupted},
            {"exact", locations(value.exact)}, {"visual", locations(value.visual)}, {"gaps", gaps}};
}

void boundEvidence(Observation& observation)
{
    // Retain positive evidence when its complete listing is too large for the wire.
    auto exceeds = [](const auto& list) {
        return list.size() > 256 || std::any_of(list.begin(), list.end(), [](const auto& item) {
            return item.path.size() > 4096;
        });
    };
    const bool excess = exceeds(observation.exact) || exceeds(observation.visual) ||
        exceeds(observation.gaps) || std::any_of(observation.gaps.begin(), observation.gaps.end(),
        [](const auto& item) { return item.reason.size() > 1024; });
    if (!excess && encode(observation).dump(-1, ' ', false, Json::error_handler_t::replace).size() <
                   responseBytes - 1024) {
        return;
    }
    if (observation.exact.size() > 1) {
        observation.exact.resize(1);
    }
    if (observation.visual.size() > 1) {
        observation.visual.resize(1);
    }
    observation.gaps = {{{}, "Additional scan evidence exceeds protocol limits."}};
    if (observation.exact.empty()) {
        observation.state = VerificationState::unknown;
    } else if (observation.exact.front().path.size() > 4096) {
        observation.exact.front().path = "[exact location exceeds protocol path limit]";
    }
    if (!observation.visual.empty() && observation.visual.front().path.size() > 4096) {
        observation.visual.clear();
    }
}

Observation decode(const Json& value)
{
    fields(value, {"id", "reference", "sha256", "configuration", "scope_id", "identity", "ambiguous",
                   "policy", "algorithm", "perceptual", "threshold", "started_ms", "completed_ms",
                   "state", "checked", "interrupted", "exact", "visual", "gaps"});
    Observation out;
    out.id = stringField(value.at("id"), 32);
    out.referenceId = stringField(value.at("reference"), 32);
    out.sha256 = stringField(value.at("sha256"), 64);
    out.configuration = stringField(value.at("configuration"), 4096);
    out.scopeId = stringField(value.at("scope_id"), 64);
    const auto& identity = value.at("identity");
    if (!identity.is_null()) {
        fields(identity, {"device", "object", "birth"});
        out.identity.emplace();
        out.identity->device = readHex64(identity.at("device"));
        out.identity->object = readHex64(identity.at("object"));
        const auto& birth = identity.at("birth");
        if (!birth.is_null()) {
            if (!birth.is_array() || birth.size() != 2) {
                invalid();
            }
            out.identity->birth = FileTimestamp{
                number(birth.at(0), std::numeric_limits<std::int64_t>::min(),
                       std::numeric_limits<std::int64_t>::max()),
                static_cast<std::int32_t>(number(birth.at(1), 0, 999999999))};
        }
    }
    out.identityAmbiguous = flag(value.at("ambiguous"));
    out.policy = decodePolicy(value.at("policy"));
    out.algorithm = stringField(value.at("algorithm"), 64);
    if (!value.at("perceptual").is_null()) {
        out.perceptual = readHex64(value.at("perceptual"));
    }
    if (!value.at("threshold").is_null()) {
        out.threshold = static_cast<unsigned>(number(value.at("threshold"), 0, 64));
    }
    out.startedMs = number(value.at("started_ms"), 0, lastEpoch);
    out.completedMs = number(value.at("completed_ms"), out.startedMs, lastEpoch);
    const auto state = value.at("state");
    if (state == "REMAINING") {
        out.state = VerificationState::remaining;
    } else if (state == "VERIFIED_ABSENT") {
        out.state = VerificationState::verifiedAbsent;
    } else if (state != "UNKNOWN") {
        invalid();
    }
    out.checked = flag(value.at("checked"));
    out.interrupted = flag(value.at("interrupted"));
    out.exact = readLocations(value.at("exact"));
    out.visual = readLocations(value.at("visual"));
    const auto& gaps = value.at("gaps");
    checkList(gaps);
    for (const auto& item : gaps) {
        fields(item, {"path", "reason"});
        out.gaps.push_back({stringField(item.at("path"), 4096), stringField(item.at("reason"), 1024)});
    }
    out.validate();
    return out;
}

}  // namespace datarecall::net
