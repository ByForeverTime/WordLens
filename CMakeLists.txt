cmake_minimum_required(VERSION 3.16)
project(wordlens LANGUAGES CXX)

# 静态链接 CRT（Release /MT、Debug /MTd），分发时目标机无需安装 VC++ 运行库。
# 必须在 project() 之前设置，以作用于后续所有 target。
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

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
    src/core/ui_stability.cpp
)
target_include_directories(wordlens_core PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/core)

# 基础库：日志等通用能力，平台无关，供 core/app/platform 复用
add_library(wordlens_base STATIC
    src/base/log/log.cpp
)
target_include_directories(wordlens_base PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/base)

enable_testing()
add_executable(wordlens_tests
    tests/test_main.cpp
    tests/test_state_machine.cpp
    tests/test_dictionary.cpp
    tests/test_translator.cpp
    tests/test_wordbook.cpp
    tests/test_ui_stability.cpp
    tests/test_log.cpp
    tests/test_app_render.cpp
    tests/test_settings.cpp
)
target_link_libraries(wordlens_tests PRIVATE wordlens_app wordlens_platform wordlens_core wordlens_base)
add_test(NAME wordlens_unit_tests COMMAND wordlens_tests)

# 输入法探针：Windows 读取微软拼音候选，macOS 探测候选窗口和辅助功能节点
if(WIN32)
    option(WORDLENS_PROBE_DEBUG "Enable debug/dump output in ime_probe" OFF)
    add_executable(ime_probe tools/ime_probe.cpp)
    target_compile_definitions(ime_probe PRIVATE
        $<$<BOOL:${WORDLENS_PROBE_DEBUG}>:WORDLENS_PROBE_DEBUG>
    )
    target_link_libraries(ime_probe PRIVATE wordlens_core user32 ole32 oleaut32)
elseif(APPLE)
    enable_language(OBJCXX)
    add_executable(mac_ime_probe tools/mac_ime_probe.mm)
    set_target_properties(mac_ime_probe PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_compile_options(mac_ime_probe PRIVATE -fobjc-arc)
    target_link_libraries(mac_ime_probe PRIVATE "-framework AppKit" "-framework Carbon"
        "-framework ApplicationServices" "-framework CoreGraphics")
endif()

# 可移植层：平台抽象 + 应用编排（core / app 不依赖 Win32，供未来 macOS 复用）
add_library(wordlens_platform STATIC
    src/platform/settings.cpp
)
target_include_directories(wordlens_platform PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/platform)
target_link_libraries(wordlens_platform PUBLIC wordlens_core wordlens_base)

add_library(wordlens_app STATIC
    src/app/app_runtime.cpp
)
target_include_directories(wordlens_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/app)
target_link_libraries(wordlens_app PUBLIC wordlens_core wordlens_platform)

# macOS 平台层
if(APPLE)
    target_sources(wordlens_tests PRIVATE tests/test_mac_ime.cpp src/platform/mac/ime/parser.cpp)
    add_library(wordlens_mac STATIC
        src/platform/mac/mac_overlay.mm
        src/platform/mac/ime/provider.mm
        src/platform/mac/ime/parser.cpp
        src/platform/mac/ime/sogou.mm
        src/platform/mac/ime/apple_pinyin.cpp
    )
    set_target_properties(wordlens_mac PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES)
    target_compile_options(wordlens_mac PRIVATE $<$<COMPILE_LANGUAGE:OBJCXX>:-fobjc-arc>)
    target_link_libraries(wordlens_mac PUBLIC wordlens_app "-framework AppKit" "-framework Carbon"
        "-framework ApplicationServices" "-framework CoreGraphics")
    # 与 Windows 共用图标源，构建时生成标准和 Retina 尺寸。
    set(icon_dir "${CMAKE_CURRENT_BINARY_DIR}/WordLens.iconset")
    set(icon_file "${CMAKE_CURRENT_BINARY_DIR}/WordLens.icns")
    set(icon_source "${CMAKE_CURRENT_SOURCE_DIR}/assets/wordlens-icon.png")
    set(icon_commands)
    foreach(size 16 32 128 256 512)
        math(EXPR retina "${size} * 2")
        list(APPEND icon_commands
            COMMAND /usr/bin/sips -z ${size} ${size} "${icon_source}" --out "${icon_dir}/icon_${size}x${size}.png"
            COMMAND /usr/bin/sips -z ${retina} ${retina} "${icon_source}" --out "${icon_dir}/icon_${size}x${size}@2x.png")
    endforeach()
    add_custom_command(OUTPUT "${icon_file}"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${icon_dir}"
        ${icon_commands}
        COMMAND /usr/bin/iconutil -c icns "${icon_dir}" -o "${icon_file}"
        DEPENDS "${icon_source}" VERBATIM)
    set_source_files_properties("${icon_file}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    add_executable(WordLens MACOSX_BUNDLE src/platform/mac/mac_main.mm "${icon_file}")
    set_target_properties(WordLens PROPERTIES OBJCXX_STANDARD 17 OBJCXX_STANDARD_REQUIRED YES
        MACOSX_BUNDLE_ICON_FILE WordLens.icns
        MACOSX_BUNDLE_GUI_IDENTIFIER "org.wordlens.desktop" MACOSX_BUNDLE_BUNDLE_NAME "WordLens")
    target_compile_options(WordLens PRIVATE -fobjc-arc)
    target_link_libraries(WordLens PRIVATE wordlens_mac)
    foreach(resource cedict.txt ecdict.csv NOTICE.md ECDICT-NOTICE.md)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/dict/${resource}")
            target_sources(WordLens PRIVATE dict/${resource})
            set_source_files_properties(dict/${resource} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/dict)
        else()
            message(WARNING "WordLens 缺少 dict/${resource}，补齐后请重新配置 CMake")
        endif()
    endforeach()
endif()

# Windows 应用层：Win32 平台实现 + 正式可执行程序
if(WIN32)
    add_library(wordlens_win STATIC
        src/platform/win/win_overlay.cpp
        src/platform/win/win_platform.cpp
        src/platform/win/auto_start.cpp
        src/platform/win/ime_monitor.cpp
        src/platform/win/ms_pinyin_provider.cpp
        src/platform/win/settings_dialog.cpp
    )
    target_include_directories(wordlens_win PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/win)
    target_compile_definitions(wordlens_win PUBLIC NOMINMAX)
    target_link_libraries(wordlens_win PUBLIC wordlens_app
        user32 gdi32 shell32 ole32 oleaut32 advapi32 comctl32)

    add_executable(WordLens WIN32
        src/platform/win/win_main.cpp
        src/platform/win/wordlens.rc
    )
    target_include_directories(WordLens PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src/platform/win)
    target_link_libraries(WordLens PRIVATE wordlens_win)
endif()
