#include "dashboard.hpp"
#include "local_entry.hpp"

#include <array>
#include <fstream>
#include <set>
#include <stdexcept>

namespace datarecall::dashboard {
namespace {
namespace fs = std::filesystem;
using net::Json;

fs::path absolutePath(const Json& value)
{
    const auto path = fs::u8path(net::stringField(value, 4096));
    if (!path.is_absolute()) {
        throw std::invalid_argument("Dashboard configuration paths must be absolute");
    }
    for (const auto& component : path) {
        if (component == "..") {
            throw std::invalid_argument("Dashboard configuration prohibits parent path components");
        }
    }
    return path;
}

Json readConfig(const fs::path& path)
{
    const auto absolute = fs::absolute(path);
    std::error_code error;
    const auto parent = detail::LocalEntry::openRoot(absolute.parent_path(), error);
    if (error) {
        throw std::invalid_argument("Dashboard config directory is inaccessible or unsafe");
    }
    const auto entry = parent.openChild(absolute.filename(), error);
    if (error || entry.metadata(error).type != detail::EntryType::regular || error) {
        throw std::invalid_argument("Dashboard config must be a guarded regular file");
    }
    constexpr std::size_t limit = 65536;
    std::array<char, limit + 1> bytes{};
    std::ifstream input(entry.guardedPath(), std::ios::binary);
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (input.bad() || !input.eof() || input.gcount() <= 0) {
        throw std::invalid_argument("Could not read bounded dashboard configuration");
    }
    return net::parse(std::string_view(bytes.data(), static_cast<std::size_t>(input.gcount())), limit);
}

bool contains(const fs::path& root, const fs::path& path)
{
    const CopyLocationLess less;
    const auto scope = copyLocationKey(root);
    auto current = copyLocationKey(path);
    for (;;) {
        if (!less(scope, current) && !less(current, scope)) {
            return true;
        }
        const auto parent = current.parent_path();
        if (parent.empty() || parent == current) {
            return false;
        }
        current = parent;
    }
}

void checkList(const Json& values, std::size_t max)
{
    if (!values.is_array() || values.size() > max) {
        throw std::invalid_argument("Dashboard configuration list exceeds its bound");
    }
}

}  // namespace

Config loadConfig(const fs::path& path)
{
    const auto json = readConfig(path);
    net::fields(json, {"version", "database", "port", "inputs", "scopes", "coordinator"});
    net::version(json.at("version"));
    Config result;
    result.database = absolutePath(json.at("database"));
    result.port = static_cast<int>(net::number(json.at("port"), 1024, 65535));
    std::set<std::string> ids;
    const auto& inputs = json.at("inputs");
    checkList(inputs, 32);
    for (const auto& item : inputs) {
        net::fields(item, {"id", "path", "kind"});
        const auto id = net::identifier(item.at("id"));
        const auto kind = net::stringField(item.at("kind"), 16);
        const auto file = absolutePath(item.at("path"));
        const CopyLocationLess less;
        const auto evidence = copyLocationKey(result.database);
        const auto candidate = copyLocationKey(file);
        const bool isDatabase = !less(evidence, candidate) && !less(candidate, evidence);
        if (isDatabase || !ids.insert(id).second || (kind != "file" && kind != "record") ||
            (kind == "record" && file.extension() != ".drr")) {
            throw std::invalid_argument("Invalid or duplicate approved reference input");
        }
        result.inputs.push_back({id, file, kind == "record"});
    }
    ids.clear();
    std::set<fs::path, CopyLocationLess> directories;
    const auto& scopes = json.at("scopes");
    checkList(scopes, 8);
    for (const auto& item : scopes) {
        net::fields(item, {"id", "directory", "known"});
        net::ScopeConfig scope;
        scope.id = net::identifier(item.at("id"));
        scope.directory = absolutePath(item.at("directory"));
        if (scope.directory == scope.directory.root_path() || !ids.insert(scope.id).second ||
            !directories.insert(copyLocationKey(scope.directory)).second) {
            throw std::invalid_argument("Whole-drive or duplicate dashboard scope");
        }
        if (contains(scope.directory, result.database)) {
            throw std::invalid_argument("Dashboard database must be outside every selected scan scope");
        }
        const auto& known = item.at("known");
        checkList(known, 64);
        for (const auto& location : known) {
            scope.known.push_back(absolutePath(location));
        }
        result.scopes.push_back(std::move(scope));
    }
    if (!json.at("coordinator").is_null()) {
        result.coordinator = net::loadCoordinatorConfig(absolutePath(json.at("coordinator")));
        result.coordinator->database = result.database;
        if (result.coordinator->agents.size() > 8) {
            throw std::invalid_argument("Dashboard supports at most eight enrolled agents");
        }
    }
    return result;
}

}  // namespace datarecall::dashboard
