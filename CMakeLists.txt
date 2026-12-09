cmake_minimum_required(VERSION 3.20)
project(DataRecall VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(datarecall src/main.cpp)

add_library(datarecall_dsa STATIC
    src/core_dsa/queue.cpp
    src/core_dsa/doubly_linked_list.cpp
    src/core_dsa/hash_table.cpp
    src/core_dsa/graph.cpp
    src/core_dsa/general_tree.cpp
    src/core_dsa/priority_queue.cpp
)
target_include_directories(datarecall_dsa PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/core_dsa")
target_compile_features(datarecall_dsa PUBLIC cxx_std_17)

option(DATARECALL_ENABLE_SCANNER "Build the phase 3 scanner when supported" ON)
if(DATARECALL_ENABLE_SCANNER)
    find_package(OpenSSL 3.0 QUIET COMPONENTS Crypto)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        include(CheckIncludeFileCXX)
        check_include_file_cxx("linux/openat2.h" DATARECALL_HAVE_OPENAT2_HEADER)
        set(DATARECALL_SCANNER_PLATFORM ${DATARECALL_HAVE_OPENAT2_HEADER})
    else()
        set(DATARECALL_SCANNER_PLATFORM ${WIN32})
    endif()
    if(OpenSSL_FOUND AND DATARECALL_SCANNER_PLATFORM)
        add_library(datarecall_scanner STATIC
            src/cryptography/sha256.cpp
            src/file_scanning/local_entry.cpp
            src/file_scanning/file_scanner.cpp
        )
        target_include_directories(datarecall_scanner PUBLIC src/file_scanning src/cryptography)
        target_link_libraries(datarecall_scanner PUBLIC datarecall_dsa PRIVATE OpenSSL::Crypto)
        target_sources(datarecall PRIVATE src/file_scanning/scan_cli.cpp)
        target_link_libraries(datarecall PRIVATE datarecall_scanner)
        target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_SCANNER)
        if(MINGW)
            target_link_options(datarecall PRIVATE -municode)
        endif()
    else()
        message(WARNING "Scanner disabled. Phase 3 requires Linux openat2 headers or Windows, plus OpenSSL 3 Crypto development files.")
    endif()
endif()

include(CTest)
if(BUILD_TESTING)
    add_test(
        NAME datarecall.smoke
        COMMAND "${CMAKE_COMMAND}"
            "-DDATARECALL_EXECUTABLE=$<TARGET_FILE:datarecall>"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/smoke_test.cmake"
    )
    foreach(structure IN ITEMS queue doubly_linked_list hash_table graph general_tree priority_queue)
        add_executable(test_${structure} tests/dsa/test_${structure}.cpp)
        target_link_libraries(test_${structure} PRIVATE datarecall_dsa)
        add_test(NAME datarecall.dsa.${structure} COMMAND test_${structure})
    endforeach()
    if(TARGET datarecall_scanner)
        foreach(suite IN ITEMS sha256 file_scanner)
            add_executable(test_${suite} tests/scanner/test_${suite}.cpp)
            target_include_directories(test_${suite} PRIVATE tests/dsa)
            target_link_libraries(test_${suite} PRIVATE datarecall_scanner)
            add_test(NAME datarecall.scanner.${suite} COMMAND test_${suite})
        endforeach()
        add_test(NAME datarecall.scanner.cli
            COMMAND "${CMAKE_COMMAND}"
                "-DDATARECALL_EXECUTABLE=$<TARGET_FILE:datarecall>"
                "-DFIXTURE_DIR=${CMAKE_CURRENT_BINARY_DIR}/scanner-cli-fixtures"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/scanner/cli_test.cmake"
        )
    endif()
endif()
