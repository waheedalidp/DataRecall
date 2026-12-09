#include "scan_cli.hpp"
#include "file_scanner.hpp"

#include <csignal>
#include <iomanip>
#include <iostream>
#include <string>

namespace datarecall {
namespace {

volatile std::sig_atomic_t interrupted = 0;

void requestStop(int)
{
    interrupted = 1;
}

}  // namespace

CliCancellation::CliCancellation()
{
    interrupted = 0;
    previous_ = std::signal(SIGINT, requestStop);
}

CliCancellation::~CliCancellation()
{
    if (previous_ != SIG_ERR) {
        std::signal(SIGINT, previous_);
    }
}

bool CliCancellation::requested() const noexcept
{
    return interrupted != 0;
}

std::string quotedPath(const std::string& path)
{
    constexpr char hex[] = "0123456789abcdef";
    std::string output = "\"";
    for (const char character : path) {
        const auto byte = static_cast<unsigned char>(character);
        if (byte < 32 || byte == 127) {
            output += "\\x";
            output += hex[byte >> 4];
            output += hex[byte & 0x0f];
        } else {
            if (character == '"' || character == '\\') {
                output += '\\';
            }
            output += character;
        }
    }
    return output + '"';
}

int runScan(const std::filesystem::path& root)
{
    const CliCancellation cancellation;
    const auto result = FileScanner{}.scan(root, [&] { return cancellation.requested(); });

    std::cout << "Authorized scan directory: " << quotedPath(result.root.generic_u8string())
              << "\nFiles discovered: " << result.files.size()
              << "\nFiles fingerprinted: " << result.fingerprinted
              << "\nUnreadable or skipped files: " << result.files.size() - result.fingerprinted
              << "\nUnreadable or skipped entries: " << result.skippedEntries << '\n';
    for (const auto& file : result.files) {
        if (file.fingerprint) {
            std::cout << *file.fingerprint << "  " << quotedPath(file.relativePath.generic_u8string())
                      << '\n';
        }
    }

    std::cout << "Identical fingerprint groups:\n";
    bool foundGroup = false;
    for (const auto& digest : result.distinctFingerprints()) {
        const auto locations = result.fingerprintIndex().search(digest)->forward();
        if (locations.size() > 1) {
            foundGroup = true;
            std::cout << "  " << digest << '\n';
            for (const auto& location : locations) {
                std::cout << "    " << quotedPath(location) << '\n';
            }
        }
    }
    if (!foundGroup) {
        std::cout << "  (none)\n";
    }

    for (const auto& issue : result.issues) {
        std::cerr << quotedPath(issue.relativePath.generic_u8string()) << ": "
                  << issue.message << '\n';
    }
    const auto elapsed = std::chrono::duration<double, std::milli>(result.elapsed).count();
    std::cout << "Scan status: " << (result.complete() ? "COMPLETE"
                                        : result.interrupted ? "INTERRUPTED" : "INCOMPLETE")
              << "\nElapsed: " << std::fixed << std::setprecision(3) << elapsed << " ms\n"
              << std::flush;
    if (!std::cout || !std::cerr) {
        return 1;
    }
    return result.interrupted ? 130 : result.complete() ? 0 : 2;
}

}  // namespace datarecall
