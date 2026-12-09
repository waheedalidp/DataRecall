#include "check.hpp"
#include "copy_search.hpp"
#include "file_scanner.hpp"
#include "perceptual_hash.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace fs = std::filesystem;
using datarecall::CopySearch;
using datarecall::CopySearchRequest;
using datarecall::MatchKind;

namespace {
class Fixtures {
public:
    Fixtures()
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::current_path() / ("ghost-fixtures-" + std::to_string(nonce));
        if (!fs::create_directory(path)) {
            throw std::runtime_error("Cannot create synthetic test sandbox");
        }
    }
    ~Fixtures()
    {
        std::error_code error;
        fs::remove_all(path, error);
    }
    fs::path path;
};

void write(const fs::path& path, const std::string& contents)
{
    std::ofstream file(path, std::ios::binary);
    file << contents;
    file.close();
    if (!file) {
        throw std::runtime_error("Cannot write synthetic fixture");
    }
}
}  // namespace

int main(int argc, char* argv[])
{
#ifdef DATARECALL_REQUIRE_IMAGE_DECODERS
    CHECK(datarecall::PerceptualHash::decoderAvailable());
#endif
    CHECK(argc == 2);
    const auto images = fs::path(argv[1]);
    const Fixtures fixtures;
    const auto original = fixtures.path / "reference.txt";
    const auto first = fixtures.path / "first";
    const auto second = fixtures.path / "second";
    const auto empty = fixtures.path / "empty";
    const auto boundary = fixtures.path / "boundary";
    fs::create_directories(first / "nested");
    fs::create_directory(second);
    fs::create_directory(empty);
    fs::create_directory(boundary);
    write(original, "abc");
    write(first / "known.txt", "abc");
    write(first / "nested" / "different-name.txt", "abc");
    write(second / "copy.txt", "abc");
    write(second / "unrelated.txt", "def");
    write(boundary / "outside.txt", "abc");

    const CopySearch engine;
    const auto bounded = datarecall::FileScanner{}.inspect(original, {},
        {2, [](const auto&, auto) { return true; }});
    CHECK(bounded.file && bounded.bytes.selected && bounded.bytes.overLimit && bounded.bytes.data.empty());
    CopySearchRequest request{original, {first, second, empty}, {first / "known.txt"}, 8};
    auto result = engine.find(request);
    CHECK(result.complete() && result.referenceFingerprint ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(result.scopes[0].matches.size() == 2 && result.scopes[1].matches.size() == 1);
    CHECK(result.scopes[0].matches[0].kind == MatchKind::exactMatch &&
          result.scopes[0].matches[0].knownLocation && !result.scopes[0].matches[1].knownLocation);
    CHECK(result.scopes[2].status() == MatchKind::noMatchObserved);

    request.authorizedRoots.push_back(fixtures.path / "missing");
    result = engine.find(request);
    CHECK(!result.complete() && result.scopes[0].matches.size() == 2);
    CHECK(result.scopes.back().status() == MatchKind::unknown && !result.scopes.back().issues.empty());
    const auto cancelled = engine.find(request, [] { return true; });
    CHECK(!cancelled.complete() && cancelled.interrupted && !cancelled.referenceFingerprint);
    CHECK(cancelled.scopes[0].status() == MatchKind::unknown && !cancelled.scopes[0].checked);
    request.reference = fixtures.path / "missing";
    CHECK(!engine.find(request).referenceFingerprint);

    write(first / "reference.txt", "abc");
    request = {first / "reference.txt", {first, first / "nested", first / "."},
               {first / "." / "known.txt"}, 8};
    result = engine.find(request);
    CHECK(result.complete() && result.matches.size() == 2);
    CHECK(result.scopes[0].matches.size() == 2 && result.scopes[1].matches.size() == 1 &&
          result.scopes[2].matches.size() == 2);
    CHECK(result.matches[0].path.filename() == "known.txt" && result.matches[0].knownLocation);
    CHECK(result.matches[1].path.filename() == "different-name.txt" && !result.matches[1].knownLocation);

#ifdef _WIN32
    const auto caseAlias = fixtures.path / "FIRST";
    const auto referenceAlias = caseAlias / "REFERENCE.TXT";
    if (fs::is_regular_file(referenceAlias)) {
        request = {referenceAlias, {first, caseAlias, first / "nested"},
                   {caseAlias / "KNOWN.TXT"}, 8};
        result = engine.find(request);
        CHECK(result.complete() && result.matches.size() == 2);
        CHECK(result.scopes[0].matches.size() == 2 && result.scopes[1].matches.size() == 2);
        CHECK(result.matches[0].path.filename() == "known.txt" && result.matches[0].knownLocation);
        CHECK(result.matches[1].path.filename() == "different-name.txt" && !result.matches[1].knownLocation);
        std::cout << "Windows case aliases preserved inventory and excluded the reference\n";
    } else {
        std::cout << "SKIP Windows case alias case on a case-sensitive test directory\n";
    }
#endif

    request = {first / "reference.txt", {first}, {first / "known.txt"}, 8};
    int firstRootPolls = 0;
    CHECK(engine.find(request, [&] { ++firstRootPolls; return false; }).complete());
    request.authorizedRoots.push_back(second);
    int polls = 0;
    result = engine.find(request, [&] { return ++polls == firstRootPolls; });
    CHECK(result.interrupted && !result.complete() && result.matches.size() == 2);
    CHECK(result.scopes[0].complete() && !result.scopes[1].checked &&
          result.scopes[1].status() == MatchKind::unknown);
    fs::remove(first / "reference.txt");

    std::error_code linkError;
    fs::create_directory_symlink(boundary, first / "outside-link", linkError);
    if (!linkError) {
        request.reference = original;
        request.authorizedRoots = {first};
        result = engine.find(request);
        CHECK(!result.complete() && result.scopes[0].matches.size() == 2);
        CHECK(result.scopes[0].status() == MatchKind::unknown);
        CHECK(!datarecall::FileScanner{}.inspect(first / "outside-link" / "outside.txt").file);
        fs::create_symlink(original, fixtures.path / "reference-link.txt", linkError);
        CHECK(!linkError && !datarecall::FileScanner{}.inspect(fixtures.path / "reference-link.txt").file);
    } else {
#ifdef _WIN32
        std::cout << "SKIP symlink case because Windows did not permit creation\n";
#else
        CHECK(!linkError);
#endif
    }

#ifdef _WIN32
    const auto prior = fs::current_path();
    fs::current_path(fixtures.path);
    const int junction = std::system("cmd.exe /d /c mklink /J \"second\\junction\" \"boundary\" >nul 2>&1");
    fs::current_path(prior);
    if (junction == 0) {
        request.reference = original;
        request.authorizedRoots = {second};
        result = engine.find(request);
        CHECK(!result.complete() && result.scopes[0].matches.size() == 1);
        CHECK(!datarecall::FileScanner{}.inspect(second / "junction" / "outside.txt").file);
        fs::remove(second / "junction");
        CHECK(fs::exists(boundary / "outside.txt"));
        std::cout << "Windows junction escape was excluded\n";
    } else {
        std::cout << "SKIP Windows junction case because mklink failed\n";
    }
#elif defined(__linux__)
    const auto changing = fixtures.path / "changing.png";
    write(changing, std::string(180000, 'a'));
    datarecall::CapturePolicy capture{200000, [](const auto&, auto) { return true; }};
    int calls = 0;
    const auto observation = datarecall::FileScanner{}.inspect(changing, [&] {
        if (++calls == 3) {
            std::ofstream stream(changing, std::ios::binary | std::ios::app);
            stream << 'b';
        }
        return false;
    }, capture);
    CHECK(!observation.file && observation.bytes.data.empty() && !observation.error.empty());
#endif

    const auto imageRoot = fixtures.path / "images";
    fs::create_directories(imageRoot / "nested");
    for (const auto* image : {"resized.png", "compressed.jpg", "unrelated.png", "solid.png"}) {
        fs::copy_file(images / image, imageRoot / image);
    }
    fs::copy_file(images / "reference.png", imageRoot / "same-content.txt");
    fs::copy_file(images / "reference.png", imageRoot / "nested" / "same.png");
    write(imageRoot / "corrupt.png", "\x89PNG\r\n\x1a\npartial");
    write(imageRoot / "unsupported.gif", "GIF89a");

    request = {images / "reference.png", {imageRoot}, {imageRoot / "same-content.txt"}, 8};
    result = engine.find(request);
    CHECK(!result.complete() && result.referenceFingerprint && result.scopes[0].status() == MatchKind::unknown);
    const auto& matches = result.scopes[0].matches;
    CHECK(matches.size() >= 2 && matches[0].kind == MatchKind::exactMatch &&
          !matches[0].knownLocation && matches[1].knownLocation);
    if (datarecall::PerceptualHash::decoderAvailable()) {
        CHECK(matches.size() == 4);
        for (const auto& match : matches) {
            if (match.kind == MatchKind::possibleVisualMatch) {
                CHECK(match.distance && *match.distance <= 8);
                CHECK(match.path.filename() == "resized.png" || match.path.filename() == "compressed.jpg");
                std::cout << "Synthetic possible match " << match.path.filename().generic_u8string()
                          << ", distance " << *match.distance << '\n';
            }
        }

        // A live location can change between overlapping observations. Keep both
        // scope observations while using the exact one in the consolidated list.
        const auto evolving = fixtures.path / "evolving";
        fs::create_directory(evolving);
        const auto candidate = evolving / "copy.jpg";
        fs::copy_file(images / "compressed.jpg", candidate);
        request = {images / "reference.png", {evolving}, {}, 8};
        int firstImageRootPolls = 0;
        const auto before = engine.find(request, [&] { ++firstImageRootPolls; return false; });
        CHECK(before.complete() && before.matches.size() == 1 &&
              before.matches.front().kind == MatchKind::possibleVisualMatch);
        request.authorizedRoots.push_back(evolving / ".");
        int imagePolls = 0;
        result = engine.find(request, [&] {
            if (++imagePolls == firstImageRootPolls) {
                fs::copy_file(images / "reference.png", candidate, fs::copy_options::overwrite_existing);
            }
            return false;
        });
        CHECK(result.complete() && result.matches.size() == 1);
        CHECK(result.scopes[0].matches.front().kind == MatchKind::possibleVisualMatch);
        CHECK(result.scopes[1].matches.front().kind == MatchKind::exactMatch);
        CHECK(result.matches.front().kind == MatchKind::exactMatch && !result.matches.front().distance);
    } else {
        CHECK(matches.size() == 2 && !result.referenceIssues.empty());
        std::cout << "SKIP visual copy assertions because decoding is unavailable\n";
    }
}
