#include "evidence_schema.hpp"
#include "remote_store.hpp"
#include "sqlite_observation_store.hpp"
#include "check.hpp"

#include <filesystem>
#include <stdexcept>

namespace {

namespace fs = std::filesystem;
using namespace datarecall;
using namespace datarecall::net;

template<class Operation>
bool rejects(const Operation& operation)
{
    try {
        operation();
    } catch (const std::exception&) {
        return true;
    }
    return false;
}

class Fixture {
public:
    explicit Fixture(const fs::path& root) : directory(root / ("phase8-store-" + newObservationId()))
    {
        if (!fs::create_directory(directory)) {
            throw std::runtime_error("Could not create test directory");
        }
#ifndef _WIN32
        fs::permissions(directory, fs::perms::owner_all, fs::perm_options::replace);
#endif
    }

    ~Fixture()
    {
        std::error_code error;
        fs::remove_all(directory, error);
    }

    fs::path directory;
};

ReferenceRecord reference()
{
    ReferenceRecord value;
    value.id = newObservationId();
    value.sha256 = std::string(64, 'a');
    value.provenance = "guarded-local-file";
    return value;
}

RemoteCheck result(const ReferenceRecord& ref, std::int64_t time, std::string pin, bool exact)
{
    RemoteCheck value;
    value.requestId = newObservationId();
    value.agentId = "synthetic-agent";
    value.scope = "shared";
    value.peerPin = std::move(pin);
    value.referenceId = ref.id;
    value.sha256 = ref.sha256;
    value.sentMs = time;
    value.receivedMs = time + 5;
    Observation observation;
    observation.id = newObservationId();
    observation.referenceId = ref.id;
    observation.sha256 = ref.sha256;
    observation.configuration = "local:/synthetic/shared";
    observation.scopeId = observationDigest(observation.configuration);
    observation.identity = DirectoryIdentity{1, 1, std::nullopt};
    observation.startedMs = time + 1;
    observation.completedMs = time + 2;
    observation.checked = true;
    observation.state = exact ? VerificationState::remaining : VerificationState::verifiedAbsent;
    if (exact) {
        observation.exact.push_back({"/synthetic/shared/copy", false, {}});
    }
    value.observation = std::move(observation);
    return value;
}

int test(const fs::path& root)
{
    const Fixture fixture(root);
    const auto file = fixture.directory / "evidence.sqlite3";
    const SQLiteObservationStore local(file);
    local.initialize();
    const auto ref = reference();
    local.saveReference(ref);
    const auto historical = result(ref, 300000, std::string(64, 'b'), false);
    local.append({*historical.observation});
    const RemoteStore remote(file);
    CHECK(rejects([&] { remote.history(); }));
    {
        const db::Connection connection(file, db::OpenMode::existing, {});
        connection.exec("CREATE TABLE unexpected(id INTEGER)");
        CHECK(rejects([&] { remote.migrate(); }));
        {
            db::Statement version(connection, "PRAGMA user_version");
            CHECK(version.row());
            CHECK(version.integer(0, 1, 2) == 1);
        }
        connection.exec("DROP TABLE unexpected");
    }
    remote.migrate();
    remote.migrate();
    CHECK(remote.history().empty());
    CHECK(local.reference(ref.id)->sha256 == ref.sha256);
    CHECK(local.load().front().id == historical.observation->id);

    const auto pin = std::string(64, 'b');
    const auto nonce = newObservationId();
    CHECK(remote.reserve(nonce, 100000, 100000));
    CHECK(!RemoteStore(file).reserve(nonce, 100000, 100001));
    CHECK(!remote.reserve(newObservationId(), 99999, 99999));
    CHECK(!remote.reserve(newObservationId(), 1, 100001));
    CHECK(remote.reserve(newObservationId(), 160001, 160001));
    CHECK(!remote.reserve(nonce, 100000, 160001));
    CHECK(rejects([] { parse(R"({"x":1,"x":2})", 100); }));
    CHECK(rejects([] { parse(std::string(20, '[') + "0" + std::string(20, ']'), 100); }));
    CHECK(rejects([] { version(Json(2)); }));
    auto receivedMismatch = result(ref, 190000, pin, true);
    receivedMismatch.observation->referenceId = newObservationId();
    CHECK(rejects([&] { receivedMismatch.validate(); }));
    CHECK(rejects([] { number(Json(-1), 0, 10); }));

    auto absent = result(ref, 200000, pin, false);
    auto exact = result(ref, 200050, pin, true);
    CHECK(decode(encode(*exact.observation)).exact.front().path == exact.observation->exact.front().path);
    auto incomplete = result(ref, 200020, pin, false);
    incomplete.observation.reset();
    incomplete.failure = "Transport failed";
    std::vector<RemoteCheck> batch{absent, incomplete, exact};
    remote.append(batch);
    CHECK(batch.back().assessment.type == HistoryEvent::confirmedReappearance);
    CHECK(batch.back().assessment.evidenceGap);
    CHECK(batch.back().assessment.absenceId == absent.observation->id);

    auto overlap = result(ref, 200053, pin, true);
    auto delayed = result(ref, 200070, pin, true);
    delayed.observation->startedMs -= 3000;
    delayed.observation->completedMs -= 3000;
    auto lateAbsence = result(ref, 200080, pin, false);
    lateAbsence.observation->startedMs -= 3000;
    lateAbsence.observation->completedMs -= 3000;
    CHECK(lateAbsence.state() == VerificationState::unknown);
    CHECK(delayed.state() == VerificationState::remaining);
    auto replay = result(ref, 200100, pin, true);
    replay.observation->id = exact.observation->id;
    auto replaced = result(ref, 200130, std::string(64, 'c'), true);
    CHECK(replaced.stableScopeId() != absent.stableScopeId());
    CHECK(absent.stableScopeId() == exact.stableScopeId());
    replaced.observation->interrupted = true;
    replaced.observation->gaps.push_back({{}, "Cancelled"});
    std::vector<RemoteCheck> following{overlap, delayed, replay, replaced};
    remote.append(following);
    CHECK(following.at(0).assessment.type == HistoryEvent::insufficientEvidence);
    CHECK(following.at(1).assessment.type == HistoryEvent::insufficientEvidence);
    CHECK(following.at(2).state() == VerificationState::unknown);
    CHECK(following.at(3).assessment.type == HistoryEvent::insufficientEvidence);
    CHECK(following.at(3).state() == VerificationState::remaining);
    CHECK(RemoteStore(file).history(2, 1).size() == 2);
    CHECK(rejects([&] { remote.history(101); }));

    auto other = result(ref, 200150, pin, true);
    other.observation->identity->object = 2;
    auto duplicate = result(ref, 200200, pin, true);
    duplicate.requestId = other.requestId;
    std::vector<RemoteCheck> duplicates{other, duplicate};
    const auto before = remote.history().size();
    CHECK(rejects([&] { remote.append(duplicates); }));
    CHECK(remote.history().size() == before);
    auto notImported = result(reference(), 200250, pin, true);
    std::vector<RemoteCheck> badForeignKey{other, notImported};
    CHECK(rejects([&] { remote.append(badForeignKey); }));
    CHECK(remote.history().size() == before);

    remote.enableReports();
    CHECK(remote.history().size() == before);
    CHECK(!remote.latestReportId());
    auto groupedFirst = result(ref, 200300, pin, true);
    auto groupedSecond = result(ref, 200320, pin, false);
    groupedSecond.scope = "other";
    const auto runId = newObservationId();
    std::vector<RemoteCheck> grouped{groupedFirst, groupedSecond};
    remote.append(grouped, runId);
    CHECK(remote.latestReportId() == runId);
    CHECK(remote.report(runId).at(1).requestId == groupedSecond.requestId);
    CHECK(rejects([&] { remote.append(grouped, runId); }));
    auto mixed = result(reference(), 200350, pin, true);
    auto valid = result(ref, 200360, pin, false);
    std::vector<RemoteCheck> malformed{valid, mixed};
    const auto failedId = newObservationId();
    CHECK(rejects([&] { remote.append(malformed, failedId); }));
    CHECK(remote.report(failedId).empty());
    CHECK(remote.history().size() == before + 2);

    const auto backup = fixture.directory / "backup.sqlite3";
    local.backup(backup);
    CHECK(RemoteStore(backup).history().size() == before + 2);
    CHECK(RemoteStore(backup).report(runId).size() == 2);
    return 0;
}

}  // namespace

int main(int argc, char* argv[])
{
    if (argc != 2) {
        return 1;
    }
    return test(fs::u8path(argv[1]));
}
