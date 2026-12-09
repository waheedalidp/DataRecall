#pragma once

#include <cstdlib>
#include <iostream>

#define CHECK(...)                                                            \
    do {                                                                      \
        if (!(__VA_ARGS__)) {                                                 \
            std::cerr << __FILE__ << ':' << __LINE__                           \
                      << ": check failed: " << #__VA_ARGS__ << '\n';           \
            return EXIT_FAILURE;                                              \
        }                                                                     \
    } while (false)
