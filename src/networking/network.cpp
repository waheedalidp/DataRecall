#include "network.hpp"

#include "perceptual_hash.hpp"
#include "queue.hpp"
#include "sqlite_observation_store.hpp"

#include <httplib.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <array>
#include <set>
#include <stdexcept>
#include <type_traits>

namespace datarecall::net {
namespace {

constexpr char loopback[] = "127.0.0.1";
constexpr char media[] = "application/json";

class Peer {
public:
    std::string pin;
    bool agent;
};

int verifyPeer(X509_STORE_CTX* context, void* options)
{
    const auto& peer = *static_cast<const Peer*>(options);
    if (X509_verify_cert(context) != 1) {
        return 0;
    }
    X509* certificate = X509_STORE_CTX_get0_cert(context);
    std::array<unsigned char, 32> digest{};
    unsigned length = 0;
    if (certificate && X509_digest(certificate, EVP_sha256(), digest.data(), &length) == 1 &&
        length == digest.size() && (!peer.agent || X509_check_ip_asc(certificate, loopback, 0) == 1)) {
        std::array<char, 64> actual{};
        std::size_t index = 0;
        for (const unsigned char byte : digest) {
            actual[index++] = "0123456789abcdef"[byte >> 4U];
            actual[index++] = "0123456789abcdef"[byte & 15U];
        }
        if (peer.pin.size() == actual.size() &&
            CRYPTO_memcmp(peer.pin.data(), actual.data(), actual.size()) == 0) {
            return 1;
        }
    }
    X509_STORE_CTX_set_error(context, X509_V_ERR_APPLICATION_VERIFICATION);
    return 0;
}

// cpp-httplib 0.18 exposes OpenSSL directly. Newer builds expose a backend handle.
template<class Endpoint>
auto tlsContext(Endpoint& endpoint, int) -> decltype(static_cast<SSL_CTX*>(endpoint.tls_context()))
{
    return static_cast<SSL_CTX*>(endpoint.tls_context());
}

template<class Endpoint>
SSL_CTX* tlsContext(Endpoint& endpoint, long)
{
    return endpoint.ssl_context();
}

template<class Pool>
Pool* boundedPool()
{
    if constexpr (std::is_constructible_v<Pool, std::size_t, std::size_t, std::size_t>) {
        return new Pool(1, 1, 8);
    } else {
        return new Pool(1, 8);
    }
}

template<class Client>
auto totalTimeout(Client& client, int) -> decltype(client.set_max_timeout(37000), void())
{
    client.set_max_timeout(37000);
}

template<class Client>
void totalTimeout(Client&, long) {}

void secureContext(SSL_CTX* context, const Credentials& tls, Peer& peer)
{
    if (!context || SSL_CTX_set_min_proto_version(context, TLS1_2_VERSION) != 1 ||
        SSL_CTX_use_certificate_chain_file(context, tls.certificate.c_str()) != 1 ||
        SSL_CTX_use_PrivateKey_file(context, tls.key.c_str(), SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(context) != 1 ||
        SSL_CTX_load_verify_locations(context, tls.trust.c_str(), nullptr) != 1 ||
        SSL_CTX_set_max_early_data(context, 0) != 1) {
        throw std::runtime_error("Could not configure required TLS identities and trust");
    }
    SSL_CTX_set_options(context, SSL_OP_NO_TICKET);
    SSL_CTX_set_session_cache_mode(context, SSL_SESS_CACHE_OFF);
    SSL_CTX_set_verify(context, SSL_VERIFY_PEER | SSL_VERIFY_FAIL_IF_NO_PEER_CERT, nullptr);
    SSL_CTX_set_verify_depth(context, 4);
    SSL_CTX_set_cert_verify_callback(context, verifyPeer, &peer);
}

void reply(httplib::Response& response, int status, const Json& body)
{
    auto payload = body.dump();
    if (payload.size() > responseBytes) {
        response.status = 507;
        response.set_content(R"({"version":1,"error":"EVIDENCE_LIMIT"})", media);
        return;
    }
    response.status = status;
    response.set_header("Cache-Control", "no-store");
    response.set_content(std::move(payload), media);
}

void error(httplib::Response& response, int status, const char* reason)
{
    reply(response, status, {{"version", 1}, {"error", reason}});
}

Json request(const Credentials& tls, const Enrollment& agent, const char* route, const Json* body,
             const CancelCheck& cancelled = {})
{
    Peer peer{agent.pin, true};
    httplib::SSLClient client(loopback, agent.port, tls.certificate, tls.key);
    if (!client.is_valid()) {
        throw std::runtime_error("Invalid client TLS configuration");
    }
    secureContext(tlsContext(client, 0), tls, peer);
    client.set_ca_cert_path(tls.trust);
    client.enable_server_certificate_verification(true);
    client.enable_server_hostname_verification(true);
    client.set_follow_location(false);
    client.set_decompress(false);
    client.set_connection_timeout(3, 0);
    client.set_read_timeout(body ? 33 : 3, 0);
    totalTimeout(client, 0);
    client.set_write_timeout(3, 0);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(37);
    std::string payload;
    httplib::Request message;
    message.method = body ? "POST" : "GET";
    message.path = route;
    if (body) {
        message.set_header("Content-Type", media);
        message.body = body->dump();
    }
    message.response_handler = [](const httplib::Response& response) {
        return !response.has_header("Content-Encoding") &&
               response.get_header_value("Content-Type") == media;
    };
    message.content_receiver = [&](const char* bytes, std::size_t count, std::uint64_t, std::uint64_t) {
        if (count > responseBytes - payload.size() || std::chrono::steady_clock::now() >= deadline ||
            (cancelled && cancelled())) {
            return false;
        }
        payload.append(bytes, count);
        return true;
    };
    auto response = client.send(message);
    if (!response) {
        throw std::runtime_error("HTTPS check failed (" + httplib::to_string(response.error()) + ")");
    }
    if (std::chrono::steady_clock::now() >= deadline || (cancelled && cancelled())) {
        throw std::runtime_error("Coordinator check timed out or was cancelled");
    }
    const auto decoded = parse(payload, responseBytes);
    version(decoded.at("version"));
    if (response->status != 200) {
        fields(decoded, {"version", "error"});
        const auto reason = stringField(decoded.at("error"), 64);
        throw std::runtime_error("Agent returned " + Json(reason).dump(-1, ' ', true));
    }
    return decoded;
}

void boundEvidence(Observation& observation)
{
    // Retain positive evidence when its complete listing is too large for the wire.
    auto exceeds = [](const auto& list) {
        return list.size() > 256 || std::any_of(list.begin(), list.end(), [](const auto& item) {
            return item.path.size() > 4096;
        });
    };
    const bool excess = exceeds(observation.exact) || exceeds(observation.visual) ||
        exceeds(observation.gaps) || std::any_of(observation.gaps.begin(), observation.gaps.end(),
        [](const auto& item) { return item.reason.size() > 1024; });
    if (!excess && encode(observation).dump(-1, ' ', false, Json::error_handler_t::replace).size() <
                   responseBytes - 1024) {
        return;
    }
    if (observation.exact.size() > 1) {
        observation.exact.resize(1);
    }
    if (observation.visual.size() > 1) {
        observation.visual.resize(1);
    }
    observation.gaps = {{{}, "Additional scan evidence exceeds protocol limits."}};
    if (observation.exact.empty()) {
        observation.state = VerificationState::unknown;
    } else if (observation.exact.front().path.size() > 4096) {
        observation.exact.front().path = "[exact location exceeds protocol path limit]";
    }
    if (!observation.visual.empty() && observation.visual.front().path.size() > 4096) {
        observation.visual.clear();
    }
}

void handleVerify(const httplib::Request& request, httplib::Response& response, const AgentConfig& config,
                  const RemoteStore& replay, const CancelCheck& cancelled)
{
    const auto body = parse(request.body, requestBytes);
    fields(body, {"version", "agent", "scope", "request", "sent_ms", "policy", "threshold", "fingerprint"});
    try {
        version(body.at("version"));
    } catch (const std::invalid_argument&) {
        error(response, 400, "UNSUPPORTED_VERSION");
        return;
    }
    const auto scopeId = identifier(body.at("scope"));
    const auto scope = std::find_if(config.scopes.begin(), config.scopes.end(), [&](const ScopeConfig& item) {
        return item.id == scopeId;
    });
    if (identifier(body.at("agent")) != config.id || scope == config.scopes.end()) {
        error(response, 403, "ENROLLMENT_OR_SCOPE_DENIED");
        return;
    }
    const auto id = stringField(body.at("request"), 32);
    const auto sent = number(body.at("sent_ms"), 0, lastEpoch);
    const auto policy = decodePolicy(body.at("policy"));
    const auto threshold = static_cast<unsigned>(number(body.at("threshold"), 0,
        policy == VerificationPolicy::exactOnly ? 0 : 64));
    const auto reference = readFingerprint(body.at("fingerprint"), policy);
    if (!replay.reserve(id, sent, nowMs())) {
        error(response, 409, "STALE_REPLAYED_OR_LIMITED_REQUEST");
        return;
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(config.scanSeconds);
    const auto report = DeletionVerifier{}.verify({reference, {scope->directory}, scope->known, policy, threshold},
        [&] { return std::chrono::steady_clock::now() >= deadline || (cancelled && cancelled()); });
    auto observations = makeObservations(reference, report, threshold);
    if (observations.size() != 1) {
        error(response, 503, "OBSERVATION_UNAVAILABLE");
        return;
    }
    auto& observation = observations.front();
    boundEvidence(observation);
    reply(response, 200, {{"version", 1}, {"agent", config.id}, {"scope", scopeId}, {"request", id},
                          {"observation", encode(observation)}});
}


}  // namespace

void serve(const AgentConfig& config, const CancelCheck& cancelled)
{
    const RemoteStore replay(config.ledger);
    replay.migrate();
    Peer peer{config.coordinatorPin, false};
    httplib::SSLServer server(config.tls.certificate.c_str(), config.tls.key.c_str(), config.tls.trust.c_str());
    if (!server.is_valid()) {
        throw std::runtime_error("Unable to initialize agent TLS");
    }
    secureContext(tlsContext(server, 0), config.tls, peer);
    server.new_task_queue = [] { return boundedPool<httplib::ThreadPool>(); };
    server.set_keep_alive_max_count(1);
    server.set_read_timeout(3, 0);
    server.set_write_timeout(3, 0);
    server.set_payload_max_length(requestBytes);
    server.set_pre_routing_handler([](const httplib::Request& incoming, httplib::Response& response) {
        if (incoming.has_header("Content-Encoding") || !incoming.params.empty()) {
            error(response, 400, "UNSUPPORTED_HTTP_FIELDS");
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });
    server.set_error_handler([](const httplib::Request&, httplib::Response& response) {
        if (response.body.empty()) {
            error(response, response.status, "HTTP_REQUEST_REJECTED");
        }
    });
    server.Get("/v1/health", [&](const httplib::Request&, httplib::Response& response) {
        reply(response, 200, {{"version", 1}, {"agent", config.id}, {"status", "ready"}});
    });
    server.Get("/v1/scopes", [&](const httplib::Request&, httplib::Response& response) {
        auto ids = Json::array();
        for (const auto& scope : config.scopes) {
            ids.push_back(scope.id);
        }
        reply(response, 200, {{"version", 1}, {"agent", config.id}, {"scopes", ids},
                              {"visual", PerceptualHash::decoderAvailable()}});
    });
    server.Post("/v1/verify", [&](const httplib::Request& incoming, httplib::Response& response) {
        if (incoming.has_header("Content-Encoding") || incoming.get_header_value("Content-Type") != media) {
            error(response, 415, "UNSUPPORTED_CONTENT_TYPE");
            return;
        }
        try {
            handleVerify(incoming, response, config, replay, cancelled);
        } catch (const Json::exception&) {
            error(response, 400, "MALFORMED_OR_INVALID_MESSAGE");
        } catch (const std::invalid_argument&) {
            error(response, 400, "INVALID_MESSAGE_OR_EVIDENCE");
        } catch (const std::exception&) {
            error(response, 503, "OBSERVATION_UNAVAILABLE");
        }
    });
    if (!server.listen(loopback, config.port)) {
        throw std::runtime_error("Unable to listen on the configured loopback port");
    }
}

Coordinator::Coordinator(CoordinatorConfig config) : config_(std::move(config)) {}

std::vector<std::pair<std::string, std::string>> Coordinator::status() const
{
    std::vector<std::pair<std::string, std::string>> output;
    for (const auto& agent : config_.agents) {
        try {
            const auto health = request(config_.tls, agent, "/v1/health", nullptr);
            fields(health, {"version", "agent", "status"});
            if (health.at("agent") != agent.id || health.at("status") != "ready") {
                throw std::runtime_error("Incompatible agent identity or health response");
            }
            const auto info = request(config_.tls, agent, "/v1/scopes", nullptr);
            fields(info, {"version", "agent", "scopes", "visual"});
            if (info.at("agent") != agent.id || !info.at("scopes").is_array() || info.at("scopes").size() > 64) {
                throw std::runtime_error("Incompatible agent scope response");
            }
            std::set<std::string> scopes;
            for (const auto& id : info.at("scopes")) {
                if (!scopes.insert(identifier(id)).second) {
                    throw std::runtime_error("Agent returned a duplicate scope");
                }
            }
            for (const auto& id : agent.scopes) {
                if (scopes.count(id) == 0) {
                    throw std::runtime_error("An enrolled scope is unavailable on the agent");
                }
            }
            output.emplace_back(agent.id, flag(info.at("visual")) ? "READY (PNG/JPEG)" : "READY (exact only)");
        } catch (const std::exception& ex) {
            output.emplace_back(agent.id, std::string("UNKNOWN - ") + ex.what());
        }
    }
    return output;
}

std::vector<RemoteCheck> Coordinator::verify(const CancelCheck& cancelled) const
{
    const auto reference = SQLiteObservationStore(config_.database).reference(config_.referenceId);
    if (!reference) {
        throw std::runtime_error("Saved reference ID does not exist in the coordinator database");
    }
    const RemoteStore store(config_.database);
    store.migrate();
    const auto fp = fingerprint(*reference, config_.policy);
    const auto policy = config_.policy == VerificationPolicy::exactOnly ? "exact" : "visual";
    dsa::Queue pending;
    dsa::HashTable agentIndex;
    for (std::size_t i = 0; i < config_.agents.size(); ++i) {
        const auto& agent = config_.agents[i];
        agentIndex.insert(agent.id, std::to_string(i));
        for (const auto& scope : agent.scopes) {
            pending.enqueue(agent.id + '/' + scope);
        }
    }
    std::vector<RemoteCheck> output;
    while (const auto job = pending.dequeue()) {
        const auto split = job->find('/');
        const auto* index = agentIndex.search(job->substr(0, split));
        if (!index) {
            throw std::logic_error("Queued agent is missing from the enrollment index");
        }
        const auto indices = index->forward();
        const auto& agent = config_.agents.at(static_cast<std::size_t>(std::stoul(indices.at(0))));
        RemoteCheck check;
        check.requestId = newObservationId();
        check.agentId = agent.id;
        check.peerPin = agent.pin;
        check.scope = job->substr(split + 1);
        check.referenceId = reference->id;
        check.sha256 = reference->sha256;
        check.sentMs = nowMs();
        check.policy = config_.policy;
        check.threshold = config_.threshold;
        try {
            if (cancelled && cancelled()) {
                throw std::runtime_error("Cancelled before sending the request");
            }
            const Json body = {{"version", 1}, {"agent", agent.id}, {"scope", check.scope},
                {"request", check.requestId}, {"sent_ms", check.sentMs}, {"policy", policy},
                {"threshold", check.threshold}, {"fingerprint", fp}};
            const auto response = request(config_.tls, agent, "/v1/verify", &body, cancelled);
            fields(response, {"version", "agent", "scope", "request", "observation"});
            if (response.at("agent") != agent.id || response.at("scope") != check.scope ||
                response.at("request") != check.requestId) {
                throw std::runtime_error("Remote response identity or request correlation mismatch");
            }
            auto observation = decode(response.at("observation"));
            if (config_.policy == VerificationPolicy::exactAndVisual &&
                (observation.perceptual != reference->perceptual ||
                 observation.algorithm != (reference->perceptual ? reference->perceptualAlgorithm : ""))) {
                throw std::runtime_error("Remote response visual fingerprint or algorithm mismatch");
            }
            const auto received = nowMs();
            check.receivedMs = std::max(check.sentMs, received);
            if (received < check.sentMs) {
                observation.identityAmbiguous = true;
                if (observation.gaps.size() == 256) {
                    observation.gaps.pop_back();
                }
                observation.gaps.push_back({{}, "Coordinator clock moved backwards during the request."});
                if (observation.exact.empty()) {
                    observation.state = VerificationState::unknown;
                }
            }
            check.observation = std::move(observation);
            check.validate();
        } catch (const std::exception& ex) {
            check.observation.reset();
            check.failure = std::string(ex.what()).substr(0, 256);
            check.receivedMs = std::max(check.sentMs, nowMs());
        }
        output.push_back(std::move(check));
    }
    store.append(output);
    return output;
}

}  // namespace datarecall::net
