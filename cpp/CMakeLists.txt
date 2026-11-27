cmake_minimum_required(VERSION 3.20)
project(ProcessWeaver VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PW_BUILD_TESTS "Build unit and integration tests" ON)
option(PW_USE_SYSTEM_SQLITE "Link system SQLite3 via find_package instead of runtime dlopen" OFF)

add_library(processweaver_core INTERFACE)
target_include_directories(processweaver_core INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/include)
target_compile_features(processweaver_core INTERFACE cxx_std_20)

if(MSVC)
  target_compile_options(processweaver_core INTERFACE /W4 /permissive- /utf-8)
else()
  target_compile_options(processweaver_core INTERFACE -Wall -Wextra -Wpedantic)
endif()

if(PW_USE_SYSTEM_SQLITE)
  find_package(SQLite3 REQUIRED)
  target_link_libraries(processweaver_core INTERFACE SQLite::SQLite3)
  target_compile_definitions(processweaver_core INTERFACE PW_USE_SYSTEM_SQLITE=1)
elseif(UNIX AND NOT APPLE)
  target_link_libraries(processweaver_core INTERFACE dl pthread)
endif()

add_executable(processweaver_cli src/main.cpp)
target_link_libraries(processweaver_cli PRIVATE processweaver_core)

if(PW_BUILD_TESTS)
  enable_testing()
  add_executable(processweaver_tests tests/test_main.cpp)
  target_link_libraries(processweaver_tests PRIVATE processweaver_core)
  target_compile_definitions(processweaver_tests PRIVATE PW_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  add_test(NAME ProcessWeaverUnitAndIntegrationTests COMMAND processweaver_tests)
endif()
