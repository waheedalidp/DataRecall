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
endif()
