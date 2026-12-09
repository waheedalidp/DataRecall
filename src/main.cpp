#include <cstdlib>
#include <iostream>

int main()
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
