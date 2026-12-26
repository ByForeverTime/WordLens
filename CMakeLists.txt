cmake_minimum_required(VERSION 3.16)
project(wordlens LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(MSVC)
    add_compile_options(/utf-8 /W4 /EHsc)
else()
    add_compile_options(-Wall -Wextra)
endif()

add_library(wordlens_core STATIC
    src/core/state_machine.cpp
    src/core/dictionary.cpp
    src/core/translator.cpp
    src/core/wordbook.cpp
)
target_include_directories(wordlens_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)

enable_testing()
add_executable(wordlens_tests
    tests/test_main.cpp
    tests/test_state_machine.cpp
    tests/test_dictionary.cpp
    tests/test_translator.cpp
    tests/test_wordbook.cpp
)
target_link_libraries(wordlens_tests PRIVATE wordlens_core)
add_test(NAME wordlens_unit_tests COMMAND wordlens_tests)

# 链路验证工具：控制台读取微软拼音候选（实现 ICandidateProvider 契约）
option(WORDLENS_PROBE_DEBUG "Enable debug/dump output in ime_probe" OFF)
add_executable(ime_probe tools/ime_probe.cpp)
target_compile_definitions(ime_probe PRIVATE
    $<$<BOOL:${WORDLENS_PROBE_DEBUG}>:WORDLENS_PROBE_DEBUG>
)
target_link_libraries(ime_probe PRIVATE wordlens_core user32 ole32 oleaut32)
