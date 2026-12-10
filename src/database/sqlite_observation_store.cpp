#include "sqlite_observation_store.hpp"
#include "evidence_schema.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <map>
#include <stdexcept>
#include <utility>

namespace datarecall {
namespace {
using db::Connection;
using db::Statement;
using db::Transaction;

constexpr std::int64_t lastMs = 253402300799999LL;

[[noreturn]] void invalid()
{
    throw std::invalid_argument("Invalid SQLite evidence or request");
}

bool hexadecimal(std::string_view text, std::size_t length)
{
    return text.size() == length && std::all_of(text.begin(), text.end(), [](const char ch) {
        return (ch >= '0' && ch <= '9') || (ch >= 'a' && ch <= 'f');
    });
}

std::string hexWord(std::uint64_t value)
{
    constexpr char digits[] = "0123456789abcdef";
    std::string result(16, '0');
    for (auto pos = result.rbegin(); pos != result.rend(); ++pos) {
        *pos = digits[value & 15U];
        value >>= 4U;
    }
    return result;
}

std::uint64_t word(std::string_view value)
{
    if (!hexadecimal(value, 16)) {
        invalid();
    }
    std::uint64_t result = 0;
    const auto parsed = std::from_chars(value.data(), value.data() + value.size(), result, 16);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
        invalid();
    }
    return result;
}

std::optional<std::string> optionalText(const Statement& query, int column, std::size_t max)
{
    return query.isNull(column) ? std::nullopt : std::make_optional(query.text(column, max));
}

void bindOptional(Statement& statement, int column, const std::optional<std::string>& value)
{
    if (value) {
        statement.bind(column, *value);
    } else {
        statement.bindNull(column);
    }
}

void bindWord(Statement& statement, int column, const std::optional<std::uint64_t>& value)
{
    if (value) {
        statement.bind(column, hexWord(*value));
    } else {
        statement.bindNull(column);
    }
}

std::optional<std::uint64_t> optionalWord(const Statement& statement, int column)
{
    return statement.isNull(column) ? std::nullopt :
        std::make_optional(word(statement.text(column, 16)));
}

void bindNumber(Statement& statement, int column, const std::optional<std::int64_t>& value)
{
    if (value) {
        statement.bind(column, *value);
    } else {
        statement.bindNull(column);
    }
}

std::int64_t pragma(const Connection& connection, const char* sql)
{
    Statement query(connection, sql);
    if (!query.row()) {
        invalid();
    }
    return query.integer(0, 0, std::numeric_limits<int>::max());
}

void checkSchema(const Connection& connection, bool requireRemote = false)
{
    const auto revision = pragma(connection, "PRAGMA user_version");
    if (pragma(connection, "PRAGMA application_id") != db::applicationId ||
        (revision != db::schemaVersion && revision != db::remoteSchemaVersion &&
         revision != db::reportSchemaVersion) ||
        (requireRemote && revision < db::remoteSchemaVersion)) {
        throw std::runtime_error("Unrecognized DataRecall SQLite database or schema version");
    }
    std::map<std::string_view, std::string_view> expected;
    for (const auto& item : db::schema) {
        expected.emplace(item.name, item.sql);
    }
    if (revision >= db::remoteSchemaVersion) {
        for (const auto& item : db::remoteSchema) {
            expected.emplace(item.name, item.sql);
        }
    }
    if (revision >= db::reportSchemaVersion) {
        for (const auto& item : db::reportSchema) {
            expected.emplace(item.name, item.sql);
        }
    }
    Statement objects(connection, "SELECT name,sql FROM sqlite_schema WHERE sql IS NOT NULL LIMIT 22");
    while (objects.row()) {
        const auto name = objects.text(0, 128);
        const auto found = expected.find(name);
        if (found == expected.end() || objects.text(1, 8192) != found->second) {
            throw std::runtime_error("Unexpected DataRecall SQLite schema");
        }
        expected.erase(found);
    }
    if (!expected.empty()) {
        throw std::runtime_error("Incomplete DataRecall SQLite schema");
    }
    Statement version(connection, "SELECT version FROM schema_info WHERE singleton=1");
    if (!version.row() || version.integer(0, db::schemaVersion, db::schemaVersion) != db::schemaVersion) {
        throw std::runtime_error("Missing DataRecall SQLite schema version");
    }
}

void checkPage(const db::Limits& limits, std::size_t limit, std::size_t offset)
{
    if (limit == 0 || limit > limits.maxPageRows || offset > 1000000) {
        throw std::invalid_argument("Requested database page is out of range");
    }
}

constexpr auto referenceSelect =
    "SELECT id,name,sha256,perceptual,algorithm,visual_requested,size_hex,captured_ms,provenance,original_path,limitation FROM reference_records";

ReferenceRecord readReference(const Statement& query)
{
    ReferenceRecord value;
    value.id = query.text(0, 32);
    value.displayName = optionalText(query, 1, 256);
    value.sha256 = query.text(2, 64);
    value.perceptual = optionalWord(query, 3);
    value.perceptualAlgorithm = query.text(4, 64);
    value.visualRequested = query.integer(5, 0, 1) != 0;
    value.size = word(query.text(6, 16));
    value.capturedAtMs = query.integer(7, 0, lastMs);
    value.provenance = query.text(8, 64);
    value.originalLocation = optionalText(query, 9, 4096);
    value.limitation = query.text(10, 1024);
    value.validate();
    return value;
}

std::optional<ReferenceRecord> findReference(const Connection& connection, std::string_view id)
{
    const auto sql = std::string(referenceSelect) + " WHERE id=?1";
    Statement query(connection, sql.c_str());
    query.bind(1, id);
    return query.row() ? std::make_optional(readReference(query)) : std::nullopt;
}

std::optional<std::string> findScope(const Connection& connection, std::string_view id)
{
    Statement query(connection, "SELECT configuration FROM scopes WHERE id=?1");
    query.bind(1, id);
    if (!query.row()) {
        return std::nullopt;
    }
    auto configuration = query.text(0, 4096);
    if (configuration.find('\0') != std::string::npos || observationDigest(configuration) != id) {
        invalid();
    }
    return configuration;
}

void saveScope(const Connection& connection, const Observation& observation)
{
    Statement insert(connection, "INSERT INTO scopes VALUES(?1,?2) ON CONFLICT(id) DO NOTHING");
    insert.bind(1, observation.scopeId);
    insert.bind(2, observation.configuration);
    insert.done();
    const auto existing = findScope(connection, observation.scopeId);
    if (!existing || *existing != observation.configuration) {
        throw std::runtime_error("Conflicting storage scope identity");
    }
}

void saveRun(const Connection& connection, const VerificationRun& run, bool legacy)
{
    if (!hexadecimal(run.id, 32) || !hexadecimal(run.referenceId, 32) || run.startedMs < 0 ||
        run.startedMs > run.completedMs || run.completedMs > lastMs ||
        (run.policy != VerificationPolicy::exactOnly && run.policy != VerificationPolicy::exactAndVisual) ||
        (run.state != VerificationState::verifiedAbsent && run.state != VerificationState::unknown &&
         run.state != VerificationState::remaining)) {
        invalid();
    }
    Statement insert(connection, "INSERT INTO runs VALUES(?1,?2,?3,?4,?5,?6,?7,?8)");
    insert.bind(1, run.id);
    insert.bind(2, run.referenceId);
    insert.bind(3, run.startedMs);
    insert.bind(4, run.completedMs);
    insert.bind(5, static_cast<std::int64_t>(run.policy));
    insert.bind(6, static_cast<std::int64_t>(run.state));
    insert.bind(7, static_cast<std::int64_t>(run.interrupted));
    insert.bind(8, std::string_view(legacy ? "legacy" : "verification"));
    insert.done();
}

void saveMatches(const Connection& connection, const Observation& record, bool visual)
{
    Statement insert(connection, visual ? "INSERT INTO visual_locations VALUES(?1,?2,?3,?4,?5)"
                                       : "INSERT INTO exact_locations VALUES(?1,?2,?3,?4)");
    std::int64_t ordinal = 0;
    for (const auto& match : visual ? record.visual : record.exact) {
        insert.bind(1, record.id);
        insert.bind(2, ordinal++);
        insert.bind(3, match.path);
        insert.bind(4, static_cast<std::int64_t>(match.known));
        if (visual) {
            insert.bind(5, static_cast<std::int64_t>(*match.distance));
        }
        insert.done();
        insert.reset();
    }
}

void saveObservation(const Connection& connection, const Observation& record,
                     std::string_view runId, const EventAssessment& event)
{
    Statement insert(connection, R"(INSERT INTO observations(
id,run_id,reference_id,sha256,scope_id,device_hex,object_hex,birth_seconds,birth_nanos,ambiguous,
policy,algorithm,perceptual,threshold,started_ms,completed_ms,state,checked,interrupted)
VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11,?12,?13,?14,?15,?16,?17,?18,?19))");
    insert.bind(1, record.id);
    insert.bind(2, runId);
    insert.bind(3, record.referenceId);
    insert.bind(4, record.sha256);
    insert.bind(5, record.scopeId);
    if (record.identity) {
        insert.bind(6, hexWord(record.identity->device));
        insert.bind(7, hexWord(record.identity->object));
    } else {
        insert.bindNull(6);
        insert.bindNull(7);
    }
    if (record.identity && record.identity->birth) {
        insert.bind(8, record.identity->birth->seconds);
        insert.bind(9, record.identity->birth->nanoseconds);
    } else {
        insert.bindNull(8);
        insert.bindNull(9);
    }
    insert.bind(10, static_cast<std::int64_t>(record.identityAmbiguous));
    insert.bind(11, static_cast<std::int64_t>(record.policy));
    insert.bind(12, record.algorithm);
    bindWord(insert, 13, record.perceptual);
    if (record.threshold) {
        insert.bind(14, static_cast<std::int64_t>(*record.threshold));
    } else {
        insert.bindNull(14);
    }
    insert.bind(15, record.startedMs);
    insert.bind(16, record.completedMs);
    insert.bind(17, static_cast<std::int64_t>(record.state));
    insert.bind(18, static_cast<std::int64_t>(record.checked));
    insert.bind(19, static_cast<std::int64_t>(record.interrupted));
    insert.done();
    saveMatches(connection, record, false);
    saveMatches(connection, record, true);

    Statement gaps(connection, "INSERT INTO coverage_gaps VALUES(?1,?2,?3,?4)");
    std::int64_t ordinal = 0;
    for (const auto& gap : record.gaps) {
        gaps.bind(1, record.id);
        gaps.bind(2, ordinal++);
        gaps.bind(3, gap.path);
        gaps.bind(4, gap.reason);
        gaps.done();
        gaps.reset();
    }
    Statement events(connection, "INSERT INTO event_assessments VALUES(?1,?2,?3,?4,?5,?6,?7)");
    events.bind(1, record.id);
    events.bind(2, static_cast<std::int64_t>(event.type));
    events.bind(3, event.explanation);
    bindOptional(events, 4, event.absenceId);
    bindNumber(events, 5, event.intervalStartMs);
    bindNumber(events, 6, event.intervalEndMs);
    events.bind(7, static_cast<std::int64_t>(event.evidenceGap));
    events.done();
}

constexpr auto observationSelect = R"(SELECT o.id,o.reference_id,o.sha256,o.scope_id,s.configuration,
o.device_hex,o.object_hex,o.birth_seconds,o.birth_nanos,o.ambiguous,o.policy,o.algorithm,o.perceptual,o.threshold,
o.started_ms,o.completed_ms,o.state,o.checked,o.interrupted,o.run_id,ref.sha256,run.reference_id,run.policy,
run.started_ms,run.completed_ms
FROM observations o LEFT JOIN scopes s ON s.id=o.scope_id
LEFT JOIN reference_records ref ON ref.id=o.reference_id LEFT JOIN runs run ON run.id=o.run_id)";

std::vector<ObservedLocation> readMatches(const Connection& connection, std::string_view id, bool visual)
{
    Statement query(connection, visual
        ? "SELECT path,known,distance,ordinal FROM visual_locations WHERE observation_id=?1 ORDER BY ordinal LIMIT 257"
        : "SELECT path,known,NULL,ordinal FROM exact_locations WHERE observation_id=?1 ORDER BY ordinal LIMIT 257");
    query.bind(1, id);
    std::vector<ObservedLocation> matches;
    while (query.row()) {
        const auto ordinal = query.integer(3, 0, 255);
        if (ordinal != static_cast<std::int64_t>(matches.size())) {
            invalid();
        }
        ObservedLocation match{query.text(0, 4096), query.integer(1, 0, 1) != 0, {}};
        if (visual) {
            match.distance = static_cast<unsigned>(query.integer(2, 0, 64));
        }
        matches.push_back(std::move(match));
    }
    return matches;
}

Observation readObservation(const Connection& connection, const Statement& query)
{
    Observation record;
    record.id = query.text(0, 32);
    record.referenceId = query.text(1, 32);
    record.sha256 = query.text(2, 64);
    record.scopeId = query.text(3, 64);
    record.configuration = query.text(4, 4096);
    const auto device = optionalWord(query, 5);
    const auto object = optionalWord(query, 6);
    if (device && object) {
        record.identity = DirectoryIdentity{*device, *object, {}};
        if (!query.isNull(7)) {
            record.identity->birth = FileTimestamp{
                query.integer(7, std::numeric_limits<std::int64_t>::min(), std::numeric_limits<std::int64_t>::max()),
                static_cast<std::int32_t>(query.integer(8, 0, 999999999))};
        } else if (!query.isNull(8)) {
            invalid();
        }
    } else if (device || object || !query.isNull(7) || !query.isNull(8)) {
        invalid();
    }
    record.identityAmbiguous = query.integer(9, 0, 1) != 0;
    record.policy = static_cast<VerificationPolicy>(query.integer(10, 0, 1));
    record.algorithm = query.text(11, 64);
    record.perceptual = optionalWord(query, 12);
    if (!query.isNull(13)) {
        record.threshold = static_cast<unsigned>(query.integer(13, 0, 64));
    }
    record.startedMs = query.integer(14, 0, lastMs);
    record.completedMs = query.integer(15, record.startedMs, lastMs);
    record.state = static_cast<VerificationState>(query.integer(16, 0, 2));
    record.checked = query.integer(17, 0, 1) != 0;
    record.interrupted = query.integer(18, 0, 1) != 0;
    if (!hexadecimal(query.text(19, 32), 32) || query.text(20, 64) != record.sha256 ||
        query.text(21, 32) != record.referenceId ||
        query.integer(22, 0, 1) != static_cast<std::int64_t>(record.policy) ||
        query.integer(23, 0, record.startedMs) > record.startedMs ||
        query.integer(24, record.completedMs, lastMs) < record.completedMs) {
        invalid();
    }
    record.exact = readMatches(connection, record.id, false);
    record.visual = readMatches(connection, record.id, true);
    Statement gaps(connection, "SELECT path,reason,ordinal FROM coverage_gaps WHERE observation_id=?1 ORDER BY ordinal LIMIT 257");
    gaps.bind(1, record.id);
    while (gaps.row()) {
        if (gaps.integer(2, 0, 255) != static_cast<std::int64_t>(record.gaps.size())) {
            invalid();
        }
        record.gaps.push_back({gaps.text(0, 4096), gaps.text(1, 1024)});
    }
    record.validate();
    return record;
}

EventAssessment readEvent(const Connection& connection, const Observation& record)
{
    Statement query(connection, R"(SELECT e.type,e.explanation,e.absence_id,e.interval_start,e.interval_end,e.evidence_gap,
a.state,a.reference_id,a.sha256,a.scope_id,a.policy,a.started_ms,a.completed_ms
FROM event_assessments e LEFT JOIN observations a ON a.id=e.absence_id WHERE e.observation_id=?1)");
    query.bind(1, record.id);
    if (!query.row()) {
        invalid();
    }
    EventAssessment event;
    event.type = static_cast<HistoryEvent>(query.integer(0, 0, 4));
    event.explanation = query.text(1, 1024);
    event.absenceId = optionalText(query, 2, 32);
    event.evidenceGap = query.integer(5, 0, 1) != 0;
    const bool confirmed = event.type == HistoryEvent::confirmedReappearance;
    const bool possible = event.type == HistoryEvent::possibleVisualReappearance;
    if (confirmed || possible) {
        if (!event.absenceId || !hexadecimal(*event.absenceId, 32) ||
            (confirmed && record.exact.empty()) ||
            (possible && (!record.exact.empty() || record.visual.empty()))) {
            invalid();
        }
        event.intervalStartMs = query.integer(3, 0, record.startedMs);
        event.intervalEndMs = query.integer(4, record.completedMs, record.completedMs);
        if (query.integer(6, 0, 2) != static_cast<std::int64_t>(VerificationState::verifiedAbsent) ||
            query.text(7, 32) != record.referenceId || query.text(8, 64) != record.sha256 ||
            query.text(9, 64) != record.scopeId ||
            query.integer(10, 0, 1) != static_cast<std::int64_t>(record.policy) ||
            query.integer(11, 0, record.startedMs) != *event.intervalStartMs ||
            query.integer(12, 0, lastMs) >= record.startedMs) {
            invalid();
        }
    } else if (event.absenceId || !query.isNull(3) || !query.isNull(4) ||
               ((event.type == HistoryEvent::firstDiscovery || event.type == HistoryEvent::stillPresent) &&
                record.exact.empty())) {
        invalid();
    }
    if (event.explanation.empty() || event.explanation.find('\0') != std::string::npos) {
        invalid();
    }
    return event;
}

EventAssessment assessNew(const Connection& connection, const Observation& current,
                          std::size_t limit)
{
    const auto sql = std::string(observationSelect) +
        " WHERE o.reference_id=?1 AND o.scope_id=?2 ORDER BY o.seq DESC LIMIT ?3";
    Statement past(connection, sql.c_str());
    past.bind(1, current.referenceId);
    past.bind(2, current.scopeId);
    past.bind(3, static_cast<std::int64_t>(limit + 1));
    std::optional<Observation> previous;
    std::size_t count = 0;
    return assessObservation(current, [&]() -> const Observation* {
        if (!past.row()) {
            return nullptr;
        }
        if (++count > limit) {
            throw std::runtime_error("Timeline comparison limit reached. Increase the configured limit");
        }
        previous = readObservation(connection, past);
        return &*previous;
    });
}

}  // namespace

SQLiteObservationStore::SQLiteObservationStore(std::filesystem::path file, db::Limits limits)
    : file_(std::move(file)), limits_(limits)
{
    limits_.validate();
}

void db::checkEvidenceSchema(const Connection& connection, bool requireRemote)
{
    checkSchema(connection, requireRemote);
}

void SQLiteObservationStore::initialize() const
{
    const Connection connection(file_, db::OpenMode::initialize, limits_);
    Transaction transaction(connection);
    if (connection.created()) {
        for (const auto& item : db::schema) {
            connection.exec(item.sql);
        }
        connection.exec("INSERT INTO schema_info VALUES(1,1)");
        connection.exec("PRAGMA application_id=1146241847");
        connection.exec("PRAGMA user_version=1");
    }
    checkSchema(connection);
    transaction.commit();
}

void SQLiteObservationStore::saveReference(const ReferenceRecord& value) const
{
    value.validate();
    const Connection connection(file_, db::OpenMode::existing, limits_);
    Transaction transaction(connection);
    checkSchema(connection);
    if (findReference(connection, value.id)) {
        throw std::invalid_argument("A reference with that ID already exists. Existing evidence was preserved");
    }
    Statement insert(connection, "INSERT INTO reference_records VALUES(?1,?2,?3,?4,?5,?6,?7,?8,?9,?10,?11)");
    insert.bind(1, value.id);
    bindOptional(insert, 2, value.displayName);
    insert.bind(3, value.sha256);
    bindWord(insert, 4, value.perceptual);
    insert.bind(5, value.perceptualAlgorithm);
    insert.bind(6, static_cast<std::int64_t>(value.visualRequested));
    insert.bind(7, hexWord(value.size));
    insert.bind(8, value.capturedAtMs);
    insert.bind(9, value.provenance);
    bindOptional(insert, 10, value.originalLocation);
    insert.bind(11, value.limitation);
    insert.done();
    transaction.commit();
}

std::optional<ReferenceRecord> SQLiteObservationStore::reference(std::string_view id) const
{
    if (!hexadecimal(id, 32)) {
        invalid();
    }
    const Connection connection(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(connection, false);
    checkSchema(connection);
    return findReference(connection, id);
}

std::vector<ReferenceRecord> SQLiteObservationStore::references(
    std::size_t limit, std::size_t offset, std::optional<std::string_view> sha256) const
{
    checkPage(limits_, limit, offset);
    if (sha256 && !hexadecimal(*sha256, 64)) {
        invalid();
    }
    const Connection connection(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(connection, false);
    checkSchema(connection);
    const auto sql = std::string(referenceSelect) + (sha256 ? " WHERE sha256=?3" : "") +
        " ORDER BY id LIMIT ?1 OFFSET ?2";
    Statement query(connection, sql.c_str());
    query.bind(1, static_cast<std::int64_t>(limit));
    query.bind(2, static_cast<std::int64_t>(offset));
    if (sha256) {
        query.bind(3, *sha256);
    }
    std::vector<ReferenceRecord> records;
    while (query.row()) {
        records.push_back(readReference(query));
    }
    return records;
}

std::size_t SQLiteObservationStore::referenceCount() const
{
    const Connection connection(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(connection, false);
    checkSchema(connection);
    Statement query(connection, "SELECT count(*) FROM reference_records");
    if (!query.row()) {
        invalid();
    }
    return static_cast<std::size_t>(query.integer(0, 0, std::numeric_limits<int>::max()));
}

std::optional<std::string> SQLiteObservationStore::scope(std::string_view id) const
{
    if (!hexadecimal(id, 64)) {
        invalid();
    }
    const Connection connection(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(connection, false);
    checkSchema(connection);
    return findScope(connection, id);
}

std::vector<DatabaseObservation> SQLiteObservationStore::history(const DatabasePage& page,
                                                                 bool eventsOnly) const
{
    checkPage(limits_, page.limit, page.offset);
    if ((page.referenceId && !hexadecimal(*page.referenceId, 32)) ||
        (page.scopeId && !hexadecimal(*page.scopeId, 64)) ||
        (page.runId && !hexadecimal(*page.runId, 32))) {
        invalid();
    }
    const Connection connection(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(connection, false);
    checkSchema(connection);
    auto sql = std::string(observationSelect) + " WHERE 1=1";
    if (page.referenceId) {
        sql += " AND o.reference_id=?3";
    }
    if (page.scopeId) {
        sql += " AND o.scope_id=?4";
    }
    if (page.runId) {
        sql += " AND o.run_id=?5";
    }
    if (eventsOnly) {
        sql += " AND EXISTS(SELECT 1 FROM event_assessments e WHERE e.observation_id=o.id AND e.type IN(0,1))";
    }
    sql += page.newestFirst ? " ORDER BY o.seq DESC LIMIT ?1 OFFSET ?2" : " ORDER BY o.seq LIMIT ?1 OFFSET ?2";
    Statement query(connection, sql.c_str());
    query.bind(1, static_cast<std::int64_t>(page.limit));
    query.bind(2, static_cast<std::int64_t>(page.offset));
    if (page.referenceId) {
        query.bind(3, *page.referenceId);
    }
    if (page.scopeId) {
        query.bind(4, *page.scopeId);
    }
    if (page.runId) {
        query.bind(5, *page.runId);
    }
    std::vector<DatabaseObservation> result;
    std::optional<std::int64_t> adjacent;
    while (query.row()) {
        auto record = readObservation(connection, query);
        if (adjacent && (page.newestFirst ? record.completedMs > *adjacent : record.startedMs < *adjacent)) {
            invalid();
        }
        adjacent = page.newestFirst ? record.startedMs : record.completedMs;
        auto event = readEvent(connection, record);
        result.push_back({std::move(record), std::move(event), query.text(19, 32)});
    }
    return result;
}

std::vector<Observation> SQLiteObservationStore::load() const
{
    const Connection connection(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(connection, false);
    checkSchema(connection);
    const auto sql = std::string(observationSelect) + " ORDER BY o.seq LIMIT ?1";
    Statement query(connection, sql.c_str());
    query.bind(1, static_cast<std::int64_t>(limits_.maxLoadRows + 1));
    std::vector<Observation> result;
    while (query.row()) {
        if (result.size() == limits_.maxLoadRows) {
            throw std::runtime_error("Database snapshot limit exceeded. Use paginated history");
        }
        result.push_back(readObservation(connection, query));
    }
    validateAppend({}, result);
    return result;
}

std::vector<EventAssessment> SQLiteObservationStore::append(const std::vector<Observation>& added) const
{
    return appendBatch(std::nullopt, added);
}

std::vector<EventAssessment> SQLiteObservationStore::appendRun(const VerificationRun& run,
                                                               const std::vector<Observation>& added) const
{
    if (added.empty()) {
        throw std::invalid_argument("A verification run requires at least one observation");
    }
    return appendBatch(run, added);
}

std::vector<EventAssessment> SQLiteObservationStore::appendBatch(
    const std::optional<VerificationRun>& run, const std::vector<Observation>& added) const
{
    if (added.empty()) {
        return {};
    }
    if (added.size() > limits_.maxBatch) {
        throw std::invalid_argument("SQLite observation batch limit exceeded");
    }
    validateAppend({}, added);
    const Connection connection(file_, db::OpenMode::existing, limits_);
    Transaction transaction(connection);
    checkSchema(connection);
    {
        Statement latest(connection, "SELECT completed_ms FROM observations ORDER BY seq DESC LIMIT 1");
        if (latest.row() && added.front().startedMs < latest.integer(0, 0, lastMs)) {
            throw std::invalid_argument("History time moved backwards or observations overlap");
        }
    }
    if (run) {
        saveRun(connection, *run, false);
    }
    std::vector<EventAssessment> events;
    for (const auto& record : added) {
        const auto ref = findReference(connection, record.referenceId);
        if (!ref || ref->sha256 != record.sha256 ||
            (record.policy == VerificationPolicy::exactAndVisual &&
             (ref->perceptualAlgorithm != record.algorithm || ref->perceptual != record.perceptual))) {
            throw std::invalid_argument("Import the matching reference first. Reference evidence differs or is absent");
        }
        Statement duplicate(connection, "SELECT 1 FROM observations WHERE id=?1");
        duplicate.bind(1, record.id);
        if (duplicate.row()) {
            throw std::invalid_argument("Duplicate observation ID");
        }
        std::string runId;
        if (run) {
            if (record.referenceId != run->referenceId || record.policy != run->policy ||
                record.startedMs < run->startedMs || record.completedMs > run->completedMs) {
                invalid();
            }
            runId = run->id;
        } else {
            runId = newObservationId();
            saveRun(connection, {runId, record.referenceId, record.startedMs, record.completedMs,
                                 record.policy, record.state, record.interrupted}, true);
        }
        saveScope(connection, record);
        auto event = assessNew(connection, record, limits_.maxTimelineRows);
        saveObservation(connection, record, runId, event);
        events.push_back(std::move(event));
    }
    transaction.commit();
    return events;
}

void SQLiteObservationStore::backup(const std::filesystem::path& newFile) const
{
    const Connection source(file_, db::OpenMode::existing, limits_);
    const Transaction transaction(source, false);
    checkSchema(source);
    const Connection destination(newFile, db::OpenMode::fresh, limits_);
    sqlite3_backup* copy = sqlite3_backup_init(destination.handle(), "main", source.handle(), "main");
    if (!copy) {
        destination.check(sqlite3_errcode(destination.handle()));
        throw std::runtime_error("Could not start SQLite backup");
    }
    const auto step = sqlite3_backup_step(copy, -1);
    const auto result = sqlite3_backup_finish(copy);
    if (step != SQLITE_DONE) {
        destination.check(step);
    }
    destination.check(result);
    checkSchema(destination);
}

}  // namespace datarecall
