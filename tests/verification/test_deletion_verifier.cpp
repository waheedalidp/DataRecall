#include "check.hpp"
#include "deletion_verifier.hpp"
#include "fixture.hpp"
#include "perceptual_hash.hpp"

#include <algorithm>
#include <cmath>

namespace fs = std::filesystem;
using namespace datarecall;

int main(int argc, char* argv[])
{
    CHECK(argc == 2);
#ifdef DATARECALL_REQUIRE_IMAGE_DECODERS
    CHECK(PerceptualHash::decoderAvailable());
#endif
    const verification_test::Fixture fixture("verification-test");
    const auto source = fixture.root / "source";
    const auto copyRoot = fixture.root / "copies";
    const auto empty = fixture.root / "empty";
    const auto missing = fixture.root / "missing";
    const auto outside = fixture.root / "outside";
    fs::create_directory(source);
    fs::create_directories(copyRoot / "nested");
    fs::create_directory(empty);
    fs::create_directory(outside);
    const auto original = source / "original.txt";
    const auto known = copyRoot / "known.txt";
    verification_test::write(original, "abc");
    verification_test::write(known, "abc");
    verification_test::write(copyRoot / "nested" / "renamed.txt", "abc");
    verification_test::write(empty / "other.txt", "def");
    verification_test::write(outside / "outside.txt", "abc");
    const auto savedPath = fixture.root / "saved.drr";
    const auto captured = registerReference(original, {{}, false, true});
    CHECK(captured.record);
    saveReferenceRecord(savedPath, *captured.record);
    fs::remove(original);
    const auto record = loadReferenceRecord(savedPath);

    const DeletionVerifier verifier;
    auto report = verifier.verify({record, {}, {}});
    CHECK(report.state == VerificationState::unknown && !report.verifiedScopePercent());
    CHECK(report.startedAt <= report.completedAt);
    report = verifier.verify({record, {source, empty}, {}});
    CHECK(report.state == VerificationState::verifiedAbsent && report.verifiedAbsentScopes == 2 &&
          report.verifiedScopePercent() == 100.0 && report.exactLocations == 0);
    CHECK(report.scopes[1].evidence.observedFiles == 1 && report.scopes[1].evidence.fingerprintedFiles == 1);
    CHECK(report.scopes[1].evidence.startedAt && report.scopes[1].evidence.completedAt &&
          report.scopes[1].id != report.scopes[0].id);

    const auto savedSearch = CopySearch{}.find(SavedCopySearchRequest{record, {copyRoot}, {known}});
    CHECK(savedSearch.complete() && savedSearch.matches.size() == 2);
    CHECK(savedSearch.matches.front().knownLocation && !savedSearch.matches.back().knownLocation);
    report = verifier.verify({record, {empty, copyRoot, missing, copyRoot / ".", copyRoot / "nested",
                                       empty / "", missing}, {known}});
    CHECK(report.state == VerificationState::remaining && report.scopes.size() == 4);
    CHECK(report.verifiedAbsentScopes == 1 && report.remainingScopes == 2 && report.unknownScopes == 1);
    CHECK(report.verifiedScopePercent() == 25.0 && report.exactLocations == 2 && report.visualLocations == 0);
    CHECK(report.matches.front().knownLocation && !report.matches.back().knownLocation);
    CHECK(!report.scopes[2].evidence.issues.empty());

    verification_test::write(original, "abc");
    report = verifier.verify({record, {source}, {}});
    CHECK(report.state == VerificationState::remaining && report.matches.size() == 1);
    CHECK(report.matches.front().path.filename() == "original.txt");

    report = verifier.verify({record, {empty, missing}, {}, VerificationPolicy::exactAndVisual});
    CHECK(report.state == VerificationState::unknown && report.unknownScopes == 2 &&
          report.verifiedScopePercent() == 0.0 && !report.referenceIssues.empty());
    report = verifier.verify({record, {copyRoot}, {}, VerificationPolicy::exactAndVisual});
    CHECK(report.state == VerificationState::remaining && !report.scopes.front().evidence.issues.empty());

    report = verifier.verify({record, {empty, copyRoot}, {}}, [] { return true; });
    CHECK(report.state == VerificationState::unknown && report.interrupted &&
          report.unknownScopes == 2 && !report.scopes.front().evidence.startedAt);
    int firstScopePolls = 0;
    CHECK(verifier.verify({record, {copyRoot}, {}}, [&] { ++firstScopePolls; return false; }).state ==
          VerificationState::remaining);
    int calls = 0;
    report = verifier.verify({record, {copyRoot, empty}, {}}, [&] { return ++calls == firstScopePolls; });
    CHECK(report.interrupted && report.state == VerificationState::remaining &&
          report.exactLocations == 2 && report.unknownScopes == 1);

    std::error_code link;
    fs::create_directory_symlink(outside, empty / "escape", link);
    if (!link) {
        report = verifier.verify({record, {empty}, {}});
        CHECK(report.state == VerificationState::unknown && report.exactLocations == 0);
        CHECK(!report.scopes[0].evidence.issues.empty());
        fs::create_directory_symlink(outside, copyRoot / "escape", link);
        CHECK(!link);
        report = verifier.verify({record, {copyRoot}, {}});
        CHECK(report.state == VerificationState::remaining && report.exactLocations == 2 &&
              !report.scopes[0].evidence.issues.empty());
    } else {
#ifdef _WIN32
        std::cout << "SKIP verification symlink creation on this Windows host\n";
#else
        CHECK(!link);
#endif
    }

#ifdef _WIN32
    const auto alias = fixture.root / "COPIES";
    if (fs::is_directory(alias)) {
        report = verifier.verify({record, {copyRoot, alias, copyRoot / "NESTED"},
                                  {fixture.root / "COPIES" / "KNOWN.TXT"}});
        CHECK(report.scopes.size() == 2 && report.exactLocations == 2 && report.matches.front().knownLocation);
        std::cout << "Windows case aliases deduplicated without losing scope evidence\n";
    } else {
        std::cout << "SKIP Windows case alias assertion on a case-sensitive fixture directory\n";
    }
    const auto ambiguous = fixture.root / "ambiguous";
    fs::create_directory(ambiguous);
    const auto prior = fs::current_path();
    fs::current_path(fixture.root);
    const auto setCase = std::system("fsutil.exe file setCaseSensitiveInfo ambiguous enable >nul 2>&1");
    fs::current_path(prior);
    if (setCase == 0) {
        verification_test::write(ambiguous / "sample.txt", "one");
        verification_test::write(ambiguous / "SAMPLE.TXT", "two");
        report = verifier.verify({record, {ambiguous}, {}});
        CHECK(report.state == VerificationState::unknown && report.exactLocations == 0);
        CHECK(!report.scopes.front().evidence.issues.empty());
    } else {
        std::cout << "SKIP Windows opt-in case-sensitive directory case (fsutil unavailable or denied)\n";
    }
#endif

    const auto imageFixtures = fs::path(argv[1]);
    const auto imageCapture = registerReference(imageFixtures / "reference.png", {{}, true, false});
    CHECK(imageCapture.record);
    const auto images = fixture.root / "images";
    const auto unrelated = fixture.root / "unrelated";
    fs::create_directory(images);
    fs::create_directory(unrelated);
    for (const auto* name : {"resized.png", "compressed.jpg"}) {
        fs::copy_file(imageFixtures / name, images / name);
    }
    fs::copy_file(imageFixtures / "unrelated.png", unrelated / "other.png");
    report = verifier.verify({*imageCapture.record, {images}, {}});
    CHECK(report.state == VerificationState::verifiedAbsent && report.visualLocations == 0);
    report = verifier.verify({*imageCapture.record, {images}, {}, VerificationPolicy::exactAndVisual});
    CHECK(report.state == VerificationState::unknown && report.exactLocations == 0);
    if (PerceptualHash::decoderAvailable()) {
        CHECK(imageCapture.record->visualCaptured() && report.visualLocations == 2);
        CHECK(std::all_of(report.matches.begin(), report.matches.end(), [](const auto& match) {
            return match.distance && *match.distance <= 8;
        }));
        CHECK(verifier.verify({*imageCapture.record, {unrelated}, {},
                              VerificationPolicy::exactAndVisual}).state == VerificationState::verifiedAbsent);
        verification_test::write(unrelated / "broken.png", "invalid PNG");
        CHECK(verifier.verify({*imageCapture.record, {unrelated}, {},
                              VerificationPolicy::exactAndVisual}).state == VerificationState::unknown);
    } else {
        auto savedVisual = *imageCapture.record;
        savedVisual.perceptual = 0;
        savedVisual.limitation.clear();
        const auto noDecoder = verifier.verify({savedVisual, {images}, {}, VerificationPolicy::exactAndVisual});
        CHECK(noDecoder.state == VerificationState::unknown && !noDecoder.referenceIssues.empty());
        std::cout << "SKIP visual candidate assertions in exact-only build\n";
    }
}
