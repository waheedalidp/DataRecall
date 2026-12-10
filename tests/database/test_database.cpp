#include "check.hpp"
#include "database_fixture.hpp"
#include "sqlite_observation_store.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

using namespace datarecall;
namespace fs = std::filesystem;

namespace {
template <typename Operation>
bool rejects(Operation operation)
{
    try {
        operation();
        return false;
    } catch (const std::exception&) {
        return true;
    }
}

bool sameEvent(const EventAssessment& first, const EventAssessment& second)
{
    return first.type == second.type && first.explanation == second.explanation &&
           first.absenceId == second.absenceId && first.intervalStartMs == second.intervalStartMs &&
           first.intervalEndMs == second.intervalEndMs && first.evidenceGap == second.evidenceGap;
}
}  // namespace

int main()
{
    const database_test::Fixture fixture;
    const auto path = fixture.directory / "evidence.sqlite3";
    const SQLiteObservationStore store(path);
    CHECK(rejects([&] { static_cast<void>(store.load()); }));
    store.initialize();
    store.initialize();
    CHECK(SQLiteObservationStore(path).load().empty());

    const auto ref = database_test::reference();
    store.saveReference(ref);
    CHECK(store.reference(ref.id)->displayName == ref.displayName);
    CHECK(store.reference(ref.id)->size == UINT64_MAX);
    CHECK(rejects([&] { store.saveReference(ref); }));
    auto conflicting = ref;
    conflicting.sha256 = std::string(64, '8');
    CHECK(rejects([&] { store.saveReference(conflicting); }));
    auto another = ref;
    another.id = std::string(32, 'c');
    another.visualRequested = true;
    another.perceptual = UINT64_MAX;
    another.perceptualAlgorithm = "datarecall-dct64-v1";
    store.saveReference(another);
    CHECK(store.references(10, 0, ref.sha256).size() == 2);
    CHECK(store.reference(another.id)->perceptual == UINT64_MAX);
    CHECK(store.references(1, 1).front().id == another.id);

    const auto absence = history_test::record(10, VerificationState::verifiedAbsent);
    const auto gap = history_test::record(20, VerificationState::unknown);
    auto present = history_test::record(30, VerificationState::remaining);
    present.interrupted = true;
    present.gaps.push_back({"synthetic/skipped", "Interrupted"});
    const auto repeat = history_test::record(40, VerificationState::remaining);
    const std::vector<Observation> original{absence, gap, present, repeat};
    const LocalObservationStore legacy(fixture.directory / "legacy.drh");
    const auto expected = legacy.append(original);
    const auto imported = store.append(legacy.load());
    CHECK(imported.size() == expected.size());
    CHECK(std::equal(imported.begin(), imported.end(), expected.begin(), sameEvent));
    CHECK(imported[2].type == HistoryEvent::confirmedReappearance && imported[2].evidenceGap);
    const auto loaded = SQLiteObservationStore(path).load();
    CHECK(loaded.size() == 4 && loaded[0].id == absence.id && loaded[2].interrupted);
    CHECK(loaded[2].exact.front().path == present.exact.front().path && loaded[2].gaps.size() == 1);
    CHECK(store.scope(absence.scopeId) == absence.configuration);
    CHECK(store.history({1, 2, ref.id, absence.scopeId}).front().observation.id == present.id);
    CHECK(store.history({}, true).size() == 1);
    CHECK(store.history({}, true).front().assessment.absenceId == absence.id);
    CHECK(store.history({1, 0, another.id, {}}).empty());
    CHECK(rejects([&] { static_cast<void>(store.history({9999, 0, {}, {}})); }));
    CHECK(rejects([&] { store.append({repeat}); }));

    auto added = history_test::record(50, VerificationState::verifiedAbsent);
    auto missingReference = history_test::record(60, VerificationState::unknown);
    missingReference.referenceId = std::string(32, 'd');
    CHECK(rejects([&] { store.append({added, missingReference}); }));
    CHECK(store.load().size() == 4);
    CHECK(store.append({added}).size() == 1);
    auto mismatched = history_test::record(60, VerificationState::unknown);
    mismatched.sha256 = conflicting.sha256;
    CHECK(rejects([&] { store.append({mismatched}); }));
    CHECK(store.load().size() == 5);
    auto invalidSecond = history_test::record(70, VerificationState::unknown);
    invalidSecond.startedMs = -1;
    CHECK(rejects([&] { store.append({history_test::record(60, VerificationState::remaining), invalidSecond}); }));
    CHECK(store.load().size() == 5);
    CHECK(rejects([&] { store.append({history_test::record(2, VerificationState::unknown)}); }));

    const auto next = history_test::record(60, VerificationState::remaining);
    {
        const db::Connection owner(path, db::OpenMode::existing, {});
        db::Transaction writer(owner);
        CHECK(store.history().size() == 5);
        db::Limits immediate;
        immediate.busyMs = 0;
        CHECK(rejects([&] { SQLiteObservationStore(path, immediate).append({next}); }));
        db::Statement foreign(owner, "INSERT INTO runs VALUES(?1,?2,0,0,0,2,0,'legacy')");
        foreign.bind(1, newObservationId());
        foreign.bind(2, missingReference.referenceId);
        CHECK(rejects([&] { foreign.done(); }));
    }
    CHECK(store.append({next}).front().type == HistoryEvent::confirmedReappearance);
    CHECK(store.history({}, true).size() == 2);

    const auto backup = fixture.directory / "backup.sqlite3";
    store.backup(backup);
    CHECK(SQLiteObservationStore(backup).load().size() == 6);
    CHECK(SQLiteObservationStore(backup).history({}, true).size() == 2);
    CHECK(rejects([&] { store.backup(backup); }));
    {
        const db::Connection incompatible(backup, db::OpenMode::existing, {});
        incompatible.exec("PRAGMA user_version=2");
    }
    CHECK(rejects([&] { static_cast<void>(SQLiteObservationStore(backup).load()); }));

    const auto damaged = fixture.directory / "damaged.sqlite3";
    store.backup(damaged);
    verification_test::write(damaged, "malformed database");
    CHECK(rejects([&] { SQLiteObservationStore(damaged).initialize(); }));
    CHECK(fs::file_size(damaged) == 18);
    CHECK(rejects([&] { SQLiteObservationStore(fixture.directory / ".." / "outside.sqlite3").initialize(); }));
    std::error_code linkError;
    fs::create_symlink(path, fixture.directory / "linked.sqlite3", linkError);
    if (!linkError) {
        CHECK(rejects([&] { static_cast<void>(SQLiteObservationStore(fixture.directory / "linked.sqlite3").load()); }));
        fs::create_symlink(path, fixture.directory / "evidence.sqlite3-journal", linkError);
        CHECK(!linkError);
        CHECK(rejects([&] { static_cast<void>(store.load()); }));
        fs::remove(fixture.directory / "evidence.sqlite3-journal");
        fs::create_directory_symlink(fixture.directory, fixture.temporary.root / "folder-link", linkError);
        CHECK(!linkError);
        CHECK(rejects([&] {
            static_cast<void>(SQLiteObservationStore(fixture.temporary.root / "folder-link" / "evidence.sqlite3").load());
        }));
    } else {
#ifdef _WIN32
        std::cout << "SKIP database symlink creation on this Windows host\n";
#else
        CHECK(!linkError);
#endif
    }
#ifndef _WIN32
    fs::permissions(fixture.temporary.root, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
    CHECK(rejects([&] { SQLiteObservationStore(fixture.temporary.root / "public.sqlite3").initialize(); }));
    CHECK((fs::status(path).permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif

    db::Limits bounded;
    bounded.maxTimelineRows = 1;
    bounded.maxBatch = 2;
    bounded.maxLoadRows = 2;
    const auto boundedFile = fixture.directory / "bounded.sqlite3";
    const SQLiteObservationStore restricted(boundedFile, bounded);
    restricted.initialize();
    restricted.saveReference(ref);
    CHECK(rejects([&] { restricted.append(original); }));
    CHECK(restricted.append({absence, gap}).size() == 2);
    CHECK(rejects([&] { restricted.append({present}); }));
    CHECK(restricted.load().size() == 2);
    CHECK(restricted.append({history_test::record(50, VerificationState::unknown)}).size() == 1);
    CHECK(rejects([&] { static_cast<void>(restricted.load()); }));
    CHECK(restricted.history({2, 1, {}, {}}).size() == 2);

    // The legacy cap applies to snapshots only. Two valid batches cross the old total limit.
    const auto largerFile = fixture.directory / "larger.sqlite3";
    const SQLiteObservationStore larger(largerFile);
    larger.initialize();
    larger.saveReference(ref);
    std::vector<Observation> batch;
    for (std::int64_t index = 0; index < 4100; ++index) {
        batch.push_back(history_test::record(index * 3 + 100, VerificationState::verifiedAbsent));
    }
    CHECK(rejects([&] { legacy.append(batch); }));
    const auto middle = batch.begin() + 2050;
    CHECK(larger.append({batch.begin(), middle}).size() == 2050);
    CHECK(larger.append({middle, batch.end()}).size() == 2050);
    CHECK(larger.history({1, 4099, ref.id, absence.scopeId}).size() == 1);
    CHECK(larger.load().size() == 4100);

    auto visualAbsence = history_test::record(100, VerificationState::verifiedAbsent);
    auto candidate = history_test::record(110, VerificationState::unknown);
    auto visualRepeat = history_test::record(120, VerificationState::unknown);
    candidate.visual.push_back({"synthetic/resized.png", false, 1});
    visualRepeat.visual = candidate.visual;
    for (auto* observation : {&visualAbsence, &candidate, &visualRepeat}) {
        observation->referenceId = another.id;
        history_test::visualPolicy(*observation);
        observation->perceptual = another.perceptual;
    }
    const LocalObservationStore visualLegacy(fixture.directory / "visual.drh");
    const auto visualExpected = visualLegacy.append({visualAbsence, candidate, visualRepeat});
    const auto visualImported = store.append(visualLegacy.load());
    CHECK(std::equal(visualExpected.begin(), visualExpected.end(), visualImported.begin(),
                     visualImported.end(), sameEvent));
    const auto visualEvents = store.history({10, 0, another.id, {}}, true);
    CHECK(visualEvents.size() == 1 &&
          visualEvents.front().assessment.type == HistoryEvent::possibleVisualReappearance);
    CHECK(visualEvents.front().observation.visual.front().distance == 1);

    const auto interrupted = DeletionVerifier{}.verify(
        {ref, {fixture.directory}, {}}, [] { return true; });
    const auto observations = makeObservations(ref, interrupted, 8);
    const auto milliseconds = [](auto value) {
        return std::chrono::duration_cast<std::chrono::milliseconds>(value.time_since_epoch()).count();
    };
    const VerificationRun run{newObservationId(), ref.id, milliseconds(interrupted.startedAt),
        milliseconds(interrupted.completedAt), interrupted.policy, interrupted.state, interrupted.interrupted};
    CHECK(store.appendRun(run, observations).size() == 1);
    const auto final = store.history({1, 9, {}, {}});
    CHECK(final.size() == 1 && final.front().runId == run.id &&
          final.front().observation.interrupted && !final.front().observation.checked);
}
