#include "remote_store.hpp"
#include "evidence_schema.hpp"
#include "sqlite_connection.hpp"

#include <set>
#include <stdexcept>

namespace datarecall::net {
namespace {

using db::Connection;
using db::Statement;
using db::Transaction;
constexpr std::int64_t allowableSkewMs = 2000;
constexpr std::size_t timelineLimit = 256;

constexpr auto columns =
    "SELECT request_id,agent_id,peer_pin,scope_key,reference_id,sha256,sent_ms,received_ms,"
    "policy,threshold,observation_id,evidence,failure,assessment FROM remote_evidence";

Json encodeAssessment(const EventAssessment& assessment)
{
    return {{"type", static_cast<int>(assessment.type)}, {"explanation", assessment.explanation},
            {"absence", assessment.absenceId ? Json(*assessment.absenceId) : Json(nullptr)},
            {"start", assessment.intervalStartMs ? Json(*assessment.intervalStartMs) : Json(nullptr)},
            {"end", assessment.intervalEndMs ? Json(*assessment.intervalEndMs) : Json(nullptr)},
            {"gap", assessment.evidenceGap}};
}

EventAssessment decodeAssessment(const std::string& encoded)
{
    const auto value = parse(encoded, 4096);
    fields(value, {"type", "explanation", "absence", "start", "end", "gap"});
    EventAssessment assessment;
    assessment.type = static_cast<HistoryEvent>(number(value.at("type"), 0, 4));
    assessment.explanation = stringField(value.at("explanation"), 1024);
    assessment.evidenceGap = flag(value.at("gap"));
    const bool episode = assessment.type == HistoryEvent::confirmedReappearance ||
                         assessment.type == HistoryEvent::possibleVisualReappearance;
    if (episode) {
        assessment.absenceId = stringField(value.at("absence"), 32);
        assessment.intervalStartMs = number(value.at("start"), 0, lastEpoch - 1);
        assessment.intervalEndMs = number(value.at("end"), *assessment.intervalStartMs + 1, lastEpoch);
        if (!hex(*assessment.absenceId, 32)) {
            throw std::runtime_error("Invalid persisted remote assessment");
        }
    } else if (!value.at("absence").is_null() || !value.at("start").is_null() || !value.at("end").is_null()) {
        throw std::runtime_error("Invalid persisted remote assessment");
    }
    return assessment;
}

RemoteCheck readCheck(const Statement& query)
{
    RemoteCheck entry;
    entry.requestId = query.text(0, 32);
    entry.agentId = query.text(1, 48);
    entry.peerPin = query.text(2, 64);
    entry.scope = query.text(3, 48);
    entry.referenceId = query.text(4, 32);
    entry.sha256 = query.text(5, 64);
    entry.sentMs = query.integer(6, 0, lastEpoch);
    entry.receivedMs = query.integer(7, entry.sentMs, lastEpoch);
    entry.policy = static_cast<VerificationPolicy>(query.integer(8, 0, 1));
    entry.threshold = static_cast<unsigned>(query.integer(9, 0, 64));
    if (!query.isNull(11)) {
        entry.observation = decode(parse(query.text(11, responseBytes), responseBytes));
        if (entry.observation->id != query.text(10, 32)) {
            throw std::runtime_error("Invalid persisted remote observation ID");
        }
    } else {
        entry.failure = query.text(12, 256);
    }
    entry.assessment = decodeAssessment(query.text(13, 4096));
    entry.validate();
    return entry;
}

bool plausibleClock(const RemoteCheck& entry) noexcept
{
    const auto& observed = *entry.observation;
    return observed.startedMs >= entry.sentMs - allowableSkewMs &&
           observed.completedMs <= entry.receivedMs + allowableSkewMs;
}

EventAssessment assess(const Connection& connection, const RemoteCheck& entry)
{
    EventAssessment uncertain;
    if (!entry.observation) {
        uncertain.explanation = "The coordinator did not receive validated observation evidence.";
        return uncertain;
    }
    if (!plausibleClock(entry)) {
        uncertain.explanation = "Agent timestamps fall outside the coordinator request window and clock tolerance.";
        return uncertain;
    }
    if (entry.observation->exact.empty() && entry.observation->visual.empty()) {
        uncertain.explanation = "This observation contains no matching candidate.";
        return uncertain;
    }

    const auto sql = std::string(columns) +
        " WHERE agent_id=? AND scope_key=? AND reference_id=? ORDER BY seq DESC LIMIT 257";
    Statement previous(connection, sql.c_str());
    previous.bind(1, entry.agentId);
    previous.bind(2, entry.scope);
    previous.bind(3, entry.referenceId);
    std::optional<RemoteCheck> row;
    std::int64_t newerStart = entry.sentMs;
    std::int64_t newerAgentStart = entry.observation->startedMs;
    bool ambiguous = false;
    bool lostContact = false;
    std::size_t visited = 0;
    auto result = assessObservation(*entry.observation, [&]() -> const Observation* {
        while (previous.row()) {
            row = readCheck(previous);
            if (++visited > timelineLimit || row->receivedMs >= newerStart ||
                row->peerPin != entry.peerPin || row->policy != entry.policy ||
                row->threshold != entry.threshold) {
                ambiguous = true;
                return nullptr;
            }
            newerStart = row->sentMs;
            if (!row->observation) {
                lostContact = true;
                continue;
            }
            if (!plausibleClock(*row) || row->observation->completedMs >= newerAgentStart) {
                ambiguous = true;
                return nullptr;
            }
            newerAgentStart = row->observation->startedMs;
            return &*row->observation;
        }
        return nullptr;
    });
    if (ambiguous) {
        uncertain.explanation = "Earlier remote evidence has an incompatible identity, time, policy, or exceeds the timeline limit.";
        return uncertain;
    }
    if (lostContact && result.absenceId) {
        result.evidenceGap = true;
        result.explanation += " A remote check between these observations produced no validated evidence.";
    }
    return result;
}

}  // namespace

VerificationState RemoteCheck::state() const noexcept
{
    if (!observation || (observation->state == VerificationState::verifiedAbsent && !plausibleClock(*this))) {
        return VerificationState::unknown;
    }
    return observation->state;
}

std::string RemoteCheck::stableScopeId() const
{
    return observationDigest("phase8/" + agentId + '/' + peerPin + '/' + scope);
}

void RemoteCheck::validate() const
{
    identifier(agentId);
    identifier(scope);
    if (!hex(requestId, 32) || !hex(peerPin, 64) || !hex(referenceId, 32) || !hex(sha256, 64) ||
        sentMs < 0 || receivedMs < sentMs || receivedMs > lastEpoch || threshold > 64 ||
        (policy != VerificationPolicy::exactOnly && policy != VerificationPolicy::exactAndVisual) ||
        (policy == VerificationPolicy::exactOnly && threshold != 0) ||
        (observation.has_value() != failure.empty()) || failure.size() > 256 ||
        failure.find('\0') != std::string::npos) {
        throw std::invalid_argument("Invalid remote check");
    }
    if (observation) {
        observation->validate();
        if (observation->referenceId != referenceId || observation->sha256 != sha256 ||
            observation->policy != policy ||
            (policy == VerificationPolicy::exactAndVisual && observation->threshold != threshold)) {
            throw std::invalid_argument("Remote evidence does not match the request");
        }
        std::set<std::string_view> locations;
        for (const auto* evidence : {&observation->exact, &observation->visual}) {
            for (const auto& match : *evidence) {
                if (!locations.insert(match.path).second) {
                    throw std::invalid_argument("Remote evidence contains a duplicate matching location");
                }
            }
        }
    }
}

RemoteStore::RemoteStore(std::filesystem::path file) : file_(std::move(file)) {}

void RemoteStore::migrate() const
{
    const Connection connection(file_, db::OpenMode::existing, {});
    Transaction transaction(connection);
    db::checkEvidenceSchema(connection);
    Statement version(connection, "PRAGMA user_version");
    if (version.row() && version.integer(0, 1, db::reportSchemaVersion) == db::schemaVersion) {
        for (const auto& table : db::remoteSchema) {
            connection.exec(table.sql);
        }
        connection.exec("PRAGMA user_version=2");
    }
    db::checkEvidenceSchema(connection, true);
    transaction.commit();
}

void RemoteStore::enableReports() const
{
    migrate();
    const Connection connection(file_, db::OpenMode::existing, {});
    Transaction transaction(connection);
    db::checkEvidenceSchema(connection, true);
    bool migrateReports = false;
    {
        Statement version(connection, "PRAGMA user_version");
        migrateReports = version.row() && version.integer(0, 2, db::reportSchemaVersion) == db::remoteSchemaVersion;
    }
    if (migrateReports) {
        for (const auto& table : db::reportSchema) {
            connection.exec(table.sql);
        }
        connection.exec("PRAGMA user_version=3");
    }
    db::checkEvidenceSchema(connection, true);
    transaction.commit();
}

bool RemoteStore::reserve(std::string_view requestId, std::int64_t sent, std::int64_t now) const
{
    if (!hex(requestId, 32) || now < 0 || now > lastEpoch - allowableSkewMs ||
        sent < now - requestAgeMs || sent > now + allowableSkewMs) {
        return false;
    }
    const Connection connection(file_, db::OpenMode::existing, {});
    Transaction transaction(connection);
    db::checkEvidenceSchema(connection, true);
    Statement clock(connection, "SELECT last_ms FROM agent_clock WHERE singleton=1");
    if (clock.row() && now < clock.integer(0, 0, lastEpoch)) {
        return false;
    }
    {
        Statement prune(connection, "DELETE FROM agent_replay WHERE sent_ms < ?");
        prune.bind(1, now - requestAgeMs);
        prune.done();
    }
    Statement count(connection, "SELECT count(*) FROM agent_replay");
    if (!count.row() || count.integer(0, 0, lastEpoch) >= 4096) {
        return false;
    }
    Statement insert(connection, "INSERT OR IGNORE INTO agent_replay VALUES(?,?)");
    insert.bind(1, requestId);
    insert.bind(2, sent);
    insert.done();
    const bool accepted = sqlite3_changes(connection.handle()) == 1;
    Statement advance(connection, "INSERT INTO agent_clock VALUES(1,?) ON CONFLICT(singleton) DO UPDATE SET last_ms=excluded.last_ms");
    advance.bind(1, now);
    advance.done();
    transaction.commit();
    return accepted;
}

void RemoteStore::append(std::vector<RemoteCheck>& reports, std::string_view runId) const
{
    if (reports.empty() || reports.size() > 64) {
        throw std::invalid_argument("Remote check batch must have 1 to 64 results");
    }
    if (!runId.empty() && !hex(runId, 32)) {
        throw std::invalid_argument("Invalid distributed run identifier");
    }
    const Connection connection(file_, db::OpenMode::existing, {});
    Transaction transaction(connection);
    db::checkEvidenceSchema(connection, true);
    Statement insert(connection,
        "INSERT INTO remote_evidence(request_id,agent_id,peer_pin,scope_key,reference_id,sha256,"
        "sent_ms,received_ms,policy,threshold,observation_id,evidence,failure,assessment) VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)");
    std::vector<EventAssessment> assessments;
    Statement existingObservation(connection, "SELECT 1 FROM remote_evidence WHERE observation_id=?");
    auto validated = reports;
    for (auto& report : validated) {
        report.validate();
        if (report.observation) {
            existingObservation.bind(1, report.observation->id);
            const bool replay = existingObservation.row();
            existingObservation.reset();
            if (replay) {
                report.observation.reset();
                report.failure = "Rejected a duplicate remote observation ID";
            }
        }
        assessments.push_back(assess(connection, report));
        insert.bind(1, report.requestId);
        insert.bind(2, report.agentId);
        insert.bind(3, report.peerPin);
        insert.bind(4, report.scope);
        insert.bind(5, report.referenceId);
        insert.bind(6, report.sha256);
        insert.bind(7, report.sentMs);
        insert.bind(8, report.receivedMs);
        insert.bind(9, static_cast<std::int64_t>(report.policy));
        insert.bind(10, report.threshold);
        if (report.observation) {
            const auto payload = encode(*report.observation).dump();
            if (payload.size() > responseBytes) {
                throw std::invalid_argument("Remote evidence exceeds the storage bound");
            }
            insert.bind(11, report.observation->id);
            insert.bind(12, payload);
            insert.bindNull(13);
        } else {
            insert.bindNull(11);
            insert.bindNull(12);
            insert.bind(13, report.failure);
        }
        insert.bind(14, encodeAssessment(assessments.back()).dump());
        insert.done();
        insert.reset();
    }
    if (!runId.empty()) {
        Statement run(connection, "INSERT INTO distributed_runs(id) VALUES(?)");
        run.bind(1, runId);
        run.done();
        Statement link(connection, "INSERT INTO distributed_run_checks(run_id,ordinal,request_id) VALUES(?,?,?)");
        const auto& first = validated.front();
        std::set<std::string> scopes;
        for (std::size_t i = 0; i < validated.size(); ++i) {
            const auto& row = validated[i];
            if (row.referenceId != first.referenceId || row.policy != first.policy ||
                row.threshold != first.threshold || !scopes.insert(row.stableScopeId()).second) {
                throw std::invalid_argument("Distributed run contains inconsistent evidence");
            }
            link.bind(1, runId);
            link.bind(2, static_cast<std::int64_t>(i));
            link.bind(3, row.requestId);
            link.done();
            link.reset();
        }
    }
    transaction.commit();
    for (std::size_t i = 0; i < reports.size(); ++i) {
        validated[i].assessment = std::move(assessments[i]);
    }
    reports = std::move(validated);
}

std::vector<RemoteCheck> RemoteStore::report(std::string_view runId) const
{
    if (!hex(runId, 32)) {
        throw std::invalid_argument("Invalid distributed run identifier");
    }
    const Connection connection(file_, db::OpenMode::existing, {});
    const Transaction transaction(connection, false);
    db::checkEvidenceSchema(connection, true);
    const auto sql = std::string(columns) +
        " WHERE request_id=(SELECT request_id FROM distributed_run_checks WHERE run_id=?1 AND ordinal=?2)";
    Statement count(connection, "SELECT count(*) FROM distributed_run_checks WHERE run_id=?");
    count.bind(1, runId);
    if (!count.row()) {
        throw std::runtime_error("Missing distributed report count");
    }
    const auto size = count.integer(0, 0, 64);
    Statement check(connection, sql.c_str());
    std::vector<RemoteCheck> rows;
    std::set<std::string> scopes;
    for (std::int64_t i = 0; i < size; ++i) {
        check.bind(1, runId);
        check.bind(2, i);
        if (!check.row()) {
            throw std::runtime_error("Incomplete distributed report evidence");
        }
        auto row = readCheck(check);
        if ((!rows.empty() && (row.referenceId != rows.front().referenceId || row.policy != rows.front().policy ||
                              row.threshold != rows.front().threshold)) ||
            !scopes.insert(row.stableScopeId()).second) {
            throw std::runtime_error("Inconsistent distributed report evidence");
        }
        rows.push_back(std::move(row));
        check.reset();
    }
    return rows;
}

std::optional<std::string> RemoteStore::latestReportId() const
{
    const Connection connection(file_, db::OpenMode::existing, {});
    const Transaction transaction(connection, false);
    db::checkEvidenceSchema(connection, true);
    Statement query(connection, "SELECT id FROM distributed_runs ORDER BY seq DESC LIMIT 1");
    if (!query.row()) {
        return std::nullopt;
    }
    const auto id = query.text(0, 32);
    if (!hex(id, 32)) {
        throw std::runtime_error("Invalid persisted distributed run identifier");
    }
    return id;
}

std::vector<RemoteCheck> RemoteStore::history(std::size_t limit, std::size_t offset) const
{
    if (limit == 0 || limit > 100 || offset > 1000000) {
        throw std::invalid_argument("Remote history page out of range");
    }
    const Connection connection(file_, db::OpenMode::existing, {});
    const Transaction transaction(connection, false);
    db::checkEvidenceSchema(connection, true);
    const auto sql = std::string(columns) + " ORDER BY seq DESC LIMIT ? OFFSET ?";
    Statement query(connection, sql.c_str());
    query.bind(1, static_cast<std::int64_t>(limit));
    query.bind(2, static_cast<std::int64_t>(offset));
    std::vector<RemoteCheck> output;
    while (query.row()) {
        output.push_back(readCheck(query));
    }
    return output;
}

}  // namespace datarecall::net
