#include "perceptual_hash.hpp"
#include "image_decode.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace datarecall {
namespace {

using detail::ImageFormat;
constexpr unsigned side = 32;
constexpr std::string_view pngMagic("\x89PNG\r\n\x1a\n", 8);
constexpr std::string_view jpegMagic("\xff\xd8", 2);

bool withinLimits(unsigned width, unsigned height)
{
    return width != 0 && height != 0 && width <= PerceptualHash::maxDimension &&
           height <= PerceptualHash::maxDimension && width <= PerceptualHash::maxPixels / height;
}

unsigned big32(const unsigned char* start)
{
    return (static_cast<unsigned>(start[0]) << 24) |
           (static_cast<unsigned>(start[1]) << 16) |
           (static_cast<unsigned>(start[2]) << 8) | start[3];
}

unsigned big16(const unsigned char* start)
{
    return (static_cast<unsigned>(start[0]) << 8) | start[1];
}

std::uint32_t pngCrc(const unsigned char* start, std::size_t length)
{
    static const auto table = [] {
        std::array<std::uint32_t, 256> values{};
        for (std::size_t index = 0; index < values.size(); ++index) {
            auto value = static_cast<std::uint32_t>(index);
            for (unsigned bit = 0; bit < 8; ++bit) {
                value = (value >> 1) ^ ((value & 1U) ? 0xedb88320U : 0U);
            }
            values[index] = value;
        }
        return values;
    }();
    std::uint32_t crc = 0xffffffffU;
    for (std::size_t index = 0; index < length; ++index) {
        crc = (crc >> 8) ^ table[(crc ^ start[index]) & 0xffU];
    }
    return crc ^ 0xffffffffU;
}

bool pngPixels(const std::vector<unsigned char>& bytes, std::vector<unsigned char>& sanitized)
{
    // Keep pixel-critical chunks and transparency. Decoders never see compressed metadata.
    sanitized.reserve(bytes.size());
    sanitized.insert(sanitized.end(), bytes.begin(), bytes.begin() + 8);
    bool idat = false;
    bool idatEnded = false;
    bool palette = false;
    bool transparency = false;
    unsigned chunks = 0;
    for (std::size_t offset = 8; bytes.size() - offset >= 12;) {
        const auto length = big32(bytes.data() + offset);
        if (length > bytes.size() - offset - 12 || ++chunks > 4096) {
            return false;
        }
        const auto* chunk = bytes.data() + offset;
        const std::string_view name(reinterpret_cast<const char*>(chunk + 4), 4);
        const auto total = static_cast<std::size_t>(length) + 12;
        if (pngCrc(chunk + 4, total - 8) != big32(chunk + total - 4)) {
            return false;
        }
        if (name == "IHDR") {
            if (offset != 8 || length != 13) {
                return false;
            }
        } else if (name == "PLTE") {
            if (palette || idat || length == 0 || length > 768 || length % 3 != 0) {
                return false;
            }
            palette = true;
        } else if (name == "tRNS") {
            if (transparency || idat || length == 0 || length > 256) {
                return false;
            }
            transparency = true;
        } else if (name == "IDAT") {
            if (idatEnded) {
                return false;
            }
            idat = true;
        } else if (name == "IEND") {
            if (length != 0 || !idat || offset + total != bytes.size()) {
                return false;
            }
            sanitized.insert(sanitized.end(), chunk, chunk + total);
            return true;
        } else {
            // Reject unrecognized critical chunks and animated PNGs.
            if ((chunk[4] & 0x20U) == 0 || name == "acTL" || name == "fcTL" || name == "fdAT") {
                return false;
            }
            idatEnded = idat;
            offset += total;
            continue;
        }
        sanitized.insert(sanitized.end(), chunk, chunk + total);
        offset += total;
    }
    return false;
}

bool jpegSize(const std::vector<unsigned char>& bytes, unsigned& width, unsigned& height)
{
    if (bytes.size() < 6 || bytes[bytes.size() - 2] != 0xff || bytes.back() != 0xd9) {
        return false;
    }
    std::size_t cursor = 2;
    while (cursor < bytes.size() && bytes[cursor++] == 0xff) {
        while (cursor < bytes.size() && bytes[cursor] == 0xff) {
            ++cursor;
        }
        if (bytes.size() - cursor < 3) {
            return false;
        }
        const auto marker = bytes[cursor++];
        const auto length = big16(bytes.data() + cursor);
        if (length < 2 || length > bytes.size() - cursor) {
            return false;
        }
        if (marker == 0xda) {
            return width != 0 && height != 0;
        }
        if (marker == 0xc0 || marker == 0xc1 || marker == 0xc2) {
            if (length < 8 || width != 0 || bytes[cursor + 2] != 8) {
                return false;
            }
            height = big16(bytes.data() + cursor + 3);
            width = big16(bytes.data() + cursor + 5);
        }
        cursor += length;
    }
    return false;
}

std::array<double, side * side> thumbnail(const std::vector<unsigned char>& pixels,
                                          unsigned width, unsigned height)
{
    std::array<double, side * side> sample{};
    for (unsigned y = 0; y < side; ++y) {
        const auto top = y * height / side;
        const auto bottom = std::max(top + 1, (y + 1) * height / side);
        for (unsigned x = 0; x < side; ++x) {
            const auto left = x * width / side;
            const auto right = std::max(left + 1, (x + 1) * width / side);
            double sum = 0;
            for (auto row = top; row < bottom; ++row) {
                for (auto col = left; col < right; ++col) {
                    sum += pixels[row * width + col];
                }
            }
            sample[y * side + x] = sum / ((bottom - top) * (right - left));
        }
    }
    return sample;
}

std::array<double, 64> lowFrequencies(const std::array<double, side * side>& sample)
{
    static const auto basis = [] {
        std::array<std::array<double, side>, side> weights{};
        constexpr double pi = 3.14159265358979323846;
        for (unsigned frequency = 0; frequency < side; ++frequency) {
            for (unsigned position = 0; position < side; ++position) {
                weights[frequency][position] =
                    std::cos(pi * (position + 0.5) * frequency / side) *
                    (frequency == 0 ? std::sqrt(0.5) : 1.0);
            }
        }
        return weights;
    }();
    std::array<double, 64> coefficients{};
    std::size_t count = 0;
    // Diagonal order visits the lowest total frequencies first, excluding DC.
    for (unsigned diagonal = 1; count < coefficients.size(); ++diagonal) {
        for (unsigned vertical = 0; vertical <= diagonal && count < coefficients.size(); ++vertical) {
            const auto horizontal = diagonal - vertical;
            double sum = 0;
            for (unsigned y = 0; y < side; ++y) {
                for (unsigned x = 0; x < side; ++x) {
                    sum += sample[y * side + x] * basis[vertical][y] * basis[horizontal][x];
                }
            }
            coefficients[count++] = sum;
        }
    }
    return coefficients;
}

unsigned char gray(const unsigned char* color)
{
    const unsigned luminance = (77U * color[0] + 150U * color[1] + 29U * color[2] + 128U) / 256U;
    const unsigned alpha = color[3];
    return static_cast<unsigned char>((luminance * alpha + 255U * (255U - alpha) + 127U) / 255U);
}

}  // namespace

bool PerceptualHash::decoderAvailable() noexcept
{
#if defined(DATARECALL_PNG_JPEG) || defined(DATARECALL_WIC)
    return true;
#else
    return false;
#endif
}

bool PerceptualHash::imageCandidate(const std::filesystem::path& path, std::string_view prefix)
{
    if (prefix.substr(0, pngMagic.size()) == pngMagic ||
        prefix.substr(0, jpegMagic.size()) == jpegMagic) {
        return true;
    }
    auto ext = path.extension().generic_u8string();
    for (auto& character : ext) {
        if (character >= 'A' && character <= 'Z') {
            character = static_cast<char>(character - 'A' + 'a');
        }
    }
    constexpr std::array<std::string_view, 13> extensions{
        ".png", ".jpg", ".jpeg", ".jpe", ".gif", ".webp", ".bmp", ".tif",
        ".tiff", ".heic", ".avif", ".svg", ".ico"
    };
    return std::find(extensions.begin(), extensions.end(), ext) != extensions.end();
}

PerceptualResult PerceptualHash::fromEncoded(const std::vector<unsigned char>& bytes)
{
    if (bytes.size() > maxEncodedBytes) {
        return {{}, "Image exceeds the encoded byte limit"};
    }
    if (bytes.empty()) {
        return {{}, "Unsupported or empty image"};
    }

    const std::string_view prefix(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    unsigned width = 0;
    unsigned height = 0;
    ImageFormat format = ImageFormat::jpeg;
    if (prefix.substr(0, pngMagic.size()) == pngMagic) {
        format = ImageFormat::png;
        if (bytes.size() < 33 || big32(bytes.data() + 8) != 13 || prefix.substr(12, 4) != "IHDR") {
            return {{}, "Malformed PNG header"};
        }
        width = big32(bytes.data() + 16);
        height = big32(bytes.data() + 20);
    } else if (prefix.substr(0, jpegMagic.size()) != jpegMagic) {
        return {{}, "Unsupported image format. Use PNG or JPEG"};
    } else if (!jpegSize(bytes, width, height)) {
        return {{}, "Malformed or unsupported JPEG"};
    }
    if (!withinLimits(width, height)) {
        return {{}, "Image dimensions exceed the supported limits"};
    }
    if (!decoderAvailable()) {
        return {{}, "PNG/JPEG decoding is unavailable in this build"};
    }

    std::vector<unsigned char> sanitized;
    if (format == ImageFormat::png && !pngPixels(bytes, sanitized)) {
        return {{}, "Malformed or unsupported PNG chunks"};
    }
    auto rgba = detail::decodeRgba(format == ImageFormat::png ? sanitized : bytes, format,
                                   width, height);
    if (rgba.size() != static_cast<std::size_t>(width) * height * 4) {
        return {{}, "Image decoder rejected the input"};
    }
    std::vector<unsigned char> pixels(rgba.size() / 4);
    for (std::size_t index = 0; index < pixels.size(); ++index) {
        pixels[index] = gray(rgba.data() + 4 * index);
    }
    return fromGray(pixels, width, height);
}

PerceptualResult PerceptualHash::fromGray(const std::vector<unsigned char>& pixels,
                                         unsigned width, unsigned height)
{
    if (!withinLimits(width, height) || pixels.size() != static_cast<std::size_t>(width) * height) {
        return {{}, "Invalid grayscale image dimensions"};
    }
    const auto sample = thumbnail(pixels, width, height);
    const auto extremes = std::minmax_element(sample.begin(), sample.end());
    if (*extremes.second - *extremes.first < 4.0) {
        return {{}, "Image has too little detail for visual matching"};
    }
    const auto coefficients = lowFrequencies(sample);
    auto ordered = coefficients;
    std::sort(ordered.begin(), ordered.end());
    const double median = (ordered[31] + ordered[32]) / 2.0;
    std::uint64_t hash = 0;
    for (std::size_t index = 0; index < coefficients.size(); ++index) {
        if (coefficients[index] > median + 1e-7) {
            hash |= std::uint64_t{1} << index;
        }
    }
    return {hash, {}};
}

}  // namespace datarecall
