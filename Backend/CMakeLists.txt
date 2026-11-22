cmake_minimum_required(VERSION 3.16)
# micro-ecc is written in C, everything else in C++.
project(custody_backend LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# cpp-httplib runs its server on background threads.
find_package(Threads REQUIRED)

add_library(micro_ecc STATIC third_party/micro-ecc/uECC.c)
target_include_directories(micro_ecc PUBLIC third_party/micro-ecc)

# Core logic, shared by the server, the tests and the keytool.
add_library(custody_core STATIC
  src/ledger.cpp
  src/matching_engine.cpp
  src/coupon_calculator.cpp
  src/signature.cpp
  src/audit_log.cpp
  src/receipts.cpp
)
target_compile_options(custody_core PRIVATE -Wall -Wextra)
target_include_directories(custody_core PUBLIC
  ${CMAKE_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/../shared
)
target_link_libraries(custody_core PUBLIC micro_ecc Threads::Threads)

# HTTPS for the hosted receipt LLM. Without OpenSSL the server still builds,
# and receipts fall back to the template.
find_package(OpenSSL)
if(OPENSSL_FOUND)
  target_compile_definitions(custody_core PUBLIC CPPHTTPLIB_OPENSSL_SUPPORT)
  target_link_libraries(custody_core PUBLIC OpenSSL::SSL OpenSSL::Crypto)
else()
  message(WARNING "OpenSSL not found: install libssl-dev for LLM receipts over HTTPS")
endif()

add_executable(custody_server src/main.cpp)
target_compile_options(custody_server PRIVATE -Wall -Wextra)
target_link_libraries(custody_server PRIVATE custody_core)

add_executable(custody_tests src/tests.cpp)
target_compile_options(custody_tests PRIVATE -Wall -Wextra)
target_link_libraries(custody_tests PRIVATE custody_core)

add_executable(custody_keytool tools/keytool.cpp)
target_compile_options(custody_keytool PRIVATE -Wall -Wextra)
target_link_libraries(custody_keytool PRIVATE custody_core)
