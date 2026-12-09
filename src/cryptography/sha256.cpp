#include "sha256.hpp"

#include <openssl/evp.h>

#include <array>
#include <istream>
#include <limits>
#include <memory>
#include <utility>

namespace datarecall {

Sha256Result Sha256::hash(std::istream& input, const CancelCheck& cancelled,
                          const ChunkVisitor& visit)
{
    Sha256Result result;
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> context(EVP_MD_CTX_new(),
                                                                EVP_MD_CTX_free);
    if (!context || EVP_DigestInit_ex(context.get(), EVP_sha256(), nullptr) != 1) {
        result.error = "OpenSSL could not initialize SHA-256";
        return result;
    }

    std::array<char, 64 * 1024> buffer{};
    for (;;) {
        if (cancelled && cancelled()) {
            result.interrupted = true;
            return result;
        }

        bool readThrew = false;
        try {
            input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        } catch (const std::ios_base::failure&) {
            readThrew = true;
        }
        if (input.bad() || (input.fail() && !input.eof()) || (readThrew && !input.eof())) {
            result.error = "Could not read the complete file";
            return result;
        }

        const auto count = static_cast<std::size_t>(input.gcount());
        if (count > std::numeric_limits<std::uintmax_t>::max() - result.bytesRead) {
            result.error = "File byte count overflowed";
            return result;
        }
        if (count && EVP_DigestUpdate(context.get(), buffer.data(), count) != 1) {
            result.error = "OpenSSL could not update SHA-256";
            return result;
        }
        result.bytesRead += count;
        if (count && visit) {
            visit({buffer.data(), count});
        }
        if (input.eof()) {
            break;
        }
    }

    if (cancelled && cancelled()) {
        result.interrupted = true;
        return result;
    }

    std::array<unsigned char, EVP_MAX_MD_SIZE> digest{};
    unsigned int length = 0;
    if (EVP_DigestFinal_ex(context.get(), digest.data(), &length) != 1 || length != 32) {
        result.error = "OpenSSL could not finalize SHA-256";
        return result;
    }

    constexpr char hex[] = "0123456789abcdef";
    std::string fingerprint;
    fingerprint.reserve(64);
    for (unsigned int index = 0; index < length; ++index) {
        fingerprint.push_back(hex[digest[index] >> 4]);
        fingerprint.push_back(hex[digest[index] & 0x0f]);
    }
    result.fingerprint = std::move(fingerprint);
    return result;
}

}  // namespace datarecall
