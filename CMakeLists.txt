cmake_minimum_required(VERSION 3.20)
project(DataRecall VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(datarecall src/main.cpp)
target_compile_definitions(datarecall PRIVATE DATARECALL_VERSION="${PROJECT_VERSION}")

add_library(datarecall_dsa STATIC
    src/core_dsa/queue.cpp
    src/core_dsa/doubly_linked_list.cpp
    src/core_dsa/hash_table.cpp
    src/core_dsa/graph.cpp
    src/core_dsa/general_tree.cpp
    src/core_dsa/priority_queue.cpp
    src/core_dsa/bk_tree.cpp
)
target_include_directories(datarecall_dsa PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/src/core_dsa")
target_compile_features(datarecall_dsa PUBLIC cxx_std_17)

option(DATARECALL_ENABLE_SCANNER "Build the phase 3 scanner when supported" ON)
option(DATARECALL_REQUIRE_IMAGE_DECODERS "Fail configuration without PNG and JPEG decoding" OFF)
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

set(DATARECALL_IMAGE_DECODERS OFF)
if(TARGET datarecall_scanner)
    add_library(datarecall_ghost STATIC
        src/ghost_copy_detection/copy_search.cpp
        src/ghost_copy_detection/image_decode.cpp
        src/ghost_copy_detection/perceptual_hash.cpp
        src/ghost_copy_detection/reference_record.cpp
    )
    target_include_directories(datarecall_ghost PUBLIC src/ghost_copy_detection)
    target_link_libraries(datarecall_ghost PUBLIC datarecall_scanner PRIVATE OpenSSL::Crypto)
    if(WIN32 AND MSVC)
        set(DATARECALL_IMAGE_DECODERS ON)
        target_compile_definitions(datarecall_ghost PRIVATE DATARECALL_WIC)
        target_link_libraries(datarecall_ghost PRIVATE windowscodecs shlwapi ole32)
    else()
        find_package(PNG 1.6 QUIET)
        find_package(JPEG QUIET)
        if(PNG_FOUND AND JPEG_FOUND)
            set(DATARECALL_IMAGE_DECODERS ON)
            target_compile_definitions(datarecall_ghost PRIVATE DATARECALL_PNG_JPEG)
            target_link_libraries(datarecall_ghost PRIVATE PNG::PNG JPEG::JPEG)
        else()
            message(WARNING "PNG/JPEG perceptual matching disabled. Install development files for libpng and libjpeg-turbo to enable it.")
        endif()
    endif()
    target_sources(datarecall PRIVATE src/ghost_copy_detection/ghost_cli.cpp)
    target_link_libraries(datarecall PRIVATE datarecall_ghost)
    target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_GHOST_SEARCH)
    add_library(datarecall_verification STATIC src/deletion_verification/deletion_verifier.cpp)
    target_include_directories(datarecall_verification PUBLIC src/deletion_verification)
    target_link_libraries(datarecall_verification PUBLIC datarecall_ghost)
    target_sources(datarecall PRIVATE src/deletion_verification/verification_cli.cpp)
    target_link_libraries(datarecall PRIVATE datarecall_verification)
    target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_VERIFICATION)
    add_library(datarecall_history STATIC
        src/resurrection_detection/observation_history.cpp
        src/resurrection_detection/local_observation_store.cpp
    )
    target_include_directories(datarecall_history PUBLIC src/resurrection_detection)
    target_link_libraries(datarecall_history PUBLIC datarecall_verification PRIVATE OpenSSL::Crypto)
    target_sources(datarecall PRIVATE src/resurrection_detection/history_cli.cpp)
    target_link_libraries(datarecall PRIVATE datarecall_history)
    target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_HISTORY)
endif()

if(DATARECALL_REQUIRE_IMAGE_DECODERS AND NOT DATARECALL_IMAGE_DECODERS)
    message(FATAL_ERROR "PNG/JPEG decoding is required. Enable the scanner and provide WIC or the libpng and libjpeg-turbo development files.")
endif()

option(DATARECALL_REQUIRE_DATABASE "Require SQLite evidence storage" OFF)
if(TARGET datarecall_history)
    find_package(SQLite3 3.37 QUIET)
endif()
if(TARGET datarecall_history AND SQLite3_FOUND)
    add_library(datarecall_database STATIC src/database/sqlite_connection.cpp
        src/database/sqlite_observation_store.cpp)
    target_include_directories(datarecall_database PUBLIC src/database)
    target_link_libraries(datarecall_database PUBLIC datarecall_history SQLite::SQLite3)
    target_sources(datarecall PRIVATE src/database/database_cli.cpp)
    target_link_libraries(datarecall PRIVATE datarecall_database)
    target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_DATABASE)
elseif(DATARECALL_REQUIRE_DATABASE)
    message(FATAL_ERROR "DataRecall database support requires SQLite 3.37 or later and the scanner and history modules.")
endif()

option(DATARECALL_REQUIRE_NETWORKING "Require the mutually authenticated networking module" OFF)
if(TARGET datarecall_database)
    find_package(OpenSSL 3.0 QUIET COMPONENTS SSL Crypto)
    find_package(nlohmann_json 3.11 CONFIG QUIET)
    find_package(httplib 0.18 CONFIG QUIET)
    if(TARGET httplib::httplib)
        set(DATARECALL_HTTP_LIBRARY httplib::httplib)
    else()
        find_package(PkgConfig QUIET)
        if(PkgConfig_FOUND)
            pkg_check_modules(HTTP_LIB QUIET IMPORTED_TARGET "cpp-httplib>=0.18")
            if(TARGET PkgConfig::HTTP_LIB)
                set(DATARECALL_HTTP_LIBRARY PkgConfig::HTTP_LIB)
            endif()
        endif()
    endif()
endif()
if(TARGET datarecall_database AND TARGET OpenSSL::SSL AND TARGET nlohmann_json::nlohmann_json
        AND DATARECALL_HTTP_LIBRARY)
    add_library(datarecall_network STATIC src/networking/protocol.cpp src/networking/remote_store.cpp
        src/networking/network_config.cpp src/networking/network.cpp)
    target_include_directories(datarecall_network PUBLIC src/networking)
    target_link_libraries(datarecall_network PUBLIC datarecall_database nlohmann_json::nlohmann_json
        PRIVATE ${DATARECALL_HTTP_LIBRARY} OpenSSL::SSL OpenSSL::Crypto)
    target_compile_definitions(datarecall_network PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
    if(WIN32)
        target_compile_definitions(datarecall_network PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_link_libraries(datarecall_network PRIVATE ws2_32 crypt32)
    endif()
    target_sources(datarecall PRIVATE src/networking/network_cli.cpp)
    target_link_libraries(datarecall PRIVATE datarecall_network)
    target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_NETWORKING)
elseif(DATARECALL_REQUIRE_NETWORKING)
    message(FATAL_ERROR "Networking requires SQLite, OpenSSL 3 SSL, cpp-httplib 0.18+, and nlohmann-json 3.11+.")
endif()

option(DATARECALL_REQUIRE_DASHBOARD "Require the local DataRecall dashboard" OFF)
if(TARGET datarecall_network)
    find_package(Threads REQUIRED)
    foreach(asset IN ITEMS index.html dashboard.css dashboard.js)
        set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/frontend/assets/${asset}")
    endforeach()
    file(READ src/frontend/assets/index.html DASHBOARD_HTML)
    file(READ src/frontend/assets/dashboard.css DASHBOARD_CSS)
    file(READ src/frontend/assets/dashboard.js DASHBOARD_JS)
    foreach(asset IN ITEMS DASHBOARD_HTML DASHBOARD_CSS DASHBOARD_JS)
        string(REPLACE "\n" ")dr_assets\"\nR\"dr_assets(\n" ${asset} "${${asset}}")
    endforeach()
    configure_file(src/frontend/dashboard_assets.hpp.in generated/dashboard_assets.hpp @ONLY)
    add_library(datarecall_dashboard STATIC src/frontend/dashboard_config.cpp
        src/frontend/dashboard_evidence.cpp src/frontend/dashboard_server.cpp src/frontend/dashboard_demo.cpp)
    target_include_directories(datarecall_dashboard PUBLIC src/frontend PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/generated")
    target_link_libraries(datarecall_dashboard PUBLIC datarecall_network PRIVATE
        ${DATARECALL_HTTP_LIBRARY} OpenSSL::Crypto Threads::Threads)
    target_compile_definitions(datarecall_dashboard PRIVATE CPPHTTPLIB_OPENSSL_SUPPORT)
    if(WIN32)
        target_compile_definitions(datarecall_dashboard PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        if(MSVC)
            target_compile_options(datarecall_dashboard PRIVATE /utf-8)
        endif()
        target_link_libraries(datarecall_dashboard PRIVATE ws2_32 crypt32 OpenSSL::SSL)
    endif()
    target_link_libraries(datarecall PRIVATE datarecall_dashboard)
    target_compile_definitions(datarecall PRIVATE DATARECALL_HAS_DASHBOARD)
elseif(DATARECALL_REQUIRE_DASHBOARD)
    message(FATAL_ERROR "DataRecall dashboard requires the networking, database and scanner dependencies.")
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
    add_executable(test_bk_tree tests/ghost/test_bk_tree.cpp)
    target_include_directories(test_bk_tree PRIVATE tests/dsa)
    target_link_libraries(test_bk_tree PRIVATE datarecall_dsa)
    add_test(NAME datarecall.ghost.bk_tree COMMAND test_bk_tree)
    add_executable(benchmark_bk_tree tests/ghost/benchmark_bk_tree.cpp)
    target_link_libraries(benchmark_bk_tree PRIVATE datarecall_dsa)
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
    if(TARGET datarecall_ghost)
        foreach(suite IN ITEMS perceptual_hash copy_search)
            add_executable(test_${suite} tests/ghost/test_${suite}.cpp)
            target_include_directories(test_${suite} PRIVATE tests/dsa)
            target_link_libraries(test_${suite} PRIVATE datarecall_ghost)
            if(DATARECALL_REQUIRE_IMAGE_DECODERS)
                target_compile_definitions(test_${suite} PRIVATE DATARECALL_REQUIRE_IMAGE_DECODERS)
            endif()
            add_test(NAME datarecall.ghost.${suite}
                COMMAND test_${suite} "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/fixtures")
        endforeach()
        add_test(NAME datarecall.ghost.cli
            COMMAND "${CMAKE_COMMAND}"
                "-DDATARECALL_EXECUTABLE=$<TARGET_FILE:datarecall>"
                "-DFIXTURE_DIR=${CMAKE_CURRENT_BINARY_DIR}/ghost-cli-fixtures"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/cli_test.cmake"
        )
    endif()
    if(TARGET datarecall_verification)
        foreach(suite IN ITEMS reference_record deletion_verifier)
            add_executable(test_${suite} tests/verification/test_${suite}.cpp)
            target_include_directories(test_${suite} PRIVATE tests/dsa)
            target_link_libraries(test_${suite} PRIVATE datarecall_verification)
            if(DATARECALL_REQUIRE_IMAGE_DECODERS)
                target_compile_definitions(test_${suite} PRIVATE DATARECALL_REQUIRE_IMAGE_DECODERS)
            endif()
            add_test(NAME datarecall.verification.${suite}
                COMMAND test_${suite} "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/fixtures")
        endforeach()
        add_test(NAME datarecall.verification.cli
            COMMAND "${CMAKE_COMMAND}"
                "-DDATARECALL_EXECUTABLE=$<TARGET_FILE:datarecall>"
                "-DFIXTURE_BASE=${CMAKE_CURRENT_BINARY_DIR}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/verification/cli_test.cmake")
    endif()
    if(TARGET datarecall_history)
        foreach(suite IN ITEMS observation_history local_observation_store)
            add_executable(test_${suite} tests/history/test_${suite}.cpp)
            target_include_directories(test_${suite} PRIVATE tests/dsa tests/verification)
            target_link_libraries(test_${suite} PRIVATE datarecall_history)
            add_test(NAME datarecall.history.${suite} COMMAND test_${suite})
        endforeach()
        add_test(NAME datarecall.history.cli
            COMMAND "${CMAKE_COMMAND}"
                "-DDATARECALL_EXECUTABLE=$<TARGET_FILE:datarecall>"
                "-DFIXTURE_BASE=${CMAKE_CURRENT_BINARY_DIR}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/history/cli_test.cmake")
    endif()
    if(TARGET datarecall_database)
        add_executable(test_database tests/database/test_database.cpp)
        target_include_directories(test_database PRIVATE tests/dsa tests/verification tests/history)
        target_link_libraries(test_database PRIVATE datarecall_database)
        add_test(NAME datarecall.database.store COMMAND test_database)
        add_executable(benchmark_database tests/database/benchmark_database.cpp)
        target_include_directories(benchmark_database PRIVATE tests/verification tests/history)
        target_link_libraries(benchmark_database PRIVATE datarecall_database)
        add_test(NAME datarecall.database.cli
            COMMAND "${CMAKE_COMMAND}"
                "-DDATARECALL_EXECUTABLE=$<TARGET_FILE:datarecall>"
                "-DFIXTURE_BASE=${CMAKE_CURRENT_BINARY_DIR}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/database/cli_test.cmake")
    endif()
    if(TARGET datarecall_network)
        find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
        find_program(DATARECALL_OPENSSL_TOOL NAMES openssl REQUIRED)
        add_executable(test_remote_store tests/networking/test_remote_store.cpp)
        target_include_directories(test_remote_store PRIVATE tests/dsa)
        target_link_libraries(test_remote_store PRIVATE datarecall_network)
        add_test(NAME datarecall.network.store COMMAND test_remote_store "${CMAKE_CURRENT_BINARY_DIR}")
        add_test(NAME datarecall.network.loopback
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/networking/loopback_test.py"
                "$<TARGET_FILE:datarecall>" "${DATARECALL_OPENSSL_TOOL}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/fixtures" "${CMAKE_CURRENT_BINARY_DIR}"
                "$<BOOL:${DATARECALL_IMAGE_DECODERS}>")
        set_tests_properties(datarecall.network.loopback PROPERTIES TIMEOUT 180)
    endif()
    if(TARGET datarecall_dashboard)
        add_test(NAME datarecall.release.demo
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/release/demo_test.py"
                "$<TARGET_FILE:datarecall>" "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/fixtures"
                "${CMAKE_CURRENT_BINARY_DIR}")
        add_test(NAME datarecall.dashboard.api
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/dashboard/api_test.py"
                "$<TARGET_FILE:datarecall>" "${DATARECALL_OPENSSL_TOOL}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/fixtures" "${CMAKE_CURRENT_BINARY_DIR}")
        set_tests_properties(datarecall.dashboard.api PROPERTIES TIMEOUT 150)
        option(DATARECALL_REQUIRE_BROWSER_TESTS "Require Playwright browser integration tests" OFF)
        execute_process(COMMAND "${Python3_EXECUTABLE}" -c "import playwright"
            RESULT_VARIABLE DATARECALL_PLAYWRIGHT_STATUS OUTPUT_QUIET ERROR_QUIET)
        if(DATARECALL_PLAYWRIGHT_STATUS EQUAL 0)
            add_test(NAME datarecall.dashboard.browser
                COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/dashboard/browser_test.py"
                    "$<TARGET_FILE:datarecall>" "${DATARECALL_OPENSSL_TOOL}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/tests/ghost/fixtures" "${CMAKE_CURRENT_BINARY_DIR}")
            set_tests_properties(datarecall.dashboard.browser PROPERTIES TIMEOUT 150)
        elseif(DATARECALL_REQUIRE_BROWSER_TESTS)
            message(FATAL_ERROR "Playwright is required for dashboard browser integration tests.")
        endif()
    endif()
endif()
