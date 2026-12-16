cmake_minimum_required(VERSION 3.20)
if(POLICY CMP0135)
    cmake_policy(SET CMP0135 NEW)
endif()
project(mephi_vm LANGUAGES CXX)

find_package(nlohmann_json 3.11 QUIET)
if(NOT nlohmann_json_FOUND)
    include(FetchContent)
    FetchContent_Declare(nlohmann_json
        URL https://github.com/nlohmann/json/releases/download/v3.11.3/json.tar.xz
        URL_HASH SHA256=d6c65aca6b1ed68e7a182f4757257b107ae403032760ed6ef121c9d55e81757d)
    FetchContent_MakeAvailable(nlohmann_json)
endif()

add_library(mephi_vm src/program.cpp src/json_input.cpp src/runtime.cpp src/verifier.cpp
    src/assembly.cpp src/linker.cpp)
target_compile_features(mephi_vm PUBLIC cxx_std_20)
target_include_directories(mephi_vm PUBLIC include)
target_link_libraries(mephi_vm PRIVATE nlohmann_json::nlohmann_json)

add_executable(vm src/main.cpp)
target_link_libraries(vm PRIVATE mephi_vm)

include(CTest)
if(BUILD_TESTING)
    find_package(Python3 3.10 REQUIRED COMPONENTS Interpreter)
    add_executable(vm_runtime_tests tests/runtime.cpp)
    target_link_libraries(vm_runtime_tests PRIVATE mephi_vm)
    add_test(NAME vm_runtime COMMAND vm_runtime_tests)
    add_test(NAME vm_integration COMMAND ${Python3_EXECUTABLE}
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/integration.py" "$<TARGET_FILE:vm>")
    add_test(NAME vm_cli COMMAND ${CMAKE_COMMAND}
        "-DVM=$<TARGET_FILE:vm>"
        "-DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/examples"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.cmake")
    add_test(NAME vm_verifier COMMAND ${CMAKE_COMMAND}
        "-DVM=$<TARGET_FILE:vm>"
        "-DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/examples"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/verifier.cmake")
    add_test(NAME vm_assembly COMMAND ${CMAKE_COMMAND}
        "-DVM=$<TARGET_FILE:vm>"
        "-DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/examples"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/assembly.cmake")
    add_test(NAME vm_linker COMMAND ${CMAKE_COMMAND}
        "-DVM=$<TARGET_FILE:vm>"
        "-DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/examples"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/linker.cmake")
    add_test(NAME vm_compiler COMMAND ${CMAKE_COMMAND}
        "-DVM=$<TARGET_FILE:vm>"
        "-DPYTHON=${Python3_EXECUTABLE}"
        "-DCOMPILER=${CMAKE_CURRENT_SOURCE_DIR}/tools/compiler.py"
        "-DEXAMPLES=${CMAKE_CURRENT_SOURCE_DIR}/examples"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/tests/compiler.cmake")
endif()
