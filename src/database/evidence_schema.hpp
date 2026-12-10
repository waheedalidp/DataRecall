#pragma once

#include <array>
#include <string_view>

namespace datarecall::db {

class SchemaObject {
public:
    std::string_view name;
    const char* sql;
};

inline constexpr int applicationId = 1146241847; // DRC7
inline constexpr int schemaVersion = 1;
inline constexpr std::array<SchemaObject, 15> schema{{
    {"schema_info", "CREATE TABLE schema_info(singleton INTEGER PRIMARY KEY CHECK(singleton=1),version INTEGER NOT NULL CHECK(version=1)) STRICT"},
    {"reference_records", R"(CREATE TABLE reference_records(
id TEXT PRIMARY KEY, name TEXT, sha256 TEXT NOT NULL CHECK(length(sha256)=64), perceptual TEXT,
algorithm TEXT NOT NULL, visual_requested INTEGER NOT NULL CHECK(visual_requested IN(0,1)),
size_hex TEXT NOT NULL CHECK(length(size_hex)=16), captured_ms INTEGER NOT NULL CHECK(captured_ms>=0),
provenance TEXT NOT NULL, original_path TEXT, limitation TEXT NOT NULL, UNIQUE(id,sha256)) STRICT)"},
    {"scopes", "CREATE TABLE scopes(id TEXT PRIMARY KEY CHECK(length(id)=64),configuration TEXT NOT NULL) STRICT"},
    {"runs", R"(CREATE TABLE runs(
id TEXT PRIMARY KEY, reference_id TEXT NOT NULL REFERENCES reference_records(id),
started_ms INTEGER NOT NULL CHECK(started_ms>=0), completed_ms INTEGER NOT NULL CHECK(completed_ms>=started_ms),
policy INTEGER NOT NULL CHECK(policy IN(0,1)), state INTEGER NOT NULL CHECK(state BETWEEN 0 AND 2),
interrupted INTEGER NOT NULL CHECK(interrupted IN(0,1)), source TEXT NOT NULL CHECK(source IN('verification','legacy')),
UNIQUE(id,reference_id,policy)) STRICT)"},
    {"observations", R"(CREATE TABLE observations(
seq INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE, run_id TEXT NOT NULL, reference_id TEXT NOT NULL, sha256 TEXT NOT NULL,
scope_id TEXT NOT NULL REFERENCES scopes(id), device_hex TEXT, object_hex TEXT, birth_seconds INTEGER, birth_nanos INTEGER,
ambiguous INTEGER NOT NULL CHECK(ambiguous IN(0,1)), policy INTEGER NOT NULL CHECK(policy IN(0,1)),
algorithm TEXT NOT NULL, perceptual TEXT, threshold INTEGER CHECK(threshold BETWEEN 0 AND 64),
started_ms INTEGER NOT NULL CHECK(started_ms>=0), completed_ms INTEGER NOT NULL CHECK(completed_ms>=started_ms),
state INTEGER NOT NULL CHECK(state BETWEEN 0 AND 2), checked INTEGER NOT NULL CHECK(checked IN(0,1)),
interrupted INTEGER NOT NULL CHECK(interrupted IN(0,1)),
FOREIGN KEY(reference_id,sha256) REFERENCES reference_records(id,sha256),
FOREIGN KEY(run_id,reference_id,policy) REFERENCES runs(id,reference_id,policy)) STRICT)"},
    {"exact_locations", R"(CREATE TABLE exact_locations(
observation_id TEXT NOT NULL REFERENCES observations(id), ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 255),
path TEXT NOT NULL, known INTEGER NOT NULL CHECK(known IN(0,1)), PRIMARY KEY(observation_id,ordinal)) STRICT)"},
    {"visual_locations", R"(CREATE TABLE visual_locations(
observation_id TEXT NOT NULL REFERENCES observations(id), ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 255),
path TEXT NOT NULL, known INTEGER NOT NULL CHECK(known IN(0,1)), distance INTEGER NOT NULL CHECK(distance BETWEEN 0 AND 64),
PRIMARY KEY(observation_id,ordinal)) STRICT)"},
    {"coverage_gaps", R"(CREATE TABLE coverage_gaps(
observation_id TEXT NOT NULL REFERENCES observations(id), ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 255),
path TEXT NOT NULL, reason TEXT NOT NULL, PRIMARY KEY(observation_id,ordinal)) STRICT)"},
    {"event_assessments", R"(CREATE TABLE event_assessments(
observation_id TEXT PRIMARY KEY REFERENCES observations(id), type INTEGER NOT NULL CHECK(type BETWEEN 0 AND 4),
explanation TEXT NOT NULL, absence_id TEXT REFERENCES observations(id), interval_start INTEGER, interval_end INTEGER,
evidence_gap INTEGER NOT NULL CHECK(evidence_gap IN(0,1)),
CHECK((type IN(0,1) AND absence_id IS NOT NULL AND interval_start IS NOT NULL AND interval_end IS NOT NULL AND interval_end>interval_start)
OR (type NOT IN(0,1) AND absence_id IS NULL AND interval_start IS NULL AND interval_end IS NULL))) STRICT)"},
    {"reference_fingerprint", "CREATE INDEX reference_fingerprint ON reference_records(sha256,id)"},
    {"reference_history", "CREATE INDEX reference_history ON observations(reference_id,seq)"},
    {"scope_history", "CREATE INDEX scope_history ON observations(scope_id,seq)"},
    {"reference_scope_history", "CREATE INDEX reference_scope_history ON observations(reference_id,scope_id,seq)"},
    {"run_history", "CREATE INDEX run_history ON observations(run_id,seq)"},
    {"unique_episode", "CREATE UNIQUE INDEX unique_episode ON event_assessments(absence_id,type) WHERE absence_id IS NOT NULL"}
}};

// The original schema_info row tracks the unchanged Phase 7 tables.
inline constexpr int remoteSchemaVersion = 2;
inline constexpr std::array<SchemaObject, 4> remoteSchema{{
    {"remote_evidence", R"(CREATE TABLE remote_evidence(
seq INTEGER PRIMARY KEY, request_id TEXT NOT NULL UNIQUE, agent_id TEXT NOT NULL, peer_pin TEXT NOT NULL,
scope_key TEXT NOT NULL, reference_id TEXT NOT NULL, sha256 TEXT NOT NULL,
sent_ms INTEGER NOT NULL CHECK(sent_ms>=0), received_ms INTEGER NOT NULL CHECK(received_ms>=sent_ms),
policy INTEGER NOT NULL CHECK(policy IN(0,1)), threshold INTEGER NOT NULL CHECK(threshold BETWEEN 0 AND 64),
observation_id TEXT UNIQUE, evidence TEXT, failure TEXT, assessment TEXT NOT NULL,
FOREIGN KEY(reference_id,sha256) REFERENCES reference_records(id,sha256),
CHECK((evidence IS NOT NULL AND failure IS NULL AND observation_id IS NOT NULL)
OR (evidence IS NULL AND failure IS NOT NULL AND observation_id IS NULL))) STRICT)"},
    {"remote_timeline", "CREATE INDEX remote_timeline ON remote_evidence(agent_id,scope_key,reference_id,seq)"},
    {"agent_replay", "CREATE TABLE agent_replay(request_id TEXT PRIMARY KEY, sent_ms INTEGER NOT NULL) STRICT"},
    {"agent_clock", "CREATE TABLE agent_clock(singleton INTEGER PRIMARY KEY CHECK(singleton=1), last_ms INTEGER NOT NULL) STRICT"}
}};

inline constexpr int reportSchemaVersion = 3;
inline constexpr std::array<SchemaObject, 2> reportSchema{{
    {"distributed_runs", "CREATE TABLE distributed_runs(seq INTEGER PRIMARY KEY, id TEXT NOT NULL UNIQUE CHECK(length(id)=32)) STRICT"},
    {"distributed_run_checks", R"(CREATE TABLE distributed_run_checks(
run_id TEXT NOT NULL REFERENCES distributed_runs(id), ordinal INTEGER NOT NULL CHECK(ordinal BETWEEN 0 AND 63),
request_id TEXT NOT NULL UNIQUE REFERENCES remote_evidence(request_id), PRIMARY KEY(run_id,ordinal)) STRICT)"}
}};

void checkEvidenceSchema(const class Connection& connection, bool requireRemote = false);

}  // namespace datarecall::db
