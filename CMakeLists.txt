cmake_minimum_required(VERSION 3.15)
project(s3stor_cpp VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Find packages
find_package(AWSSDK REQUIRED COMPONENTS s3 transfer)
find_package(nlohmann_json REQUIRED)
find_package(OpenSSL REQUIRED)

# S3Stor Library
add_library(s3stor_lib STATIC
    s3stor_lib.cpp
    s3stor_lib.h
)

target_include_directories(s3stor_lib PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})

target_link_libraries(s3stor_lib PUBLIC
    ${AWSSDK_LINK_LIBRARIES}
    nlohmann_json::nlohmann_json
    OpenSSL::SSL
    OpenSSL::Crypto
)

# Tester executable
add_executable(s3stor_test
    s3stor_test.cpp
)

target_link_libraries(s3stor_test PRIVATE
    s3stor_lib
)

# Installation
install(TARGETS s3stor_lib s3stor_test
    LIBRARY DESTINATION lib
    ARCHIVE DESTINATION lib
    RUNTIME DESTINATION bin
)

install(FILES s3stor_lib.h DESTINATION include)
