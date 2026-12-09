#include "bk_tree.hpp"
#include "check.hpp"
#include "perceptual_hash.hpp"

#include <fstream>
#include <iterator>

namespace fs = std::filesystem;
using datarecall::PerceptualHash;
using datarecall::dsa::hammingDistance;

namespace {
std::vector<unsigned char> read(const fs::path& path)
{
    std::ifstream input(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
}
}  // namespace

int main(int argc, char* argv[])
{
#ifdef DATARECALL_REQUIRE_IMAGE_DECODERS
    CHECK(PerceptualHash::decoderAvailable());
#endif
    CHECK(argc == 2);
    const auto root = fs::path(argv[1]);
    const auto original = read(root / "reference.png");
    CHECK(!original.empty() && !PerceptualHash::fromEncoded({1, 2, 3}).fingerprint);
    CHECK(!PerceptualHash::fromEncoded({'G', 'I', 'F', '8', '9', 'a'}).fingerprint);
    auto corrupted = original;
    corrupted.resize(20);
    CHECK(!PerceptualHash::fromEncoded(corrupted).fingerprint);
    auto oversized = original;
    oversized[16] = 0x7f;
    CHECK(PerceptualHash::fromEncoded(oversized).error.find("dimensions") != std::string::npos);
    CHECK(!PerceptualHash::fromEncoded(
        std::vector<unsigned char>(PerceptualHash::maxEncodedBytes + 1)).fingerprint);

    std::vector<unsigned char> gray(64 * 64, 120);
    CHECK(!PerceptualHash::fromGray(gray, 64, 64).fingerprint);
    gray[0] = 121;
    CHECK(!PerceptualHash::fromGray(gray, 64, 64).fingerprint);
    CHECK(!PerceptualHash::fromGray(gray, 65, 64).fingerprint);
    for (unsigned y = 0; y < 64; ++y) {
        for (unsigned x = 0; x < 64; ++x) {
            gray[y * 64 + x] = static_cast<unsigned char>((x * 7 + y * 3) % 256);
        }
    }
    const auto realDct = PerceptualHash::fromGray(gray, 64, 64);
    CHECK(realDct.fingerprint && PerceptualHash::fromGray(gray, 64, 64).fingerprint == realDct.fingerprint);

    const auto reference = PerceptualHash::fromEncoded(original);
    if (!PerceptualHash::decoderAvailable()) {
        CHECK(!reference.fingerprint && reference.error.find("unavailable") != std::string::npos);
        std::cout << "SKIP PNG/JPEG decoding assertions because development dependencies are unavailable\n";
        return EXIT_SUCCESS;
    }
    CHECK(reference.fingerprint);
    const auto resized = PerceptualHash::fromEncoded(read(root / "resized.png"));
    const auto jpeg = PerceptualHash::fromEncoded(read(root / "compressed.jpg"));
    const auto oriented = PerceptualHash::fromEncoded(read(root / "orientation-tagged.jpg"));
    const auto unrelated = PerceptualHash::fromEncoded(read(root / "unrelated.png"));
    const auto solid = PerceptualHash::fromEncoded(read(root / "solid.png"));
    CHECK(resized.fingerprint && jpeg.fingerprint && unrelated.fingerprint && !solid.fingerprint);
    CHECK(oriented.fingerprint == jpeg.fingerprint);
    auto damagedPng = original;
    damagedPng.back() ^= 1U;
    CHECK(!PerceptualHash::fromEncoded(damagedPng).fingerprint);
    const auto resizedDistance = hammingDistance(*reference.fingerprint, *resized.fingerprint);
    const auto jpegDistance = hammingDistance(*reference.fingerprint, *jpeg.fingerprint);
    const auto unrelatedDistance = hammingDistance(*reference.fingerprint, *unrelated.fingerprint);
    std::cout << "Synthetic Hamming distances: resized=" << resizedDistance
              << " JPEG=" << jpegDistance << " unrelated=" << unrelatedDistance << '\n';
    CHECK(resizedDistance <= 8 && jpegDistance <= 8 && unrelatedDistance > 8);
    auto damagedJpeg = read(root / "compressed.jpg");
    damagedJpeg.resize(damagedJpeg.size() / 2);
    CHECK(!PerceptualHash::fromEncoded(damagedJpeg).fingerprint);
}
