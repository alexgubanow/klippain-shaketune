cmake_minimum_required(VERSION 3.25)
project(shaketune LANGUAGES CXX)

if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS 11)
  message(FATAL_ERROR "g++ 11 or later is needed (Debian 12 has 12); on older systems use the prebuilt binary")
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(SHAKETUNE_STATIC "Link everything statically, so that the binary runs on any distribution" OFF)

include(FetchContent)
FetchContent_Declare(fmt
  GIT_REPOSITORY https://github.com/fmtlib/fmt.git
  GIT_TAG 12.2.1
  SYSTEM)
FetchContent_Declare(json
  URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
  URL_HASH SHA256=42f6e95cad6ec532fd372391373363b62a14af6d771056dbfc86160e6dfff7aa
  SYSTEM)
FetchContent_Declare(cli11
  GIT_REPOSITORY https://github.com/CLIUtils/CLI11.git
  GIT_TAG v2.7.2
  SYSTEM)
FetchContent_Declare(pocketfft
  GIT_REPOSITORY https://github.com/mreineck/pocketfft.git
  GIT_TAG 2b80f5e8f323e5c5f5aa8f4f579265d9c364728d
  SYSTEM)
set(CPLOTPLOT_BUILD_TESTS OFF)
set(CPLOTPLOT_BUILD_EXAMPLES OFF)
FetchContent_Declare(cplotplot
  GIT_REPOSITORY https://github.com/alexgubanow/CPlotPlot.git
  GIT_TAG 465ffca928030c1b3fab5ab5d4dc13321a42ef71
  SYSTEM)
FetchContent_MakeAvailable(fmt json cli11 pocketfft cplotplot)
add_library(pocketfft_headers INTERFACE)
target_include_directories(pocketfft_headers SYSTEM INTERFACE ${pocketfft_SOURCE_DIR})
target_compile_definitions(pocketfft_headers INTERFACE POCKETFFT_NO_MULTITHREADING)

add_library(shaketune_core STATIC
  src/accelerometer.cpp
  src/file_descriptor.cpp
  src/gcode_motion.cpp
  src/input_shaping.cpp
  src/klipper_client.cpp
  src/macro_service.cpp
  src/measurement_quality.cpp
  src/peaks.cpp
  src/recording.cpp
  src/resonance_test.cpp
  src/shaper.cpp
  src/shaper_calibration.cpp
  src/shaper_graph.cpp
  src/shaper_report.cpp
  src/spectrum.cpp
  src/vibration_sweep.cpp)
target_include_directories(shaketune_core PUBLIC src)
target_link_libraries(shaketune_core
  PUBLIC nlohmann_json::nlohmann_json
  PRIVATE fmt::fmt-header-only pocketfft_headers CPlotPlot::cplotplot)
target_compile_options(shaketune_core PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow
  -ffp-contract=off)

add_executable(shaketune src/main.cpp)
target_link_libraries(shaketune PRIVATE shaketune_core fmt::fmt-header-only CLI11::CLI11)
target_compile_options(shaketune PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wshadow)
if(SHAKETUNE_STATIC)
  target_link_options(shaketune PRIVATE -static)
endif()

include(CTest)
if(BUILD_TESTING)
  FetchContent_Declare(doctest
    GIT_REPOSITORY https://github.com/doctest/doctest.git
    GIT_TAG v2.5.3
    SYSTEM)
  FetchContent_MakeAvailable(doctest)
  add_executable(core_test tests/shaper_test.cpp tests/klipper_test.cpp tests/motion_test.cpp)
  target_link_libraries(core_test PRIVATE shaketune_core doctest::doctest)
  if(SHAKETUNE_STATIC)
    target_link_options(core_test PRIVATE -static)
  endif()
  add_test(NAME core COMMAND core_test)
  find_program(CLANG_FORMAT clang-format)
  add_test(NAME coding_rules COMMAND ${CMAKE_COMMAND} -DROOT=${PROJECT_SOURCE_DIR}
    -DCLANG_FORMAT=$<$<BOOL:${CLANG_FORMAT}>:${CLANG_FORMAT}> -P ${PROJECT_SOURCE_DIR}/cmake/CodingRules.cmake)
endif()
