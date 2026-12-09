#include <cstdlib>
#include <iostream>

#ifdef DATARECALL_HAS_SCANNER
#include "scan_cli.hpp"
#include <exception>
#include <string_view>
#endif
#ifdef DATARECALL_HAS_GHOST_SEARCH
#include "ghost_cli.hpp"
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
#ifdef DATARECALL_HAS_SCANNER
#ifdef _WIN32
    const bool scanCommand = std::wstring_view(argv[1]) == L"scan";
#ifdef DATARECALL_HAS_GHOST_SEARCH
    const bool findCommand = std::wstring_view(argv[1]) == L"find-copies";
#endif
#else
    const bool scanCommand = std::string_view(argv[1]) == "scan";
#ifdef DATARECALL_HAS_GHOST_SEARCH
    const bool findCommand = std::string_view(argv[1]) == "find-copies";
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
    } catch (const std::exception& error) {
        std::cerr << "Scan failed: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
    std::cerr << "Usage: datarecall scan PATH\n";
#ifdef DATARECALL_HAS_GHOST_SEARCH
    std::cerr << "       datarecall find-copies REFERENCE_FILE AUTHORIZED_DIRECTORY [DIRECTORY ...]\n";
#endif
#else
    static_cast<void>(argv);
    std::cerr << "Scanning is unavailable in this build. See the README for dependencies.\n";
#endif
    return EXIT_FAILURE;
}
