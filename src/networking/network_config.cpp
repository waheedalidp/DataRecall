#include "network.hpp"
#include "local_entry.hpp"

#include <array>
#include <fstream>
#include <set>
#include <stdexcept>

namespace datarecall::net {
namespace {

namespace fs = std::filesystem;
constexpr std::size_t configBytes = 65536;

Json loadConfig(const fs::path& path)
{
    std::error_code error;
    const auto absolute = fs::absolute(path);
    const auto parent = detail::LocalEntry::openRoot(absolute.parent_path(), error);
    if (error) {
        throw std::invalid_argument("Network configuration parent directory is unsafe or inaccessible");
    }
    const auto file = parent.openChild(absolute.filename(), error);
    if (error || file.metadata(error).type != detail::EntryType::regular || error) {
        throw std::invalid_argument("Network configuration is not an accessible regular file");
    }
    std::ifstream input(file.guardedPath(), std::ios::binary);
    std::array<char, configBytes + 1> bytes{};
    input.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (input.bad() || !input.eof() || input.gcount() <= 0) {
        throw std::invalid_argument("Could not read a bounded network configuration");
    }
    return parse(std::string_view(bytes.data(), static_cast<std::size_t>(input.gcount())), configBytes);
}

fs::path pathField(const Json& value)
{
    const auto text = stringField(value, 4096);
    const auto path = fs::u8path(text);
    if (!path.is_absolute()) {
        throw std::invalid_argument("Network configuration paths must be absolute");
    }
    for (const auto& component : path) {
        if (component == fs::path("..")) {
            throw std::invalid_argument("Parent path components are prohibited in network configuration");
        }
    }
    return path;
}

std::string pemPath(const Json& value)
{
    const auto path = pathField(value);
    std::error_code error;
    const auto parent = detail::LocalEntry::openRoot(path.parent_path(), error);
    if (error) {
        throw std::invalid_argument("TLS credential parent directory is unsafe or inaccessible");
    }
    const auto entry = parent.openChild(path.filename(), error);
    if (error || entry.metadata(error).type != detail::EntryType::regular || error) {
        throw std::invalid_argument("TLS credential path must name a guarded regular file");
    }
    return path.string();
}

Credentials credentials(const Json& value)
{
    fields(value, {"certificate", "key", "trust"});
    return {pemPath(value.at("certificate")), pemPath(value.at("key")), pemPath(value.at("trust"))};
}

std::string pinField(const Json& value)
{
    const auto text = stringField(value, 64);
    if (!hex(text, 64)) {
        throw std::invalid_argument("TLS pin must be a 64-character lowercase SHA-256 certificate fingerprint");
    }
    return text;
}

void arrayBound(const Json& list, std::size_t max, bool allowEmpty = false)
{
    if (!list.is_array() || (!allowEmpty && list.empty()) || list.size() > max) {
        throw std::invalid_argument("Network configuration list exceeds its bounds");
    }
}

int portField(const Json& value)
{
    return static_cast<int>(number(value, 1024, 65535));
}

}  // namespace

AgentConfig loadAgentConfig(const fs::path& file)
{
    const auto config = loadConfig(file);
    fields(config, {"version", "id", "port", "tls", "coordinator_pin", "replay_database", "scan_seconds", "scopes"});
    version(config.at("version"));
    AgentConfig result;
    result.id = identifier(config.at("id"));
    result.port = portField(config.at("port"));
    result.tls = credentials(config.at("tls"));
    result.coordinatorPin = pinField(config.at("coordinator_pin"));
    result.ledger = pathField(config.at("replay_database"));
    result.scanSeconds = static_cast<unsigned>(number(config.at("scan_seconds"), 1, 30));
    const auto& scopes = config.at("scopes");
    arrayBound(scopes, 64);
    std::set<std::string> ids;
    std::set<fs::path, CopyLocationLess> directories;
    for (const auto& entry : scopes) {
        fields(entry, {"id", "directory", "known"});
        ScopeConfig scope;
        scope.id = identifier(entry.at("id"));
        scope.directory = pathField(entry.at("directory"));
        if (!ids.insert(scope.id).second || !directories.insert(copyLocationKey(scope.directory)).second) {
            throw std::invalid_argument("Duplicate agent scope ID or directory");
        }
        const auto& known = entry.at("known");
        arrayBound(known, 256, true);
        for (const auto& location : known) {
            scope.known.push_back(pathField(location));
        }
        result.scopes.push_back(std::move(scope));
    }
    return result;
}

CoordinatorConfig loadCoordinatorConfig(const fs::path& file)
{
    const auto config = loadConfig(file);
    fields(config, {"version", "tls", "database", "reference", "policy", "threshold", "agents"});
    version(config.at("version"));
    CoordinatorConfig result;
    result.tls = credentials(config.at("tls"));
    result.database = pathField(config.at("database"));
    result.referenceId = stringField(config.at("reference"), 32);
    if (!hex(result.referenceId, 32)) {
        throw std::invalid_argument("Invalid saved reference ID");
    }
    result.policy = decodePolicy(config.at("policy"));
    result.threshold = static_cast<unsigned>(number(config.at("threshold"), 0,
         result.policy == VerificationPolicy::exactOnly ? 0 : 64));
    const auto& agents = config.at("agents");
    arrayBound(agents, 16);
    std::set<std::string> ids;
    std::set<std::string> pins;
    std::set<int> ports;
    std::size_t total = 0;
    for (const auto& entry : agents) {
        fields(entry, {"id", "port", "pin", "scopes"});
        Enrollment agent;
        agent.id = identifier(entry.at("id"));
        agent.pin = pinField(entry.at("pin"));
        agent.port = portField(entry.at("port"));
        if (!ids.insert(agent.id).second || !pins.insert(agent.pin).second || !ports.insert(agent.port).second) {
            throw std::invalid_argument("Duplicate enrolled agent ID, certificate, or endpoint");
        }
        const auto& scopes = entry.at("scopes");
        arrayBound(scopes, 64);
        if ((total += scopes.size()) > 64) {
            throw std::invalid_argument("Too many requested scope checks");
        }
        std::set<std::string> seen;
        for (const auto& item : scopes) {
            auto id = identifier(item);
            if (!seen.insert(id).second) {
                throw std::invalid_argument("Duplicate requested scope");
            }
            agent.scopes.push_back(std::move(id));
        }
        result.agents.push_back(std::move(agent));
    }
    return result;
}

}  // namespace datarecall::net
