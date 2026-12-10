#include "dashboard_evidence.hpp"

#include "graph.hpp"

#include <algorithm>
#include <map>
#include <sstream>

namespace datarecall::dashboard {
namespace {
using net::Json;

Json eventJson(const EventAssessment& assessment)
{
    return {{"type", std::string(historyEventName(assessment.type))}, {"explanation", assessment.explanation},
            {"absence", assessment.absenceId ? Json(*assessment.absenceId) : Json(nullptr)},
            {"start", assessment.intervalStartMs ? Json(*assessment.intervalStartMs) : Json(nullptr)},
            {"end", assessment.intervalEndMs ? Json(*assessment.intervalEndMs) : Json(nullptr)},
            {"gap", assessment.evidenceGap}};
}

const char* policyName(VerificationPolicy policy)
{
    return policy == VerificationPolicy::exactOnly ? "exact" : "visual";
}

}  // namespace

Json referenceJson(const ReferenceRecord& reference)
{
    const auto fp = net::fingerprint(reference, VerificationPolicy::exactAndVisual);
    return {{"id", reference.id}, {"name", reference.displayName.value_or("")}, {"sha256", reference.sha256},
            {"perceptual", fp.at("perceptual")}, {"algorithm", fp.at("algorithm")},
            {"visual_requested", reference.visualRequested}, {"captured_ms", reference.capturedAtMs},
            {"provenance", reference.provenance}, {"limitation", reference.limitation}};
}

Json localJson(const DatabaseObservation& row)
{
    auto output = net::encode(row.observation);
    output.erase("identity");
    output.erase("sha256");
    output.erase("perceptual");
    output["event"] = eventJson(row.assessment);
    output["run"] = row.runId;
    output["agent"] = nullptr;
    return output;
}

Json remoteJson(const net::RemoteCheck& row)
{
    Json output = row.observation ? localJson({*row.observation, row.assessment, ""}) : Json{
        {"id", row.requestId}, {"reference", row.referenceId}, {"started_ms", row.sentMs},
        {"completed_ms", row.receivedMs}, {"exact", Json::array()}, {"visual", Json::array()},
        {"gaps", Json::array({{{"path", ""}, {"reason", row.failure}}})}, {"checked", false},
        {"interrupted", false}, {"event", eventJson(row.assessment)}};
    if (row.observation && row.observation->state != row.state()) {
        output["gaps"].push_back({{"path", ""}, {"reason", "Agent evidence time falls outside the request window."}});
    }
    output["state"] = net::stateName(row.state());
    output["agent"] = row.agentId;
    output["scope_id"] = row.stableScopeId();
    output["configuration"] = row.agentId + "/" + row.scope;
    output["policy"] = policyName(row.policy);
    output["run"] = nullptr;
    return output;
}

Json scopedReport(std::string_view id, std::string_view reference, VerificationPolicy policy, Json rows, bool saved)
{
    std::size_t absent = 0;
    std::size_t remaining = 0;
    std::size_t unknown = 0;
    std::int64_t started = net::lastEpoch;
    std::int64_t completed = 0;
    bool interrupted = false;
    for (const auto& row : rows) {
        started = std::min(started, row.at("started_ms").get<std::int64_t>());
        completed = std::max(completed, row.at("completed_ms").get<std::int64_t>());
        interrupted = interrupted || row.at("interrupted").get<bool>();
        if (row.at("state") == "VERIFIED_ABSENT") {
            ++absent;
        } else if (row.at("state") == "REMAINING") {
            ++remaining;
        } else {
            ++unknown;
        }
    }
    return {{"id", id}, {"reference", reference}, {"policy", policyName(policy)}, {"saved", saved},
            {"started_ms", rows.empty() ? Json(nullptr) : Json(started)},
            {"completed_ms", rows.empty() ? Json(nullptr) : Json(completed)},
            {"absent", absent}, {"remaining", remaining}, {"unknown", unknown},
            {"state", remaining ? "REMAINING" : unknown || rows.empty() ? "UNKNOWN" : "VERIFIED_ABSENT"},
            {"interrupted", interrupted},
            {"verified_scope_percent", rows.empty() ? Json(nullptr) :
                Json(100.0 * static_cast<double>(absent) / static_cast<double>(rows.size()))},
            {"scopes", std::move(rows)},
            {"limitations", "Live evidence applies only to these scopes, times and policy. Visual candidates require review. Files outside the authorized checks were unobserved."}};
}

Json lineage(const Json& rows)
{
    dsa::Graph graph;
    std::map<std::string, Json> nodes;
    auto edges = Json::array();
    bool truncated = false;
    auto node = [&](const std::string& id, const char* type, const std::string& label, const Json& detail) {
        if (nodes.size() >= 96 && nodes.count(id) == 0) {
            truncated = true;
            return false;
        }
        if (graph.addVertex(id)) {
            nodes.emplace(id, Json{{"id", id}, {"type", type}, {"label", label}, {"detail", detail}});
        }
        return true;
    };
    auto edge = [&](const std::string& first, const std::string& second, const char* relation) {
        if (graph.addEdge(first, second)) {
            edges.push_back({{"from", first}, {"to", second}, {"relation", relation}});
        }
    };
    for (const auto& row : rows) {
        const auto ref = row.at("reference").get<std::string>();
        const auto scope = row.at("scope_id").get<std::string>();
        const auto observation = "obs-" + row.at("id").get<std::string>();
        const auto state = row.at("state").get<std::string>();
        const auto event = row.at("event").at("type");
        const auto descriptor = Json{{"state", state}, {"time", row.at("completed_ms")},
                                     {"event", row.at("event")}, {"coverage_gaps", row.at("gaps").size()}};
        if (!node(ref, "reference", "Reference " + ref.substr(0, 8), Json{{"reference", ref}}) ||
            !node(scope, "scope", row.at("configuration").get<std::string>(), Json{{"scope", scope}}) ||
            !node(observation, event == "CONFIRMED_REAPPEARANCE" ? "reappearance" : "observation", state, descriptor)) {
            continue;
        }
        edge(ref, observation, "reference checked");
        edge(scope, observation, "observed in scope");
        for (const auto* kind : {"exact", "visual"}) {
            for (const auto& location : row.at(kind)) {
                const auto path = location.at("path").get<std::string>();
                const auto id = net::hex(scope, 64) ? observationDigest(scope + "/" + kind + "/" + path) : path;
                const bool exact = std::string_view(kind) == "exact";
                if (node(id, kind, path, location)) {
                    edge(observation, id, exact ? "exact match" : "possible visual match");
                }
            }
        }
    }
    auto ordered = Json::array();
    for (const auto& id : graph.breadthFirstAll()) {
        ordered.push_back(std::move(nodes.at(id)));
    }
    return {{"nodes", ordered}, {"edges", edges}, {"truncated", truncated}};
}

}  // namespace datarecall::dashboard
