#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#include "app_runtime.hpp"
#include "ime/provider.hpp"
#include "mac_overlay.hpp"
#include "mac_settings.hpp"
#include "log/log.hpp"

using namespace wordlens;
using namespace wordlens::platform;
namespace macos = wordlens::platform::mac;
namespace fs = std::filesystem;

@interface WLMenu : NSObject
@property(copy) void (^action)(NSInteger);
@end
@implementation WLMenu
- (void)choose:(NSMenuItem*)sender { self.action(sender.tag); }
@end

namespace {
NSString* ns(const std::wstring& text) {
    return [[NSString alloc] initWithBytes:text.data() length:text.size() * sizeof(wchar_t)
                                 encoding:NSUTF32LittleEndianStringEncoding];
}

class Services final : public IPlatformServices {
    NSStatusItem* item_ = nil;
    WLMenu* target_ = [WLMenu new];
    NSWindow* settingsWindow_ = nil;
    EventHotKeyRef keys_[2]{};
    EventHandlerRef handler_ = nullptr;
    ::id monitor_ = nil;
    ::id observer_ = nil;
    std::function<void(wchar_t)> letter_;
    std::function<void()> back_, clear_;

    static OSStatus hotkey(EventHandlerCallRef, EventRef event, void* ctx) {
        EventHotKeyID key{};
        if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr,
                              sizeof(key), nullptr, &key) != noErr || key.signature != 'WLns')
            return eventNotHandledErr;
        static_cast<Services*>(ctx)->perform(key.id);
        return noErr;
    }

public:
    app::AppRuntime* runtime = nullptr;
    fs::path data;
    Platform id() const override { return Platform::macOS; }
    bool registerHotkey(HotkeyBinding b, int slot) override {
        static const UInt32 codes[] = {kVK_F1,kVK_F2,kVK_F3,kVK_F4,kVK_F5,kVK_F6,
                                       kVK_F7,kVK_F8,kVK_F9,kVK_F10,kVK_F11,kVK_F12};
        int i = int(b.key) - int(KeyCode::F1);
        if (i < 0 || i >= 12 || slot < 0 || slot > 1) return false;
        if (!handler_) {
            EventTypeSpec spec{kEventClassKeyboard, kEventHotKeyPressed};
            if (InstallApplicationEventHandler(hotkey, 1, &spec, this, &handler_) != noErr) return false;
        }
        UInt32 mods = (b.ctrl ? controlKey : 0) | (b.alt ? optionKey : 0) | (b.shift ? shiftKey : 0);
        return RegisterEventHotKey(codes[i], mods, {'WLns', UInt32(slot)}, GetApplicationEventTarget(),
                                   0, &keys_[slot]) == noErr;
    }
    void unregisterHotkeys() override {
        for (auto& key : keys_) {
            if (key) UnregisterEventHotKey(key);
            key = nullptr;
        }
    }
    bool bindKeys(const UiSettings& from, const UiSettings& to) {
        HotkeyBinding before[] = {from.toggle_key, from.mode_key};
        HotkeyBinding after[] = {to.toggle_key, to.mode_key};
        bool changed[2]{};
        // 先释放变化的槽位，允许互换，同时保留未修改的绑定。
        for (int i = 0; i < 2; ++i) {
            changed[i] = formatHotkey(before[i]) != formatHotkey(after[i]);
            if (changed[i] && keys_[i]) {
                UnregisterEventHotKey(keys_[i]);
                keys_[i] = nullptr;
            }
        }
        bool ok = true;
        for (int i = 0; i < 2; ++i)
            if (changed[i] && !registerHotkey(after[i], i)) ok = false;
        return ok;
    }
    void configureLog(const UiSettings& s) {
        auto& log = base::Logger::instance();
        log.setLevel(base::LogLevel(s.log_level));
        log.setMaxBytes(size_t(s.log_max_kb) * 1024);
        log.setPath(s.log_path.empty() ? data / "panel.log" : fs::path(s.log_path));
        log.setEnabled(s.enable_log);
    }
    void editSettings(const std::function<NSString*(const UiSettings&)>& apply) {
        if (!settingsWindow_.visible)
            settingsWindow_ = macos::settings::create(runtime->settings(), data, apply);
        [settingsWindow_ makeKeyAndOrderFront:nil];
    }
    NSString* applySettings(UiSettings draft) {
        auto& current = runtime->mutableSettings();
        // 设置窗口保持打开期间，用户仍可拖动主面板。
        draft.panel_x = current.panel_x;
        draft.panel_y = current.panel_y;
        const auto staged = data / ("settings." + std::to_string(NSProcessInfo.processInfo.processIdentifier) + ".tmp");
        UiSettings check;
        check.toggle_key.key = check.mode_key.key = KeyCode::None;
        if (!saveSettings(staged, draft)) {
            int code = errno;
            return code == EACCES || code == EPERM ? @"配置目录拒绝写入，请检查权限。" : @"临时配置写入失败，请检查磁盘空间和目录。";
        }
        if (!loadSettings(staged, check) ||
            formatHotkey(check.toggle_key) != formatHotkey(draft.toggle_key) ||
            formatHotkey(check.mode_key) != formatHotkey(draft.mode_key))
            return @"临时配置回读校验失败，未保存。";
        if (!bindKeys(current, draft)) {
            if (!bindKeys(draft, current)) return @"原快捷键恢复失败，请从菜单栏重新设置。";
            return @"快捷键注册失败，未保存。请换键或增加修饰键。";
        }
        std::error_code ec;
        fs::rename(staged, data / "settings.json", ec);
        if (ec) {
            if (!bindKeys(draft, current)) return @"保存和快捷键恢复失败，请从菜单栏重新设置。";
            return [NSString stringWithFormat:@"替换配置失败：%s", ec.message().c_str()];
        }
        current = draft;
        configureLog(current);
        runtime->applySettings(data);
        logDiag(L"[app] settings applied");
        return nil;
    }
    void perform(NSInteger action) {
        switch (action) {
        case 0: runtime->onToggleEnabled(); break;
        case 1: runtime->onToggleMode(); break;
        case 2:
            if (runtime->controller().enabled()) runtime->onShowPanel();
            else runtime->onToggleEnabled();
            break;
        case 3: runtime->onSettings(); break;
        case 4: {
            NSDictionary* options = @{(__bridge NSString*)kAXTrustedCheckOptionPrompt: @YES};
            if (AXIsProcessTrustedWithOptions((__bridge CFDictionaryRef)options)) showNotice(L"辅助功能已授权");
            break;
        }
        case 5: [NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithFileSystemRepresentation:data.c_str()
                                                                                 isDirectory:YES relativeToURL:nil]]; break;
        case 6: quit(); break;
        }
        syncMonitor();
    }
    bool initTray(const TrayCallbacks&) override {
        item_ = [NSStatusBar.systemStatusBar statusItemWithLength:NSVariableStatusItemLength];
        NSImage* icon = [NSApp.applicationIconImage copy];
        icon.size = NSMakeSize(18, 18);
        item_.button.image = icon;
        item_.button.toolTip = @"WordLens · 词镜";
        if (!icon) item_.button.title = @"词镜";
        target_.action = ^(NSInteger tag) { perform(tag); };
        NSMenu* menu = [[NSMenu alloc] initWithTitle:@"WordLens"];
        NSInteger tag = 0;
        for (NSString* name in @[@"启用 / 停用", @"切换模式", @"显示面板", @"设置…", @"辅助功能授权…", @"打开数据目录", @"退出词镜"]) {
            if (tag == 3 || tag == 6) [menu addItem:NSMenuItem.separatorItem];
            NSMenuItem* entry = [menu addItemWithTitle:name action:@selector(choose:) keyEquivalent:@""];
            entry.target = target_;
            entry.tag = tag++;
        }
        item_.menu = menu;
        return true;
    }
    void showNotice(const std::wstring& text) override {
        NSAlert* alert = [NSAlert new];
        alert.messageText = @"WordLens · 词镜";
        alert.informativeText = ns(text);
        [alert runModal];
    }
    void logDiag(const std::wstring& line) override {
        auto offset = line.find(L" comp=");
        base::Logger::instance().log(offset == std::wstring::npos ? base::LogLevel::Info : base::LogLevel::Debug,
                                    line.substr(0, offset));
    }
    void setClipboard(const std::wstring& text) override {
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard setString:ns(text) forType:NSPasteboardTypeString];
    }
    bool isSystemDark() const override {
        return [[NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:
            @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqual:NSAppearanceNameDarkAqua];
    }
    std::unique_ptr<ICandidateProvider> createCandidateProvider() override { return macos::makeProvider(); }
    void startInputMonitor(std::function<void(wchar_t)> letter, std::function<void()> back,
                           std::function<void()> clear) override {
        letter_ = letter;
        back_ = back;
        clear_ = clear;
    }
    void stopMonitor() {
        if (monitor_) [NSEvent removeMonitor:monitor_];
        if (observer_) [NSWorkspace.sharedWorkspace.notificationCenter removeObserver:observer_];
        monitor_ = observer_ = nil;
    }
    void syncMonitor() {
        if (!runtime->controller().shouldCollectLetters() || !AXIsProcessTrusted() || IsSecureEventInputEnabled()) {
            if (monitor_) { stopMonitor(); clear_(); }
            return;
        }
        if (monitor_) return;
        if (observer_) stopMonitor();
        observer_ = [NSWorkspace.sharedWorkspace.notificationCenter addObserverForName:NSWorkspaceDidActivateApplicationNotification
            object:nil queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification*) { clear_(); }];
        monitor_ = [NSEvent addGlobalMonitorForEventsMatchingMask:NSEventMaskKeyDown | NSEventMaskLeftMouseDown
            handler:^(NSEvent* e) {
                if (e.type != NSEventTypeKeyDown || IsSecureEventInputEnabled() ||
                    (e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagControl))) {
                    clear_(); return;
                }
                if (e.keyCode == kVK_Delete) { back_(); return; }
                NSString* s = e.charactersIgnoringModifiers.lowercaseString;
                unichar ch = s.length == 1 ? [s characterAtIndex:0] : 0;
                if (ch >= 'a' && ch <= 'z') letter_(ch);
                else clear_();
            }];
    }
    void quit() override { [NSApp stop:nil]; }
    ~Services() override {
        [settingsWindow_ close];
        stopMonitor();
        unregisterHotkeys();
        if (handler_) RemoveEventHandler(handler_);
        [NSStatusBar.systemStatusBar removeStatusItem:item_];
    }
};
} // namespace

int main() {
    @autoreleasepool {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        Services services;
        NSURL* support = [NSFileManager.defaultManager URLsForDirectory:NSApplicationSupportDirectory
                                                             inDomains:NSUserDomainMask].firstObject;
        services.data = fs::path(support.fileSystemRepresentation) / "WordLens";
        auto dict = fs::path(NSBundle.mainBundle.resourceURL.fileSystemRepresentation) / "dict";
        UiSettings settings;
        loadSettings(services.data / "settings.json", settings);
        services.configureLog(settings);
        auto view = macos::makeOverlay();
        app::AppRuntime runtime(*view, services, settings);
        services.runtime = &runtime;
        macos::configureSampling(settings.uia_poll_ms, settings.uia_idle_ms);
        runtime.init(services.data, dict);
        auto* overlay = view.get();
        auto* svc = &services;
        bool haveZh = fs::exists(dict / "cedict.txt"), haveEn = fs::exists(dict / "ecdict.csv");
        auto refresh = ^(NSTimer*) {
                auto& app = *svc->runtime;
                svc->syncMonitor();
                if (app.controller().enabled()) {
                    bool ime = app.controller().mode() == Mode::Ime;
                    std::wstring hint;
                    if (!app.dictReady()) hint = L"正在加载离线词典…";
                    else if (!AXIsProcessTrusted()) hint = L"请从菜单栏「词镜」授权辅助功能";
                    else if (ime && macos::currentSource() == macos::ime::Source::ApplePinyin)
                        hint = IsSecureEventInputEnabled() ? L"安全输入 · 暂停读取" : L"苹果拼音（实验）· 等待候选词";
                    else if (ime && macos::currentSource() != macos::ime::Source::Sogou) hint = L"请切换到搜狗或苹果简体拼音";
                    else if ((ime && !haveZh) || (!ime && !haveEn)) hint = L"未找到离线词典，请检查应用资源";
                    else if (ime) hint = L"搜狗输入法 · 等待候选词";
                    macos::setOverlayHint(*overlay, hint);
                }
                app.tick();
        };
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:settings.tick_interval_ms / 1000.0
                                                        repeats:YES block:refresh];
        runtime.setSettingsCallback([&] {
            services.editSettings([&](const UiSettings& draft) -> NSString* {
                UiSettings before = runtime.settings();
                if (NSString* error = services.applySettings(draft)) return error;
                const auto& after = runtime.settings();
                if (before.uia_poll_ms != after.uia_poll_ms || before.uia_idle_ms != after.uia_idle_ms)
                    macos::configureSampling(after.uia_poll_ms, after.uia_idle_ms);
                if (before.tick_interval_ms != after.tick_interval_ms) {
                    [timer invalidate];
                    timer = [NSTimer scheduledTimerWithTimeInterval:after.tick_interval_ms / 1000.0
                                                           repeats:YES block:refresh];
                }
                return nil;
            });
        });
        [NSApp run];
        [timer invalidate];
        services.stopMonitor();
    }
    return 0;
}
