#include "network.hpp"

#include <atomic>
#include <csignal>
#include <iostream>
#include <stdexcept>

namespace datarecall::net {
namespace {

static_assert(std::atomic<bool>::is_always_lock_free);
std::atomic<bool> interrupted{false};

void interrupt(int)
{
    interrupted.store(true, std::memory_order_relaxed);
}

void show(const RemoteCheck& result)
{
    std::cout << result.agentId << '/' << result.scope << ' ' << stateName(result.state())
              << " scope-id=" << result.stableScopeId()
              << " policy=" << (result.policy == VerificationPolicy::exactOnly ? "exact" : "visual")
              << " request=" << result.requestId
              << " coordinator-ms=" << result.sentMs << '-' << result.receivedMs << '\n';
    if (!result.observation) {
        std::cout << "  Coverage gap " << Json(result.failure).dump(-1, ' ', true) << '\n';
        return;
    }
    const auto& observation = *result.observation;
    std::cout << "  Agent observation-ms " << observation.startedMs << '-' << observation.completedMs
              << (observation.interrupted ? " (interrupted)" : "") << '\n';
    for (const auto& match : observation.exact) {
        std::cout << (match.known ? "  Known exact " : "  Newly discovered exact ")
                  << Json(match.path).dump(-1, ' ', true) << '\n';
    }
    for (const auto& match : observation.visual) {
        std::cout << "  Possible visual (Hamming " << *match.distance << ") "
                  << Json(match.path).dump(-1, ' ', true) << '\n';
    }
    if (observation.state == VerificationState::verifiedAbsent && result.state() == VerificationState::unknown) {
        std::cout << "  Coverage gap Agent clock or evidence timing falls outside the request window\n";
    }
    for (const auto& gap : observation.gaps) {
        std::cout << "  Coverage gap " << Json(gap.path).dump(-1, ' ', true) << ' '
                  << Json(gap.reason).dump(-1, ' ', true) << '\n';
    }
    std::cout << "  Event " << historyEventName(result.assessment.type) << ' '
              << result.assessment.explanation << '\n';
}

}  // namespace

int runNetwork(bool agent, const std::vector<std::filesystem::path>& args)
{
    if (!agent && args.size() == 2 && args[0] == "history") {
        for (const auto& result : RemoteStore(args[1]).history()) {
            show(result);
        }
        return 0;
    }
    if (args.size() != 3 || args[1] != "--config") {
        throw std::invalid_argument("Expected agent serve or coordinator verify|status followed by --config CONFIG");
    }
    interrupted.store(false, std::memory_order_relaxed);
    const auto cancelled = [] { return interrupted.load(std::memory_order_relaxed); };
    if (agent && args[0] == "serve") {
        serve(loadAgentConfig(args[2]));
        return 0;
    }
    if (!agent && args[0] == "verify") {
        std::signal(SIGINT, interrupt);
        auto overall = VerificationState::verifiedAbsent;
        for (const auto& result : Coordinator(loadCoordinatorConfig(args[2])).verify(cancelled)) {
            show(result);
            if (result.state() == VerificationState::remaining ||
                (overall == VerificationState::verifiedAbsent && result.state() == VerificationState::unknown)) {
                overall = result.state();
            }
        }
        std::cout << "Distributed verification " << stateName(overall) << '\n';
        return overall == VerificationState::remaining ? 2 : overall == VerificationState::unknown ? 3 : 0;
    }
    if (!agent && args[0] == "status") {
        bool ready = true;
        for (const auto& result : Coordinator(loadCoordinatorConfig(args[2])).status()) {
            std::cout << result.first << ' ' << result.second << '\n';
            ready = ready && result.second.rfind("READY", 0) == 0;
        }
        return ready ? 0 : 3;
    }
    throw std::invalid_argument("Unknown networking command");
}

}  // namespace datarecall::net
