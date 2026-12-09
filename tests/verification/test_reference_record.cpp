#include "check.hpp"
#include "fixture.hpp"
#include "reference_record.hpp"
#include "perceptual_hash.hpp"

#include <iterator>
#include <sstream>

namespace fs = std::filesystem;
using namespace datarecall;

namespace {
bool rejects(std::string bytes)
{
    std::istringstream source(std::move(bytes));
    try {
        static_cast<void>(readReferenceRecord(source));
        return false;
    } catch (const std::invalid_argument&) {
        return true;
    }
}

std::string replaceField(std::string record, const std::string& key, const std::string& value)
{
    const auto begin = record.find("\n" + key + "=") + key.size() + 2;
    record.replace(begin, record.find('\n', begin) - begin, value);
    return record;
}
}  // namespace

int main(int argc, char* argv[])
{
    CHECK(argc == 2);
#ifdef DATARECALL_REQUIRE_IMAGE_DECODERS
    CHECK(PerceptualHash::decoderAvailable());
#endif
    const verification_test::Fixture fixture("reference-test");
    const auto source = fixture.root / "original.txt";
    const auto output = fixture.root / "reference.drr";
    verification_test::write(source, "abc");
    const auto captured = registerReference(source, {"Synthetic sample", false, true});
    CHECK(captured.record && !captured.interrupted && captured.error.empty());
    const auto& record = *captured.record;
    CHECK(record.sha256 == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(record.id.size() == 32 && record.size == 3 && record.capturedAtMs > 0);
    CHECK(record.displayName == "Synthetic sample" && record.originalLocation &&
          !record.visualRequested && !record.visualCaptured());
    const auto second = registerReference(source, {});
    CHECK(second.record && second.record->id != record.id && !second.record->originalLocation);
    CHECK(!registerReference(fixture.root / "missing", {}).record);
    CHECK(registerReference(source, {}, [] { return true; }).interrupted);
    saveReferenceRecord(output, record);
    bool overwriteRejected = false;
    try {
        saveReferenceRecord(output, *second.record);
    } catch (const std::runtime_error&) {
        overwriteRejected = true;
    }
    CHECK(overwriteRejected);
    CHECK(loadReferenceRecord(output).id == record.id);
    bool unsafeExtensionRejected = false;
    try {
        saveReferenceRecord(fixture.root / "unprotected.txt", record);
    } catch (const std::invalid_argument&) {
        unsafeExtensionRejected = true;
    }
    CHECK(unsafeExtensionRejected);
    fs::remove(source);
    const auto loaded = loadReferenceRecord(output);
    CHECK(loaded.sha256 == record.sha256 && loaded.originalLocation == record.originalLocation);
    std::ifstream input(output, std::ios::binary);
    const std::string bytes((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    input.close();
    CHECK(rejects(bytes + "\n") && rejects(bytes.substr(0, bytes.size() - 1)));
    CHECK(rejects(std::string(17000, 'x')));
    CHECK(rejects(replaceField(bytes, "sha256", "xyz")));
    CHECK(rejects(replaceField(bytes, "name", "00")));
    CHECK(rejects(replaceField(bytes, "id", "bad")));
    CHECK(rejects(replaceField(bytes, "size", "18446744073709551616")));
    CHECK(rejects(replaceField(bytes, "visual", "2")));
    CHECK(rejects(replaceField(bytes, "captured_ms", "-1")));
    CHECK(rejects(replaceField(bytes, "provenance", "unknown")));
    auto later = bytes;
    later.replace(0, later.find('\n'), "DATARECALL-REFERENCE 2");
    CHECK(rejects(later));
    CHECK(rejects(replaceField(bytes, "perceptual", "00000000000000xy")));
    CHECK(rejects(replaceField(bytes, "perceptual", "0000000000000000")));

    const auto image = registerReference(fs::path(argv[1]) / "reference.png", {{}, true, false});
    CHECK(image.record && image.record->visualRequested);
    if (PerceptualHash::decoderAvailable()) {
        CHECK(image.record->perceptual && image.record->limitation.empty());
        const auto visualOutput = fixture.root / "image.drr";
        saveReferenceRecord(visualOutput, *image.record);
        CHECK(loadReferenceRecord(visualOutput).perceptual == image.record->perceptual);
        std::ifstream visualFile(visualOutput, std::ios::binary);
        const std::string visualBytes((std::istreambuf_iterator<char>(visualFile)),
                                      std::istreambuf_iterator<char>());
        CHECK(rejects(replaceField(visualBytes, "algorithm", "datarecall-dct64-v2")));
        CHECK(rejects(replaceField(visualBytes, "perceptual", "fffffffffffffffG")));
    } else {
        CHECK(!image.record->perceptual && !image.record->limitation.empty());
        std::cout << "SKIP successful image registration in exact-only build\n";
    }

    const auto lowDetail = registerReference(fs::path(argv[1]) / "solid.png", {{}, true, false});
    CHECK(lowDetail.record && !lowDetail.record->perceptual && !lowDetail.record->limitation.empty());
    const auto oversized = fixture.root / "large.drr";
    verification_test::write(oversized, std::string(17000, 'a'));
    bool oversizedRejected = false;
    try {
        static_cast<void>(loadReferenceRecord(oversized));
    } catch (const std::runtime_error&) {
        oversizedRejected = true;
    }
    CHECK(oversizedRejected);

    std::error_code linkError;
    fs::create_symlink(output, fixture.root / "link.drr", linkError);
    if (!linkError) {
        bool linkRejected = false;
        try {
            static_cast<void>(loadReferenceRecord(fixture.root / "link.drr"));
        } catch (const std::runtime_error&) {
            linkRejected = true;
        }
        CHECK(linkRejected);
    } else {
#ifdef _WIN32
        std::cout << "SKIP record symlink case because Windows denied creation\n";
#else
        CHECK(!linkError);
#endif
    }
}
