cmake_minimum_required(VERSION 3.16)
# micro-ecc is written in C, everything else in C++.
project(pi_agent LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

option(CUSTODY_WITH_KEYPAD "Build keypad support (needs libgpiod)" ON)
option(CUSTODY_WITH_ATECC  "Build ATECC608A support (needs cryptoauthlib)" ON)

find_package(Threads REQUIRED)

add_library(micro_ecc STATIC third_party/micro-ecc/uECC.c)
target_include_directories(micro_ecc PUBLIC third_party/micro-ecc)

add_executable(pi_agent
  src/main.cpp
  src/software_signer.cpp
  src/atecc_signer.cpp
  src/pin_guard.cpp
  src/agent_config.cpp
  src/terminal_io.cpp
  src/keypad.cpp
  src/keypad_pin_input.cpp
  src/ssd1306_display.cpp
)
target_compile_options(pi_agent PRIVATE -Wall -Wextra)
target_include_directories(pi_agent PRIVATE include ${CMAKE_SOURCE_DIR}/../shared)
target_link_libraries(pi_agent PRIVATE micro_ecc Threads::Threads)

# ---- optional hardware libraries: the agent builds and runs without them ----
find_package(PkgConfig QUIET)
if(CUSTODY_WITH_KEYPAD AND PkgConfig_FOUND)
  pkg_check_modules(GPIOD QUIET libgpiod)
endif()
if(GPIOD_FOUND)
  target_compile_definitions(pi_agent PRIVATE HAVE_GPIOD)
  if(GPIOD_VERSION VERSION_GREATER_EQUAL 2.0)
    target_compile_definitions(pi_agent PRIVATE CUSTODY_GPIOD_V2)
  endif()
  target_include_directories(pi_agent PRIVATE ${GPIOD_INCLUDE_DIRS})
  target_link_libraries(pi_agent PRIVATE ${GPIOD_LIBRARIES})
  message(STATUS "Keypad support: ON (libgpiod ${GPIOD_VERSION})")
else()
  message(STATUS "Keypad support: OFF (install libgpiod-dev to enable)")
endif()

if(CUSTODY_WITH_ATECC)
  find_path(CAL_INCLUDE cryptoauthlib.h PATH_SUFFIXES cryptoauthlib)
  find_library(CAL_LIBRARY cryptoauth)
endif()
if(CAL_INCLUDE AND CAL_LIBRARY)
  target_compile_definitions(pi_agent PRIVATE HAVE_CRYPTOAUTHLIB)
  target_include_directories(pi_agent PRIVATE ${CAL_INCLUDE})
  target_link_libraries(pi_agent PRIVATE ${CAL_LIBRARY})
  message(STATUS "ATECC608A support: ON (${CAL_LIBRARY})")
else()
  message(STATUS "ATECC608A support: OFF (build cryptoauthlib to enable; see docs/CHIP_SETUP.md)")
endif()
