#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <memory>

#include "../../app/app_runtime.hpp"
#include "../platform.hpp"
#include "log/log.hpp"
#include "auto_start.hpp"
#include "settings_dialog.hpp"
#include "win_overlay.hpp"
#include "win_platform.hpp"

namespace fs = std::filesystem;

namespace {
void enableDpiAwareness() {
    HMODULE shcore = LoadLibraryW(L"shcore.dll");
    if (shcore) {
        using Fn = HRESULT(WINAPI*)(int);
        if (auto* fn = reinterpret_cast<Fn>(GetProcAddress(shcore, "SetProcessDpiAwareness"))) {
            fn(2); // PROCESS_PER_MONITOR_DPI_AWARE
        }
        FreeLibrary(shcore);
    } else {
        SetProcessDPIAware();
    }
}

fs::path findDictDir(const fs::path& exe_dir) {
    std::error_code ec;
    const fs::path candidates[] = {
        exe_dir / "dict",
        exe_dir.parent_path() / "dict",
        fs::current_path(ec) / "dict",
    };
    for (const auto& p : candidates) {
        if (fs::exists(p / "cedict.txt", ec) || fs::exists(p / "ecdict.csv", ec)) return p;
    }
    return exe_dir / "dict";
}

fs::path localAppDataDir() {
    wchar_t buf[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, 0, buf))) {
        return fs::path(buf) / "WordLens";
    }
    return fs::current_path() / "WordLensData";
}
} // namespace

namespace {
LONG WINAPI crashFilter(PEXCEPTION_POINTERS info) {
    if (info && info->ExceptionRecord) {
        WL_LOG_ERROR(L"[crash] code=0x%08x addr=%p",
                                          info->ExceptionRecord->ExceptionCode,
                                          info->ExceptionRecord->ExceptionAddress);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    SetUnhandledExceptionFilter(&crashFilter);
    enableDpiAwareness();

    HANDLE mutex = CreateMutexW(nullptr, FALSE, L"WordLensSingleInstance");
    (void)mutex; // 进程存活期间保持句柄，用于单实例检测
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"WordLens 已在运行，请查看右下角托盘图标。",
                    L"WordLens", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    const fs::path data_dir = localAppDataDir();
    wchar_t exe[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const fs::path exe_dir = fs::path(exe).parent_path();
    const fs::path dict_dir = findDictDir(exe_dir);

    wordlens::platform::UiSettings settings;
    wordlens::platform::loadSettings(data_dir / "settings.json", settings);
    // 以注册表实际状态为准，避免用户手动删掉自启项后配置仍显示开启
    settings.auto_start = wordlens::platform::win::isAutoStartEnabled();

    // 日志默认关闭；通过设置里的 enable_log 或 --log 命令行参数显式开启
    const bool cmd_log = wcsstr(GetCommandLineW(), L"--log") != nullptr;
    auto& logger = wordlens::base::Logger::instance();
    auto applyLoggerSettings = [&](const wordlens::platform::UiSettings& s) {
        if (s.log_path.empty()) logger.setDataDir(data_dir);
        else logger.setPath(std::filesystem::path(s.log_path));
        logger.setLevel(static_cast<wordlens::base::LogLevel>(
            std::clamp(s.log_level, 0, 3)));
        logger.setMaxBytes(static_cast<size_t>(std::max(32, s.log_max_kb)) * 1024);
        logger.setEnabled(s.enable_log || cmd_log);
    };
    applyLoggerSettings(settings);
    WL_LOG_INFO(L"[boot] WordLens start (log=%d)", logger.enabled() ? 1 : 0);

    wordlens::platform::win::WinPlatform platform;
    wordlens::platform::win::WinOverlay overlay;
    platform.setMessageWindow(platform.ensureMessageWindow());

    wordlens::app::AppRuntime app(overlay, platform, settings);
    platform.setGate([&app]() { return app.controller().enabled(); },
                     [&app]() { return static_cast<int>(app.controller().mode()); });
    platform.setTickCallback([&app]() { app.tick(); });

    wordlens::platform::win::SettingsDialog dialog(
        app.mutableSettings(), data_dir,
        [&]() {
            const auto& s = app.settings();
            wordlens::platform::win::applyAutoStart(s.auto_start);
            wordlens::platform::saveSettings(data_dir / "settings.json", s);
            applyLoggerSettings(s);
            platform.setTickInterval(s.tick_interval_ms);
            platform.setProviderTiming(s.uia_poll_ms, s.uia_idle_ms);
            app.applySettings(data_dir);
            platform.unregisterHotkeys();
            if (!platform.registerHotkey(s.toggle_key, 0) ||
                !platform.registerHotkey(s.mode_key, 1)) {
                platform.showNotice(L"部分热键被占用，已启用键盘钩子兜底，可在设置中改键");
            }
        });

    app.setSettingsCallback([&]() { dialog.show(platform.ensureMessageWindow()); });
    app.init(data_dir, dict_dir);
    SetTimer(platform.ensureMessageWindow(), 1,
             static_cast<UINT>(std::max(30, settings.tick_interval_ms)), nullptr);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return 0;
}
