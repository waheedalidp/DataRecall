#include "check.hpp"
#include "file_scanner.hpp"

#include <algorithm>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace fs = std::filesystem;
using datarecall::FileScanner;
using datarecall::ScanResult;

namespace {

class Fixtures {
public:
    Fixtures()
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        root = fs::current_path() / ("scanner-fixtures-" + std::to_string(nonce));
        if (!fs::create_directory(root)) {
            throw std::runtime_error("Could not create a unique synthetic fixture directory");
        }
    }

    ~Fixtures()
    {
        std::error_code ignored;
        fs::remove_all(root, ignored);
    }

    fs::path root;
};

void write(const fs::path& path, std::string_view contents)
{
    std::ofstream out(path, std::ios::binary);
    out.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    out.close();
    if (!out) {
        throw std::runtime_error("Could not write a synthetic fixture");
    }
}

bool hasIssue(const ScanResult& result, const fs::path& path)
{
    return std::any_of(result.issues.begin(), result.issues.end(), [&](const auto& issue) {
        return issue.relativePath == path;
    });
}

}  // namespace

int main()
{
    const Fixtures fixtures;
    const auto root = fixtures.root / "authorized";
    const auto outside = fixtures.root / "outside";
    fs::create_directory(root);
    fs::create_directory(outside);
    write(outside / "outside.txt", "outside marker");

    const FileScanner scanner;
    auto result = scanner.scan(root);
    CHECK(result.complete() && result.files.empty() && result.hierarchy().findNode("."));
    CHECK(!scanner.scan(root / "missing").complete());
    CHECK(!scanner.scan({}).complete());

    write(root / "first.txt", "abc");
    result = scanner.scan(root);
    CHECK(result.complete() && result.files.size() == 1 && result.fingerprinted == 1);
    CHECK(result.files[0].name == "first.txt" && result.files[0].relativePath == "first.txt");
    CHECK(result.files[0].size == 3 && result.files[0].scannedAt >= result.startedAt);
    CHECK(result.files[0].modifiedAt.nanoseconds >= 0 &&
          result.files[0].modifiedAt.nanoseconds < 1000000000);
    CHECK(!scanner.scan(root / "first.txt").complete());

    fs::create_directories(root / "nested" / "deep");
    write(root / "copy.bin", "abc");
    write(root / "nested" / "first.txt", "different content");
    write(root / "nested" / "deep" / "empty", "");
    write(root / "synthetic.img", std::string_view("\x00\xff\x80\x0a", 4));
    write(root / "large.bin", std::string(1024 * 1024 + 17, 'x'));
    constexpr char abc[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    constexpr char empty[] = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855";
    constexpr char binary[] = "6d6f7836f1e146dc0204afb5133dae52fdc05603d8ac2dc793b481b0e0829fd1";
    constexpr char large[] = "baf900d02555b923124540fd1a01ef1b3f033da00244ce97a188d7108d4fa6d3";

    datarecall::dsa::Queue requests;
    requests.enqueue(root.u8string());
    requests.enqueue(outside.u8string());
    for (int pass = 0; pass < 2; ++pass) {
        auto next = pass == 0 ? scanner.scanNext(requests) : std::optional<ScanResult>(scanner.scan(root));
        CHECK(next && next->complete() && next->files.size() == 6 && next->fingerprinted == 6);
        CHECK(next->fingerprintIndex().size() == 5);
        CHECK(next->fingerprintIndex().search(abc) != nullptr);
        auto copies = next->fingerprintIndex().search(abc)->forward();
        std::sort(copies.begin(), copies.end());
        CHECK(copies == std::vector<std::string>{"copy.bin", "first.txt"});
        CHECK(next->fingerprintIndex().contains(empty) && next->fingerprintIndex().contains(large) &&
              next->fingerprintIndex().contains(binary));
        CHECK(next->hierarchy().depthFirst() == std::vector<std::string>{".", "nested", "nested/deep"});
        CHECK(std::any_of(next->files.begin(), next->files.end(), [&](const auto& file) {
            return file.relativePath == fs::path("nested/first.txt") &&
                   file.fingerprint && *file.fingerprint != abc;
        }));
    }
    auto queued = scanner.scanNext(requests);
    CHECK(queued && queued->complete() && queued->files.size() == 1);
    CHECK(!scanner.scanNext(requests));
    CHECK(scanner.scan(root, [] { return true; }).interrupted);

    const auto changing = fixtures.root / "changing";
    fs::create_directory(changing);
    const auto changingFile = changing / "mutable.bin";
    write(changingFile, std::string(200000, 'x'));
#ifdef __linux__
    int polls = 0;
    result = scanner.scan(changing, [&] {
        if (++polls == 3) {
            std::ofstream out(changingFile, std::ios::binary | std::ios::app);
            out << 'y';
        }
        return false;
    });
    CHECK(!result.complete() && result.files.size() == 1 && !result.files[0].fingerprint);
    CHECK(hasIssue(result, "mutable.bin") && result.fingerprintIndex().size() == 0);

    const auto replacement = fixtures.root / "replacement";
    fs::create_directory(replacement);
    write(replacement / "file.bin", std::string(200000, 'x'));
    polls = 0;
    result = scanner.scan(replacement, [&] {
        if (++polls == 3) {
            fs::rename(replacement / "file.bin", outside / "moved.bin");
            fs::create_symlink(outside / "outside.txt", replacement / "file.bin");
        }
        return false;
    });
    CHECK(!result.complete() && result.fingerprinted == 0 && hasIssue(result, "file.bin"));

    const auto blockedFile = root / "blocked.txt";
    const auto blockedDir = root / "blocked";
    write(blockedFile, "synthetic");
    fs::create_directory(blockedDir);
    write(blockedDir / "unseen.txt", "synthetic");
    fs::permissions(blockedFile, fs::perms::none);
    fs::permissions(blockedDir, fs::perms::none);
    std::error_code probe;
    fs::directory_iterator blockedProbe(blockedDir, probe);
    if (probe && !std::ifstream(blockedFile)) {
        result = scanner.scan(root);
        fs::permissions(blockedDir, fs::perms::owner_all);
        fs::permissions(blockedFile, fs::perms::owner_all);
        CHECK(!result.complete() && result.fingerprinted == 6 && result.files.size() == 7);
        CHECK(hasIssue(result, "blocked") && hasIssue(result, "blocked.txt"));
    } else {
        fs::permissions(blockedDir, fs::perms::owner_all);
        fs::permissions(blockedFile, fs::perms::owner_all);
        std::cout << "SKIP permission-denial assertions because the test user can read fixtures\n";
    }
    fs::remove_all(blockedDir);
    fs::remove(blockedFile);
#else
    std::cout << "SKIP Linux permission and concurrent writer cases on Windows\n";
#endif

    std::error_code linkError;
    fs::create_directory_symlink(outside, root / "escape", linkError);
#ifdef _WIN32
    if (linkError) {
        std::cout << "SKIP symlink assertions because Windows denied creation\n";
        return EXIT_SUCCESS;
    }
#endif
    CHECK(!linkError);
    fs::create_directory_symlink(root, root / "cycle");
    fs::create_symlink(outside / "outside.txt", root / "linked.txt");
    result = scanner.scan(root);
    CHECK(!result.complete() && result.files.size() == 6 && result.fingerprinted == 6);
    CHECK(result.skippedEntries == 3 && hasIssue(result, "escape") && hasIssue(result, "cycle") &&
          hasIssue(result, "linked.txt"));
    CHECK(!scanner.scan(root / "escape").complete());
    CHECK(!scanner.scan(root / "escape" / ".").complete());
    CHECK(!scanner.scan(root / "nested" / "..").complete());
}
