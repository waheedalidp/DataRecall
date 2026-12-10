#include "dashboard.hpp"
#include "local_entry.hpp"
#include "sqlite_observation_store.hpp"

#include <charconv>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace datarecall::dashboard {
namespace {
namespace fs = std::filesystem;

void copyFixture(const detail::LocalEntry& source, const char* name, const fs::path& output)
{
    std::error_code error;
    const auto entry = source.openChild(name, error);
    const auto before = error ? detail::EntryMetadata{} : entry.metadata(error);
    constexpr std::size_t limit = 1024 * 1024;
    if (error || before.type != detail::EntryType::regular || before.size == 0 || before.size > limit) {
        throw std::runtime_error("Required synthetic image fixture is missing or exceeds the demo limit");
    }
    std::ifstream input(entry.guardedPath(), std::ios::binary);
    std::vector<char> data(static_cast<std::size_t>(before.size) + 1);
    input.read(data.data(), static_cast<std::streamsize>(data.size()));
    const auto after = entry.metadata(error);
    if (error || !before.sameObservation(after) || input.bad() || !input.eof() ||
        input.gcount() != static_cast<std::streamsize>(before.size)) {
        throw std::runtime_error("Synthetic image fixture changed while being read");
    }
    std::ofstream file(output, std::ios::binary);
    file.write(data.data(), input.gcount());
    file.close();
    if (!file) {
        throw std::runtime_error("Could not create the synthetic image copy");
    }
}

}  // namespace

int prepareDemo(const std::vector<std::filesystem::path>& args)
{
    if (args.size() != 4 || args[0] != "prepare-demo") {
        throw std::invalid_argument("Expected dashboard prepare-demo EMPTY_PRIVATE_DIRECTORY FIXTURE_DIRECTORY PORT");
    }
    const auto requested = args[3].generic_u8string();
    int port = 0;
    const auto parsed = std::from_chars(requested.data(), requested.data() + requested.size(), port);
    if (parsed.ec != std::errc{} || parsed.ptr != requested.data() + requested.size() || port < 1024 || port > 65535) {
        throw std::invalid_argument("Demo port must be between 1024 and 65535");
    }
    const auto root = fs::absolute(args[1]);
    std::error_code error;
    const auto directory = detail::LocalEntry::openRoot(root, error);
    if (error || directory.metadata(error).type != detail::EntryType::directory || error ||
        !fs::is_empty(directory.guardedPath())) {
        throw std::invalid_argument("Select a new, empty private demo directory without symbolic links or junctions");
    }
    const auto source = detail::LocalEntry::openRoot(fs::absolute(args[2]), error);
    if (error || source.metadata(error).type != detail::EntryType::directory || error) {
        throw std::invalid_argument("Synthetic fixture directory is not accessible");
    }

    SQLiteObservationStore(root / "demo.sqlite3").initialize();
    const auto guarded = directory.guardedPath();
    for (const auto* name : {"inputs", "archive", "clean", "visual"}) {
        if (!fs::create_directory(guarded / name)) {
            throw std::runtime_error("Synthetic workspace must be freshly created");
        }
    }
    copyFixture(source, "reference.png", guarded / "inputs" / "reference.png");
    copyFixture(source, "reference.png", guarded / "archive" / "renamed-copy.png");
    copyFixture(source, "resized.png", guarded / "visual" / "resized.png");
    copyFixture(source, "compressed.jpg", guarded / "visual" / "compressed.jpg");

    auto scopes = net::Json::array();
    for (const auto* name : {"archive", "clean", "visual", "unavailable-demo"}) {
        scopes.push_back({{"id", name}, {"directory", (root / name).generic_u8string()},
                          {"known", net::Json::array()}});
    }
    const net::Json config = {{"version", 1}, {"database", (root / "demo.sqlite3").generic_u8string()},
        {"port", port}, {"coordinator", nullptr}, {"scopes", scopes},
        {"inputs", net::Json::array({{{"id", "synthetic-photo"}, {"kind", "file"},
                                      {"path", (root / "inputs" / "reference.png").generic_u8string()}}})}};
    std::ofstream settings(guarded / "synthetic.dashboard.json", std::ios::binary);
    settings << config.dump(2) << '\n';
    settings.close();
    if (!settings) {
        throw std::runtime_error("Could not write the synthetic dashboard config");
    }
    std::cout << "Created synthetic workspace with four configured scopes.\n";
    return 0;
}

}  // namespace datarecall::dashboard
