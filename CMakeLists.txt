cmake_minimum_required(VERSION 3.16)
project(cijing LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4 /EHsc)
else()
    add_compile_options(-Wall -Wextra)
endif()

add_library(cijing_core STATIC
    src/core/state_machine.cpp
    src/core/dictionary.cpp
    src/core/translator.cpp
    src/core/wordbook.cpp
)
target_include_directories(cijing_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)

enable_testing()
add_executable(cijing_tests
    tests/test_main.cpp
    tests/test_state_machine.cpp
    tests/test_dictionary.cpp
    tests/test_translator.cpp
    tests/test_wordbook.cpp
)
target_link_libraries(cijing_tests PRIVATE cijing_core)
add_test(NAME cijing_unit_tests COMMAND cijing_tests)

# 链路验证工具：控制台读取微软拼音候选（实现 ICandidateProvider 契约）
add_executable(ime_probe tools/ime_probe.cpp)
target_link_libraries(ime_probe PRIVATE cijing_core user32 ole32 oleaut32)
