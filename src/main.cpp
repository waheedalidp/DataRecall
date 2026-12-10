#include <cstdlib>
#include <iostream>
#include <string_view>

#ifndef DATARECALL_VERSION
#define DATARECALL_VERSION "1.0.0"
#endif

#ifdef DATARECALL_HAS_SCANNER
#include "scan_cli.hpp"
#include <exception>
#endif
#ifdef DATARECALL_HAS_GHOST_SEARCH
#include "ghost_cli.hpp"
#endif
#ifdef DATARECALL_HAS_VERIFICATION
#include "verification_cli.hpp"
#endif
#ifdef DATARECALL_HAS_HISTORY
#include "history_cli.hpp"
#endif
#ifdef DATARECALL_HAS_DATABASE
#include "database_cli.hpp"
#endif
#ifdef DATARECALL_HAS_NETWORKING
#include "network.hpp"
#endif
#ifdef DATARECALL_HAS_DASHBOARD
#include "dashboard.hpp"
#endif

namespace {

int welcome()
{
    std::cout << "DataRecall\n"
                 "Deleted Doesn't Always Mean Gone.\n"
                 "\n"
                 "Welcome to DataRecall.\n"
              << std::flush;

    if (!std::cout) {
        std::cerr << "DataRecall could not write the welcome screen.\n";
        return EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}

}  // namespace

#if defined(DATARECALL_HAS_SCANNER) && defined(_WIN32)
int wmain(int argc, wchar_t* argv[])
#else
int main(int argc, char* argv[])
#endif
{
    if (argc == 1) {
        return welcome();
    }
#if defined(DATARECALL_HAS_SCANNER) && defined(_WIN32)
    const bool version = std::wstring_view(argv[1]) == L"--version";
#else
    const bool version = std::string_view(argv[1]) == "--version";
#endif
    if (argc == 2 && version) {
        std::cout << "DataRecall " DATARECALL_VERSION "\n";
        return std::cout ? EXIT_SUCCESS : EXIT_FAILURE;
    }
#ifdef DATARECALL_HAS_SCANNER
#ifdef _WIN32
    const std::wstring_view command(argv[1]);
    const bool scanCommand = command == L"scan";
#ifdef DATARECALL_HAS_GHOST_SEARCH
    const bool findCommand = command == L"find-copies";
#endif
#ifdef DATARECALL_HAS_VERIFICATION
    const bool registerCommand = command == L"register";
    const bool verifyCommand = command == L"verify";
#endif
#ifdef DATARECALL_HAS_HISTORY
    const bool observeCommand = command == L"observe";
    const bool historyCommand = command == L"history";
    const bool eventsCommand = command == L"events";
#endif
#ifdef DATARECALL_HAS_DATABASE
    const bool databaseCommand = command == L"db";
#endif
#ifdef DATARECALL_HAS_NETWORKING
    const bool agentCommand = command == L"agent";
    const bool coordinatorCommand = command == L"coordinator";
#endif
#ifdef DATARECALL_HAS_DASHBOARD
    const bool dashboardCommand = command == L"dashboard";
#endif
#else
    const std::string_view command(argv[1]);
    const bool scanCommand = command == "scan";
#ifdef DATARECALL_HAS_GHOST_SEARCH
    const bool findCommand = command == "find-copies";
#endif
#ifdef DATARECALL_HAS_VERIFICATION
    const bool registerCommand = command == "register";
    const bool verifyCommand = command == "verify";
#endif
#ifdef DATARECALL_HAS_HISTORY
    const bool observeCommand = command == "observe";
    const bool historyCommand = command == "history";
    const bool eventsCommand = command == "events";
#endif
#ifdef DATARECALL_HAS_DATABASE
    const bool databaseCommand = command == "db";
#endif
#ifdef DATARECALL_HAS_NETWORKING
    const bool agentCommand = command == "agent";
    const bool coordinatorCommand = command == "coordinator";
#endif
#ifdef DATARECALL_HAS_DASHBOARD
    const bool dashboardCommand = command == "dashboard";
#endif
#endif
    try {
        if (argc == 3 && scanCommand) {
            return datarecall::runScan(std::filesystem::path(argv[2]));
        }
#ifdef DATARECALL_HAS_GHOST_SEARCH
        if (findCommand) {
            return datarecall::runFindCopies({argv + 2, argv + argc});
        }
#endif
#ifdef DATARECALL_HAS_VERIFICATION
        if (registerCommand) {
            return datarecall::runRegister({argv + 2, argv + argc});
        }
        if (verifyCommand) {
            return datarecall::runVerify({argv + 2, argv + argc});
        }
#endif
#ifdef DATARECALL_HAS_HISTORY
        if (observeCommand || historyCommand || eventsCommand) {
            return datarecall::runHistoryCommand(observeCommand ? "observe" : historyCommand ? "history" : "events",
                                                {argv + 2, argv + argc});
        }
#endif
#ifdef DATARECALL_HAS_DATABASE
        if (databaseCommand) {
            return datarecall::runDatabase({argv + 2, argv + argc});
        }
#endif
#ifdef DATARECALL_HAS_NETWORKING
        if (agentCommand || coordinatorCommand) {
            return datarecall::net::runNetwork(agentCommand, {argv + 2, argv + argc});
        }
#endif
#ifdef DATARECALL_HAS_DASHBOARD
        if (dashboardCommand) {
            return datarecall::dashboard::runDashboard({argv + 2, argv + argc});
        }
#endif
    } catch (const std::exception& error) {
        std::cerr << "DataRecall: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cerr << "Usage: datarecall scan PATH\n";
#ifdef DATARECALL_HAS_GHOST_SEARCH
    std::cerr << "       datarecall find-copies REFERENCE_FILE AUTHORIZED_DIRECTORY [DIRECTORY ...]\n";
#endif
#ifdef DATARECALL_HAS_VERIFICATION
    std::cerr << "       datarecall register FILE --out RECORD.drr\n"
              << "       datarecall verify RECORD.drr DIRECTORY [DIRECTORY ...]\n";
#endif
#ifdef DATARECALL_HAS_HISTORY
    std::cerr << "       datarecall observe RECORD.drr DIRECTORY [DIRECTORY ...] --history HISTORY.drh\n"
              << "       datarecall history|events HISTORY.drh\n";
#endif
#ifdef DATARECALL_HAS_DATABASE
    std::cerr << "       datarecall db COMMAND DATABASE.sqlite3 [ARGUMENTS]\n";
#endif
#ifdef DATARECALL_HAS_NETWORKING
    std::cerr << "       datarecall agent serve --config CONFIG\n"
              << "       datarecall coordinator verify|status --config CONFIG\n"
              << "       datarecall coordinator history DATABASE.sqlite3\n";
#endif
#ifdef DATARECALL_HAS_DASHBOARD
    std::cerr << "       datarecall dashboard serve --config CONFIG\n";
#endif
#else
    static_cast<void>(argv);
    std::cerr << "Scanning is unavailable in this build. See the README for dependencies.\n";
#endif
    return EXIT_FAILURE;
}
