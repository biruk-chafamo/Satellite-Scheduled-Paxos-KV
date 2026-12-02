cmake_minimum_required(VERSION 3.20)
project(orbitkv LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

option(ORBITKV_SANITIZE "Build with AddressSanitizer and UndefinedBehaviorSanitizer" OFF)
if(ORBITKV_SANITIZE)
  # Applied globally so GoogleTest is instrumented too; mixing instrumented and plain
  # code produces false container-overflow reports.
  add_compile_options(-fsanitize=address,undefined -fno-sanitize-recover=all
                      -fno-omit-frame-pointer)
  add_link_options(-fsanitize=address,undefined)
endif()

# Warnings apply only to our own targets, not to fetched dependencies.
add_library(orbitkv_warnings INTERFACE)
target_compile_options(orbitkv_warnings INTERFACE -Wall -Wextra -Werror)

add_library(orbitkv STATIC
  src/check/history.cpp
  src/check/linearizability.cpp
  src/check/overlap.cpp
  src/kv/client.cpp
  src/kv/cluster.cpp
  src/kv/replica.cpp
  src/kv/state_machine.cpp
  src/kv/workload.cpp
  src/paxos/acceptor.cpp
  src/paxos/learner.cpp
  src/paxos/proposer.cpp
  src/paxos/quorum.cpp
  src/schedule/parser.cpp
  src/schedule/schedule.cpp
  src/sim/event_loop.cpp
  src/sim/faults.cpp
  src/sim/network.cpp)
target_include_directories(orbitkv PUBLIC src)
target_link_libraries(orbitkv PRIVATE orbitkv_warnings)

include(FetchContent)
set(INSTALL_GTEST OFF CACHE BOOL "" FORCE)
FetchContent_Declare(
  googletest
  GIT_REPOSITORY https://github.com/google/googletest.git
  GIT_TAG v1.17.0
  GIT_SHALLOW TRUE)
FetchContent_MakeAvailable(googletest)

enable_testing()
include(GoogleTest)

# orbitkv_test(name source...) builds one GoogleTest binary and registers its cases.
function(orbitkv_test name)
  add_executable(${name} ${ARGN})
  target_include_directories(${name} PRIVATE tests)
  target_link_libraries(${name} PRIVATE orbitkv orbitkv_warnings GTest::gtest_main)
  target_compile_definitions(${name} PRIVATE ORBITKV_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  # GCC 13 on Linux enables this ASan check by default, and it makes the simulator about 100
  # times slower. All other ASan checks stay on.
  gtest_discover_tests(${name} DISCOVERY_TIMEOUT 60
    PROPERTIES ENVIRONMENT "ASAN_OPTIONS=detect_stack_use_after_return=0")
endfunction()

orbitkv_test(smoke_test tests/smoke_test.cpp)
orbitkv_test(core_test tests/core_test.cpp)
orbitkv_test(event_loop_test tests/event_loop_test.cpp)
orbitkv_test(network_test tests/network_test.cpp)
orbitkv_test(schedule_test tests/schedule_test.cpp)
orbitkv_test(faults_test tests/faults_test.cpp)
orbitkv_test(quorum_test tests/quorum_test.cpp)
orbitkv_test(acceptor_test tests/acceptor_test.cpp)
orbitkv_test(proposer_test tests/proposer_test.cpp)
orbitkv_test(learner_test tests/learner_test.cpp)
orbitkv_test(paxos_agreement_test tests/randomized/paxos_agreement_test.cpp)
orbitkv_test(state_machine_test tests/state_machine_test.cpp)
orbitkv_test(replica_test tests/replica_test.cpp)
orbitkv_test(client_test tests/client_test.cpp)
orbitkv_test(linearizability_test tests/linearizability_test.cpp)
orbitkv_test(kv_linearizability_test tests/randomized/kv_linearizability_test.cpp)
orbitkv_test(scheduled_quorum_test tests/scheduled_quorum_test.cpp)
orbitkv_test(overlap_test tests/overlap_test.cpp)
orbitkv_test(fallback_test tests/scenarios/fallback_test.cpp)
orbitkv_test(schedule_error_test tests/scenarios/schedule_error_test.cpp)

add_executable(orbitkv_bench bench/runner.cpp)
target_link_libraries(orbitkv_bench PRIVATE orbitkv orbitkv_warnings)
add_test(NAME bench_smoke
         COMMAND orbitkv_bench ${CMAKE_CURRENT_SOURCE_DIR}/bench/configs/smoke.yaml smoke.csv)
foreach(config latency messages divergence waiting)
  add_test(NAME bench_config_${config}
           COMMAND orbitkv_bench --check ${CMAKE_CURRENT_SOURCE_DIR}/bench/configs/${config}.yaml)
endforeach()
