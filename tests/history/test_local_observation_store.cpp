#include "check.hpp"
#include "fixture.hpp"
#include "synthetic_observation.hpp"

#include <fstream>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using datarecall::HistoryEvent;
using datarecall::LocalObservationStore;
using datarecall::VerificationState;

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
}  // namespace

int main()
{
    const verification_test::Fixture fixture("history-test");
    const auto file = fixture.root / "history.drh";
    const LocalObservationStore store(file);
    CHECK(store.load().empty());
    const auto absence = history_test::record(10, VerificationState::verifiedAbsent);
    const auto present = history_test::record(20, VerificationState::remaining);
    CHECK(store.append({absence}).size() == 1);
    CHECK(LocalObservationStore(file).load().front().id == absence.id);

    // An uncommitted temporary snapshot must not affect readers or future transactions.
    verification_test::write(fixture.root / "history.drh.tmp.interrupted", "truncated");
    CHECK(LocalObservationStore(file).load().size() == 1);
    CHECK(LocalObservationStore(file).append({present}).front().type == HistoryEvent::confirmedReappearance);
    CHECK(rejects([&] { store.append({present}); }));
    CHECK(rejects([&] { store.append({history_test::record(5, VerificationState::unknown)}); }));
    CHECK(store.load().size() == 2);

    const auto lock = fixture.root / "history.drh.lock";
    const auto later = history_test::record(30, VerificationState::remaining);
#ifdef _WIN32
    const auto handle = CreateFileW(lock.c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
    CHECK(handle != INVALID_HANDLE_VALUE);
    const bool busy = rejects([&] { store.append({later}); });
    CloseHandle(handle);
#else
    const auto handle = open(lock.c_str(), O_RDWR | O_CLOEXEC);
    CHECK(handle >= 0 && flock(handle, LOCK_EX | LOCK_NB) == 0);
    const bool busy = rejects([&] { store.append({later}); });
    close(handle);
    CHECK((fs::status(file).permissions() & (fs::perms::group_all | fs::perms::others_all)) ==
          fs::perms::none);
#endif
    CHECK(busy && store.load().size() == 2);
    CHECK(store.append({later}).front().type == HistoryEvent::stillPresent);
    auto unsupported = std::string("DATARECALL-HISTORY 2\n") + std::string(8, '\0');
    unsupported += datarecall::observationDigest(unsupported);
    const auto unsupportedFile = fixture.root / "unsupported.drh";
    CHECK(LocalObservationStore(unsupportedFile).append({absence}).size() == 1);
    verification_test::write(unsupportedFile, unsupported);
    CHECK(rejects([&] { LocalObservationStore(unsupportedFile).load(); }));

    std::error_code error;
    fs::create_symlink(file, fixture.root / "linked.drh", error);
    if (!error) {
        CHECK(rejects([&] { LocalObservationStore(fixture.root / "linked.drh").load(); }));
        fs::create_directory_symlink(fixture.root, fixture.root / "linked-folder", error);
        CHECK(!error);
        CHECK(rejects([&] { LocalObservationStore(fixture.root / "linked-folder" / "history.drh").load(); }));
    } else {
#ifdef _WIN32
        std::cout << "SKIP history symlink fixture creation on this Windows host\n";
#else
        CHECK(!error);
#endif
    }

    const auto size = fs::file_size(file);
    {
        std::fstream corrupt(file, std::ios::binary | std::ios::in | std::ios::out);
        corrupt.put('X');
        CHECK(corrupt.good());
    }
    CHECK(rejects([&] { store.load(); }));
    CHECK(rejects([&] { store.append({history_test::record(40, VerificationState::unknown)}); }));
    CHECK(fs::file_size(file) == size);
    fs::resize_file(file, size - 1);
    CHECK(rejects([&] { store.load(); }));
    fs::resize_file(file, 8 * 1024 * 1024 + 1);
    CHECK(rejects([&] { store.load(); }));

    // Real scopes retain stable IDs when the caller reorders or repeats them.
    const auto original = fixture.root / "original.txt";
    const auto first = fixture.root / "first";
    const auto second = fixture.root / "second";
    fs::create_directories(first / "nested");
    fs::create_directory(second);
    verification_test::write(original, "abc");
    const auto captured = datarecall::registerReference(original, {{}, false, true});
    CHECK(captured.record);
    fs::remove(original);
    const datarecall::DeletionVerifier verifier;
    const auto forward = datarecall::makeObservations(*captured.record,
        verifier.verify({*captured.record, {first, second, first / "."}, {}}), 8);
    const auto reversed = datarecall::makeObservations(*captured.record,
        verifier.verify({*captured.record, {second, first}, {}}), 8);
    CHECK(forward.size() == 2 && reversed.size() == 2);
    CHECK(forward.front().scopeId == reversed.back().scopeId &&
          forward.back().scopeId == reversed.front().scopeId && forward.front().identity);
    const auto interrupted = datarecall::makeObservations(*captured.record,
        verifier.verify({*captured.record, {first}, {}}, [] { return true; }), 8);
    CHECK(interrupted.size() == 1 && interrupted.front().interrupted &&
          !interrupted.front().checked && interrupted.front().state == VerificationState::unknown);
    verification_test::write(first / "nested" / "renamed.txt", "abc");
    verification_test::write(original, "abc");
    const auto observed = datarecall::makeObservations(*captured.record,
        verifier.verify({*captured.record, {first, first / "nested", fixture.root}, {}}), 8);
    CHECK(observed.size() == 3 && observed.front().exact.size() == 1 &&
          observed[1].exact.size() == 1 && observed[2].exact.size() == 2);
}
