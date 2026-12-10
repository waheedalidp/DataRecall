#include "dashboard_evidence.hpp"
#include "dashboard_assets.hpp"
#include "queue.hpp"

#include <httplib.h>
#include <openssl/crypto.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <condition_variable>
#include <csignal>
#include <deque>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <stdexcept>
#include <thread>
#include <type_traits>

namespace datarecall::dashboard {
namespace {
using net::Json;
using Clock = std::chrono::steady_clock;
constexpr char loopback[] = "127.0.0.1";
constexpr char jsonType[] = "application/json";
constexpr std::size_t pageSize = 20;

class ApiError : public std::runtime_error {
public:
    ApiError(int status, const char* reason) : std::runtime_error(reason), status(status) {}
    int status;
};

bool secretEqual(std::string_view a, std::string_view b)
{
    return a.size() == b.size() && CRYPTO_memcmp(a.data(), b.data(), a.size()) == 0;
}

void jsonReply(httplib::Response& response, const Json& payload, int status = 200)
{
    response.status = status;
    auto bytes = payload.dump(-1, ' ', false, Json::error_handler_t::replace);
    if (bytes.size() > 2 * 1024 * 1024) {
        response.status = 413;
        bytes = R"({"error":"Response limit exceeded. Narrow the evidence query."})";
    }
    response.set_content(std::move(bytes), jsonType);
}

void fail(httplib::Response& response, int status, const char* message)
{
    jsonReply(response, {{"error", message}}, status);
}

Json body(const httplib::Request& request)
{
    if (request.get_header_value_count("Content-Type") != 1 ||
        request.get_header_value("Content-Type") != jsonType) {
        throw ApiError(415, "Expected application/json");
    }
    return net::parse(request.body, net::requestBytes);
}

std::string idValue(const Json& value)
{
    const auto id = net::stringField(value, 32);
    if (!net::hex(id, 32)) {
        throw ApiError(400, "Expected a valid evidence identifier");
    }
    return id;
}

std::string queryValue(const httplib::Request& request, const char* name)
{
    if (request.get_param_value_count(name) > 1) {
        throw ApiError(400, "Duplicate query parameter");
    }
    return request.get_param_value(name);
}

std::size_t pageOffset(const httplib::Request& request)
{
    const auto query = queryValue(request, "offset");
    if (query.empty()) {
        return 0;
    }
    std::size_t result = 0;
    const auto parsed = std::from_chars(query.data(), query.data() + query.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != query.data() + query.size() || result > 1000000) {
        throw ApiError(400, "Invalid page offset");
    }
    return result;
}

class Session {
public:
    std::string csrf;
    Clock::time_point expires;
};

class Sessions {
public:
    const std::string passcode = newObservationId() + newObservationId();

    std::pair<std::string, std::string> login(const std::string& code)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = Clock::now();
        while (!failures_.empty() && now - failures_.front() >= std::chrono::minutes(1)) {
            failures_.pop_front();
        }
        if (failures_.size() >= 8) {
            throw ApiError(429, "Login temporarily rate limited");
        }
        if (!secretEqual(passcode, code)) {
            failures_.push_back(now);
            throw ApiError(401, "Incorrect dashboard passcode");
        }
        for (auto it = sessions_.begin(); it != sessions_.end();) {
            it = it->second.expires <= now ? sessions_.erase(it) : std::next(it);
        }
        if (sessions_.size() >= 4) {
            const auto oldest = std::min_element(sessions_.begin(), sessions_.end(), [](const auto& a, const auto& b) {
                return a.second.expires < b.second.expires;
            });
            sessions_.erase(oldest);
        }
        const auto token = newObservationId() + newObservationId();
        const auto csrf = newObservationId() + newObservationId();
        sessions_.emplace(token, Session{csrf, now + std::chrono::hours(8)});
        return {token, csrf};
    }

    std::string check(const httplib::Request& request, bool post)
    {
        const auto token = cookie(request);
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = sessions_.find(token);
        if (it == sessions_.end() || it->second.expires <= Clock::now()) {
            throw ApiError(401, "Sign in to the dashboard");
        }
        if (post && (request.get_header_value_count("X-DataRecall-CSRF") != 1 ||
                     !secretEqual(it->second.csrf, request.get_header_value("X-DataRecall-CSRF")))) {
            throw ApiError(403, "Invalid CSRF token");
        }
        return it->second.csrf;
    }

    void logout(const httplib::Request& request)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        sessions_.erase(cookie(request));
    }

private:
    static std::string cookie(const httplib::Request& request)
    {
        if (request.get_header_value_count("Cookie") != 1) {
            return {};
        }
        std::string_view field;
        const auto raw = request.get_header_value("Cookie");
        std::string_view entries(raw);
        std::string session;
        while (!entries.empty()) {
            const auto end = entries.find(';');
            field = entries.substr(0, end);
            entries = end == std::string_view::npos ? std::string_view{} : entries.substr(end + 1);
            while (!field.empty() && field.front() == ' ') {
                field.remove_prefix(1);
            }
            if (field.substr(0, 11) == "datarecall=") {
                const auto token = field.substr(11);
                if (!session.empty() || !net::hex(token, 64)) {
                    return {};
                }
                session = token;
            }
        }
        return session;
    }

    std::mutex mutex_;
    std::map<std::string, Session> sessions_;
    std::deque<Clock::time_point> failures_;
};

class Job {
public:
    std::string id;
    std::string operation;
    std::string reference;
    std::vector<std::string> scopes;
    VerificationPolicy policy = VerificationPolicy::exactOnly;
    unsigned threshold = 0;
    std::string state = "queued";
    std::string error;
    Json result = nullptr;
    std::atomic<bool> cancel{false};
};

class Dashboard {
public:
    explicit Dashboard(Config config);
    ~Dashboard();
    Dashboard(const Dashboard&) = delete;
    Dashboard& operator=(const Dashboard&) = delete;
    void routes(httplib::Server& server);

    Config config;
    Sessions sessions;

private:
    SQLiteObservationStore store_;
    net::RemoteStore remote_;
    std::mutex mutex_;
    std::condition_variable condition_;
    dsa::Queue queue_;
    std::map<std::string, std::shared_ptr<Job>> jobs_;
    std::deque<std::string> jobOrder_;
    Json health_ = Json::object();
    bool stopping_ = false;
    std::thread worker_;

    Json listReferences(const httplib::Request& request) const;
    Json listedScopes() const;
    Json history(const httplib::Request& request, bool events) const;
    Json report(const std::string& id) const;
    Json summary() const;
    Json agents();
    Json registerInput(const Json& input);
    std::string enqueue(const Json& input);
    Json job(const std::string& id, bool cancel);
    Json execute(const Job& job);
    Json observeLocal(const Job& job, const CancelCheck& cancel);
    Json observeRemote(const Job& job, const CancelCheck& cancel) const;
    void work();
};

Dashboard::Dashboard(Config configValue)
    : config(std::move(configValue)), store_(config.database), remote_(config.database)
{
    store_.initialize();
    remote_.enableReports();
    worker_ = std::thread(&Dashboard::work, this);
}

Dashboard::~Dashboard()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        for (const auto& item : jobs_) {
            item.second->cancel.store(true, std::memory_order_relaxed);
        }
    }
    condition_.notify_one();
    worker_.join();
}

Json Dashboard::listReferences(const httplib::Request& request) const
{
    const auto offset = pageOffset(request);
    auto data = Json::array();
    for (const auto& row : store_.references(pageSize + 1, offset)) {
        data.push_back(referenceJson(row));
    }
    const bool more = data.size() > pageSize;
    if (more) {
        data.erase(data.end() - 1);
    }
    return {{"items", data}, {"more", more}, {"offset", offset}};
}

Json Dashboard::listedScopes() const
{
    auto scopes = Json::array();
    auto inputs = Json::array();
    for (const auto& item : config.scopes) {
        scopes.push_back({{"id", item.id}, {"kind", "local"}});
    }
    for (const auto& item : config.inputs) {
        inputs.push_back({{"id", item.id}, {"kind", item.record ? "record" : "file"}});
    }
    if (config.coordinator) {
        for (const auto& agent : config.coordinator->agents) {
            for (const auto& scope : agent.scopes) {
                scopes.push_back({{"id", agent.id + "/" + scope}, {"kind", "remote"}});
            }
        }
    }
    return {{"scopes", scopes}, {"inputs", inputs},
            {"remote_verification", config.coordinator.has_value() && net::reliableHttpDeadline()}};
}

Json Dashboard::history(const httplib::Request& request, bool events) const
{
    auto rows = Json::array();
    const auto source = queryValue(request, "source");
    const auto reference = queryValue(request, "reference");
    if (!reference.empty()) {
        idValue(reference);
    }
    DatabasePage page;
    page.limit = pageSize + 1;
    page.offset = pageOffset(request);
    page.newestFirst = true;
    if (!reference.empty()) {
        page.referenceId = reference;
    }
    bool more = false;
    if (source.empty() || source == "local") {
        const auto local = store_.history(page, events);
        more = local.size() > pageSize;
        for (const auto& row : local) {
            rows.push_back(localJson(row));
        }
    } else if (source == "remote") {
        const auto remote = remote_.history(page.limit, page.offset);
        more = remote.size() > pageSize;
        for (std::size_t index = 0; index < std::min(remote.size(), pageSize); ++index) {
            const auto& row = remote[index];
            const auto type = row.assessment.type;
            if ((!events || type == HistoryEvent::confirmedReappearance || type == HistoryEvent::possibleVisualReappearance) &&
                (reference.empty() || row.referenceId == reference)) {
                rows.push_back(remoteJson(row));
            }
        }
    } else {
        throw ApiError(400, "Invalid history source");
    }
    if (rows.size() > pageSize) {
        rows.erase(rows.end() - 1);
    }
    return {{"items", rows}, {"more", more}, {"offset", page.offset}};
}

Json Dashboard::report(const std::string& id) const
{
    DatabasePage page;
    page.runId = id;
    page.limit = 65;
    const auto historyRows = store_.history(page);
    if (historyRows.empty()) {
        const auto remoteRows = remote_.report(id);
        if (remoteRows.empty()) {
            throw ApiError(404, "Saved verification run was not found");
        }
        auto rows = Json::array();
        for (const auto& item : remoteRows) {
            rows.push_back(remoteJson(item));
        }
        return scopedReport(id, remoteRows.front().referenceId, remoteRows.front().policy, std::move(rows), true);
    }
    if (historyRows.size() == 65) {
        throw ApiError(413, "Saved run exceeds the dashboard report limit");
    }
    auto rows = Json::array();
    for (const auto& item : historyRows) {
        rows.push_back(localJson(item));
    }
    return scopedReport(id, historyRows.front().observation.referenceId,
                        historyRows.front().observation.policy, std::move(rows), true);
}

Json Dashboard::summary() const
{
    DatabasePage page;
    page.limit = 12;
    page.newestFirst = true;
    const auto recent = store_.history(page);
    auto activity = Json::array();
    auto remoteActivity = Json::array();
    for (const auto& row : recent) {
        activity.push_back(localJson(row));
    }
    for (const auto& row : remote_.history(12)) {
        remoteActivity.push_back(remoteJson(row));
    }
    Json latest = nullptr;
    if (!recent.empty()) {
        try {
            latest = report(recent.front().runId);
        } catch (const ApiError& failure) {
            if (failure.status != 413) {
                throw;
            }
        }
    }
    return {{"reference_count", store_.referenceCount()},
            {"agent_count", config.coordinator ? config.coordinator->agents.size() : 0},
            {"scope_count", listedScopes().at("scopes").size()}, {"latest", latest},
            {"activity", activity}, {"remote_activity", remoteActivity}};
}

Json Dashboard::agents()
{
    auto rows = Json::array();
    if (!config.coordinator) {
        return rows;
    }
    const auto evidence = remote_.history(60);
    std::lock_guard<std::mutex> lock(mutex_);
    for (const auto& enrollment : config.coordinator->agents) {
        auto recent = Json::array();
        std::set<std::string> seen;
        for (const auto& row : evidence) {
            if (row.agentId == enrollment.id && row.peerPin == enrollment.pin && seen.insert(row.scope).second) {
                recent.push_back(remoteJson(row));
            }
        }
        auto status = health_.contains(enrollment.id) ? health_.at(enrollment.id) :
            Json{{"status", "UNCHECKED"}, {"checked_ms", nullptr}, {"success_ms", nullptr}};
        for (const auto& row : evidence) {
            if (row.agentId == enrollment.id && row.peerPin == enrollment.pin && row.observation &&
                (status.at("success_ms").is_null() || row.receivedMs > status.at("success_ms").get<std::int64_t>())) {
                status["success_ms"] = row.receivedMs;
            }
        }
        rows.push_back({{"id", enrollment.id}, {"scopes", enrollment.scopes},
                        {"health", status}, {"evidence", recent}});
    }
    return rows;
}

Json Dashboard::registerInput(const Json& input)
{
    net::fields(input, {"input", "name", "visual"});
    const auto id = net::identifier(input.at("input"));
    const auto name = net::stringField(input.at("name"), 256);
    const auto visual = net::flag(input.at("visual"));
    const auto it = std::find_if(config.inputs.begin(), config.inputs.end(), [&](const auto& item) {
        return item.id == id;
    });
    if (it == config.inputs.end()) {
        throw ApiError(403, "Reference input is not approved");
    }
    ReferenceRecord reference;
    if (it->record) {
        if (!name.empty() || visual) {
            throw ApiError(400, "Import preserves the approved record as saved");
        }
        reference = loadReferenceRecord(it->path);
        if (store_.reference(reference.id)) {
            throw ApiError(409, "Reference record is already registered");
        }
    } else {
        RegistrationOptions options;
        if (!name.empty()) {
            options.displayName = name;
        }
        options.visual = visual;
        const auto deadline = Clock::now() + std::chrono::seconds(15);
        auto captured = registerReference(it->path, options, [&] { return Clock::now() >= deadline; });
        if (!captured.record) {
            throw ApiError(422, "Approved file could not be captured completely");
        }
        reference = std::move(*captured.record);
    }
    store_.saveReference(reference);
    return referenceJson(reference);
}

std::string Dashboard::enqueue(const Json& input)
{
    net::fields(input, {"operation", "reference", "scopes", "policy", "threshold", "confirmed"});
    auto requested = std::make_shared<Job>();
    requested->id = newObservationId();
    requested->operation = net::identifier(input.at("operation"));
    const bool status = requested->operation == "status";
    const bool remote = requested->operation == "remote";
    if (!net::flag(input.at("confirmed"))) {
        throw ApiError(400, "Explicit confirmation is required");
    }
    if (requested->operation != "verify" && requested->operation != "ghost" && !status && !remote) {
        throw ApiError(400, "Unsupported verification operation");
    }
    if ((status || remote) && !config.coordinator) {
        throw ApiError(409, "No coordinator is enrolled");
    }
    if (remote && !net::reliableHttpDeadline()) {
        throw ApiError(409, "Remote verification requires a supported overall HTTPS deadline");
    }
    requested->policy = net::decodePolicy(input.at("policy"));
    requested->threshold = static_cast<unsigned>(net::number(input.at("threshold"), 0,
        requested->policy == VerificationPolicy::exactOnly ? 0 : 64));
    const auto& scopes = input.at("scopes");
    if (!scopes.is_array() || scopes.size() > 8 || (status ? !scopes.empty() : scopes.empty())) {
        throw ApiError(400, "Choose one to eight approved scopes");
    }
    if (!status) {
        requested->reference = idValue(input.at("reference"));
        if (!store_.reference(requested->reference)) {
            throw ApiError(404, "Saved reference was not found");
        }
    }
    const auto allowed = listedScopes();
    std::set<std::string> unique;
    for (const auto& value : scopes) {
        const auto id = net::stringField(value, 97);
        const auto& registered = allowed.at("scopes");
        const auto found = std::find_if(registered.begin(), registered.end(), [&](const auto& scope) {
            return scope.at("id") == id && scope.at("kind") == (remote ? "remote" : "local");
        });
        if (found == registered.end() || !unique.insert(id).second) {
            throw ApiError(403, "Unregistered or duplicate scope");
        }
        requested->scopes.push_back(id);
    }
    std::lock_guard<std::mutex> lock(mutex_);
    const auto active = std::count_if(jobs_.begin(), jobs_.end(), [](const auto& item) {
        return item.second->state == "queued" || item.second->state == "running";
    });
    if (active >= 4) {
        throw ApiError(429, "Verification queue is full");
    }
    if (jobOrder_.size() == 12) {
        jobs_.erase(jobOrder_.front());
        jobOrder_.pop_front();
    }
    const auto id = requested->id;
    jobs_.emplace(id, std::move(requested));
    jobOrder_.push_back(id);
    queue_.enqueue(id);
    condition_.notify_one();
    return id;
}

Json Dashboard::job(const std::string& id, bool cancel)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto found = jobs_.find(id);
    if (found == jobs_.end()) {
        throw ApiError(404, "Job was not found");
    }
    const auto& item = *found->second;
    if (cancel && (item.state == "running" || item.state == "queued")) {
        found->second->cancel.store(true, std::memory_order_relaxed);
    }
    return {{"id", id}, {"operation", item.operation}, {"status", item.state}, {"error", item.error},
            {"cancel_requested", item.cancel.load(std::memory_order_relaxed)}, {"result", item.result}};
}

Json Dashboard::observeLocal(const Job& item, const CancelCheck& cancel)
{
    const auto reference = store_.reference(item.reference);
    if (!reference) {
        throw std::runtime_error("Reference no longer exists");
    }
    std::vector<std::filesystem::path> roots;
    std::vector<std::filesystem::path> known;
    for (const auto& scope : config.scopes) {
        if (std::find(item.scopes.begin(), item.scopes.end(), scope.id) != item.scopes.end()) {
            roots.push_back(scope.directory);
            known.insert(known.end(), scope.known.begin(), scope.known.end());
        }
    }
    const auto checked = DeletionVerifier{}.verify({*reference, roots, known, item.policy, item.threshold}, cancel);
    auto observations = makeObservations(*reference, checked, item.threshold);
    for (auto& observation : observations) {
        net::boundEvidence(observation);
    }
    auto output = Json::array();
    const bool verification = item.operation == "verify";
    bool saved = false;
    std::vector<EventAssessment> assessments(observations.size());
    if (verification) {
        const auto ms = [](const auto time) {
            return std::chrono::duration_cast<std::chrono::milliseconds>(time.time_since_epoch()).count();
        };
        const bool exact = std::any_of(observations.begin(), observations.end(), [](const auto& row) {
            return row.state == VerificationState::remaining;
        });
        const bool complete = !observations.empty() && std::all_of(observations.begin(), observations.end(), [](const auto& row) {
            return row.state == VerificationState::verifiedAbsent;
        });
        const VerificationRun run{item.id, item.reference, ms(checked.startedAt), ms(checked.completedAt), item.policy,
            exact ? VerificationState::remaining : complete ? VerificationState::verifiedAbsent : VerificationState::unknown,
            checked.interrupted};
        try {
            assessments = store_.appendRun(run, observations);
            saved = true;
        } catch (const std::exception&) {
            // Preserve and label live evidence even if the evidence transaction failed.
        }
    }
    for (std::size_t i = 0; i < observations.size(); ++i) {
        output.push_back(localJson({std::move(observations[i]), assessments[i], item.id}));
    }
    auto report = scopedReport(item.id, item.reference, item.policy, std::move(output), saved);
    if (verification && !saved) {
        report["persistence_error"] = "The evidence transaction failed. These results are live only.";
    }
    if (!verification) {
        report["interrupted"] = checked.interrupted;
        report["coverage_complete"] = !checked.interrupted && checked.referenceIssues.empty() &&
            std::all_of(checked.scopes.begin(), checked.scopes.end(), [](const auto& scope) {
                return scope.evidence.complete();
            });
    }
    return report;
}

Json Dashboard::observeRemote(const Job& item, const CancelCheck& cancel) const
{
    auto coordinator = *config.coordinator;
    coordinator.referenceId = item.reference;
    coordinator.policy = item.policy;
    coordinator.threshold = item.threshold;
    for (auto& agent : coordinator.agents) {
        agent.scopes.erase(std::remove_if(agent.scopes.begin(), agent.scopes.end(), [&](const auto& scope) {
            return std::find(item.scopes.begin(), item.scopes.end(), agent.id + "/" + scope) == item.scopes.end();
        }), agent.scopes.end());
    }
    coordinator.agents.erase(std::remove_if(coordinator.agents.begin(), coordinator.agents.end(), [](const auto& agent) {
        return agent.scopes.empty();
    }), coordinator.agents.end());
    auto rows = Json::array();
    for (const auto& result : net::Coordinator(std::move(coordinator)).verify(cancel, item.id)) {
        rows.push_back(remoteJson(result));
    }
    return scopedReport(item.id, item.reference, item.policy, std::move(rows), true);
}

Json Dashboard::execute(const Job& item)
{
    const auto deadline = Clock::now() + std::chrono::seconds(45);
    const auto cancel = [&] { return item.cancel.load(std::memory_order_relaxed) || Clock::now() >= deadline; };
    if (item.operation == "status") {
        const auto checked = net::Coordinator(*config.coordinator).status(cancel);
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& agent : checked) {
            const auto time = net::nowMs();
            const auto& id = agent.first;
            const auto prior = health_.contains(id) ? health_.at(id).at("success_ms") : Json(nullptr);
            health_[id] = {{"status", agent.second}, {"checked_ms", time},
                           {"success_ms", agent.second.rfind("READY", 0) == 0 ? Json(time) : prior}};
        }
        return {{"checked", checked.size()}};
    }
    return item.operation == "remote" ? observeRemote(item, cancel) : observeLocal(item, cancel);
}

void Dashboard::work()
{
    for (;;) {
        std::unique_lock<std::mutex> lock(mutex_);
        condition_.wait(lock, [&] { return stopping_ || !queue_.isEmpty(); });
        if (stopping_) {
            return;
        }
        const auto id = queue_.dequeue();
        const auto item = jobs_.at(*id);
        if (item->cancel.load(std::memory_order_relaxed)) {
            item->state = "cancelled";
            continue;
        }
        item->state = "running";
        lock.unlock();
        Json result;
        try {
            result = execute(*item);
        } catch (const std::exception&) {
            lock.lock();
            item->state = "failed";
            item->error = "The requested operation could not complete. Check local configuration and database availability.";
            continue;
        }
        lock.lock();
        item->result = std::move(result);
        item->state = item->cancel.load(std::memory_order_relaxed) ? "cancelled" : "completed";
    }
}

void Dashboard::routes(httplib::Server& server)
{
    const auto host = std::string(loopback) + ':' + std::to_string(config.port);
    const auto origin = "http://" + host;
    server.set_default_headers({
        {"Cache-Control", "no-store"},
        {"X-Content-Type-Options", "nosniff"},
        {"X-Frame-Options", "DENY"},
        {"Referrer-Policy", "no-referrer"},
        {"Cross-Origin-Resource-Policy", "same-origin"},
        {"Content-Security-Policy", "default-src 'none'; script-src 'self'; style-src 'self'; img-src 'self'; connect-src 'self'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'"}});
    server.set_pre_routing_handler([host, origin](const auto& request, auto& response) {
        if (request.get_header_value_count("Host") != 1 || request.get_header_value("Host") != host ||
            request.get_header_value_count("Origin") > 1 ||
            (request.has_header("Origin") && request.get_header_value("Origin") != origin) ||
            (request.method == "POST" && request.get_header_value("Origin") != origin) ||
            request.get_header_value("Sec-Fetch-Site") == "cross-site") {
            fail(response, 403, "Unapproved local request origin or host");
            return httplib::Server::HandlerResponse::Handled;
        }
        if (request.has_header("Content-Encoding")) {
            fail(response, 415, "Compressed request bodies are unavailable");
            return httplib::Server::HandlerResponse::Handled;
        }
        return httplib::Server::HandlerResponse::Unhandled;
    });
    auto api = [&](const char* path, bool post, bool authenticate, auto action) {
        auto handler = [this, post, authenticate, action](const httplib::Request& request, httplib::Response& response) {
            try {
                if (authenticate) {
                    sessions.check(request, post);
                }
                action(request, response);
            } catch (const ApiError& error) {
                fail(response, error.status, error.what());
            } catch (const Json::exception&) {
                fail(response, 400, "Invalid JSON fields");
            } catch (const std::invalid_argument&) {
                fail(response, 400, "Invalid or unsupported input");
            } catch (const std::exception&) {
                fail(response, 503, "Local evidence service could not complete the request");
            }
        };
        if (post) {
            server.Post(path, handler);
        } else {
            server.Get(path, handler);
        }
    };
    server.set_error_handler([](const auto&, auto& response) {
        if (response.body.empty()) {
            fail(response, response.status, "Unsupported request");
        }
    });
    server.Get("/", [](const auto&, auto& response) { response.set_content(assets::index, "text/html; charset=utf-8"); });
    server.Get("/assets/dashboard.css", [](const auto&, auto& response) { response.set_content(assets::css, "text/css"); });
    server.Get("/assets/dashboard.js", [](const auto&, auto& response) { response.set_content(assets::js, "text/javascript"); });
    api("/api/v1/session", false, true, [this](const auto& request, auto& response) {
        jsonReply(response, {{"csrf", sessions.check(request, false)}});
    });
    api("/api/v1/session", true, false, [this](const auto& request, auto& response) {
        const auto input = body(request);
        net::fields(input, {"passcode"});
        const auto issued = sessions.login(net::stringField(input.at("passcode"), 64));
        response.set_header("Set-Cookie", "datarecall=" + issued.first + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=28800");
        jsonReply(response, {{"csrf", issued.second}});
    });
    api("/api/v1/logout", true, true, [this](const auto& request, auto& response) {
        sessions.logout(request);
        response.set_header("Set-Cookie", "datarecall=; Path=/; HttpOnly; SameSite=Strict; Max-Age=0");
        jsonReply(response, {{"signed_out", true}});
    });
    api("/api/v1/summary", false, true, [this](const auto&, auto& response) { jsonReply(response, summary()); });
    api("/api/v1/scopes", false, true, [this](const auto&, auto& response) { jsonReply(response, listedScopes()); });
    api("/api/v1/references", false, true, [this](const auto& request, auto& response) { jsonReply(response, listReferences(request)); });
    api("/api/v1/references", true, true, [this](const auto& request, auto& response) { jsonReply(response, registerInput(body(request)), 201); });
    api("/api/v1/history", false, true, [this](const auto& request, auto& response) { jsonReply(response, history(request, false)); });
    api("/api/v1/events", false, true, [this](const auto& request, auto& response) { jsonReply(response, history(request, true)); });
    api("/api/v1/agents", false, true, [this](const auto&, auto& response) { jsonReply(response, agents()); });
    api("/api/v1/lineage", false, true, [this](const auto& request, auto& response) {
        jsonReply(response, lineage(history(request, false).at("items")));
    });
    api("/api/v1/jobs", true, true, [this](const auto& request, auto& response) {
        jsonReply(response, {{"id", enqueue(body(request))}}, 202);
    });
    api("/api/v1/jobs", false, true, [this](const auto& request, auto& response) {
        jsonReply(response, job(idValue(queryValue(request, "id")), false));
    });
    api("/api/v1/cancel", true, true, [this](const auto& request, auto& response) {
        const auto input = body(request);
        net::fields(input, {"id"});
        jsonReply(response, job(idValue(input.at("id")), true));
    });
    api("/api/v1/reports", false, true, [this](const auto&, auto& response) {
        const auto latest = remote_.latestReportId();
        jsonReply(response, {{"latest_remote", latest ? Json(*latest) : Json(nullptr)}});
    });
    api("/api/v1/report", false, true, [this](const auto& request, auto& response) {
        const auto id = idValue(queryValue(request, "id"));
        auto result = report(id);
        if (queryValue(request, "format") == "json") {
            response.set_header("Content-Disposition", "attachment; filename=datarecall-" + id + ".json");
        }
        jsonReply(response, result);
    });
}

static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> stopping{false};
void requestStop(int)
{
    stopping.store(true, std::memory_order_relaxed);
}

template<class Pool>
Pool* webPool()
{
    if constexpr (std::is_constructible_v<Pool, std::size_t, std::size_t, std::size_t>) {
        return new Pool(4, 4, 16);
    } else {
        return new Pool(4, 16);
    }
}

}  // namespace

int runDashboard(const std::vector<std::filesystem::path>& args)
{
    if (!args.empty() && args[0] == "prepare-demo") {
        return prepareDemo(args);
    }
    if (args.size() != 3 || args[0] != "serve" || args[1] != "--config") {
        throw std::invalid_argument("Expected dashboard serve --config CONFIG");
    }
    Dashboard dashboard(loadConfig(args[2]));
    httplib::Server server;
    server.new_task_queue = [] { return webPool<httplib::ThreadPool>(); };
    server.set_keep_alive_max_count(1);
    server.set_read_timeout(3, 0);
    server.set_write_timeout(3, 0);
    server.set_payload_max_length(net::requestBytes);
    dashboard.routes(server);
    if (!server.bind_to_port(loopback, dashboard.config.port)) {
        throw std::runtime_error("Could not bind dashboard loopback port");
    }
    stopping.store(false, std::memory_order_relaxed);
    const auto previous = std::signal(SIGINT, requestStop);
#ifdef _WIN32
    const auto previousBreak = std::signal(SIGBREAK, requestStop);
#endif
    std::atomic<bool> exited{false};
    std::thread listener([&] {
        server.listen_after_bind();
        exited.store(true, std::memory_order_release);
    });
    std::cout << "Dashboard http://" << loopback << ':' << dashboard.config.port
              << "/\nDashboard passcode " << dashboard.sessions.passcode << '\n' << std::flush;
    while (!stopping.load(std::memory_order_relaxed) && !exited.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    server.stop();
    listener.join();
    std::signal(SIGINT, previous);
#ifdef _WIN32
    std::signal(SIGBREAK, previousBreak);
#endif
    return 0;
}

}  // namespace datarecall::dashboard
