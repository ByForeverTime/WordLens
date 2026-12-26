#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#include "app_runtime.hpp"
#include "ime/provider.hpp"
#include "mac_overlay.hpp"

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
void editSettings(app::AppRuntime& runtime, const fs::path& data) {
    auto& s = runtime.mutableSettings();
    NSAlert* dialog = [NSAlert new];
    dialog.messageText = @"词镜 · 面板设置";
    [dialog addButtonWithTitle:@"保存"];
    [dialog addButtonWithTitle:@"取消"];
    NSView* form = [[NSView alloc] initWithFrame:NSMakeRect(0, 0, 300, 220)];
    auto choice = [&](NSString* title, int y, NSArray<NSString*>* values, int selected) {
        NSTextField* label = [NSTextField labelWithString:title];
        label.frame = NSMakeRect(0, y + 3, 90, 22);
        [form addSubview:label];
        NSPopUpButton* menu = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(95, y, 200, 28) pullsDown:NO];
        [menu addItemsWithTitles:values];
        [menu selectItemAtIndex:selected];
        [form addSubview:menu];
        return menu;
    };
    auto theme = choice(@"外观", 185, @[@"浅色", @"深色", @"跟随系统"], int(s.theme));
    auto layout = choice(@"候选布局", 149, @[@"单行", @"双行"], int(s.layout));
    auto font = choice(@"字号", 113, @[@"14", @"15", @"17"], s.zh_font_pt == 14 ? 0 : s.zh_font_pt == 17 ? 2 : 1);
    auto option = [&](NSString* title, int y, bool enabled) {
        NSButton* check = [NSButton checkboxWithTitle:title target:nil action:nil];
        check.frame = NSMakeRect(0, y, 295, 24);
        check.state = enabled ? NSControlStateValueOn : NSControlStateValueOff;
        [form addSubview:check];
        return check;
    };
    auto numbers = option(@"显示候选序号", 78, s.show_numbers);
    auto copy = option(@"点击候选行复制释义", 47, s.click_to_copy);
    auto transparent = option(@"半透明背景", 16, s.transparent);
    dialog.accessoryView = form;
    if ([dialog runModal] != NSAlertFirstButtonReturn) return;
    s.theme = ThemePreference(theme.indexOfSelectedItem);
    s.layout = LayoutMode(layout.indexOfSelectedItem);
    s.zh_font_pt = int(font.titleOfSelectedItem.intValue);
    s.show_numbers = numbers.state == NSControlStateValueOn;
    s.click_to_copy = copy.state == NSControlStateValueOn;
    s.transparent = transparent.state == NSControlStateValueOn;
    runtime.applySettings(data);
    if (!saveSettings(data / "settings.json", s)) {
        NSAlert* warning = [NSAlert new];
        warning.messageText = @"面板设置已应用，但无法写入数据目录";
        [warning runModal];
    }
}

NSString* ns(const std::wstring& text) {
    return [[NSString alloc] initWithBytes:text.data() length:text.size() * sizeof(wchar_t)
                                 encoding:NSUTF32LittleEndianStringEncoding];
}

class Services final : public IPlatformServices {
    NSStatusItem* item_ = nil;
    WLMenu* target_ = [WLMenu new];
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
        item_.button.title = @"词镜";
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
    void logDiag(const std::wstring&) override {}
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
        auto view = macos::makeOverlay();
        app::AppRuntime runtime(*view, services, settings);
        services.runtime = &runtime;
        runtime.setSettingsCallback([&] { editSettings(runtime, services.data); });
        runtime.init(services.data, dict);
        auto* overlay = view.get();
        auto* svc = &services;
        bool haveZh = fs::exists(dict / "cedict.txt"), haveEn = fs::exists(dict / "ecdict.csv");
        NSTimer* timer = [NSTimer scheduledTimerWithTimeInterval:settings.tick_interval_ms / 1000.0 repeats:YES
            block:^(NSTimer*) {
                auto& app = *svc->runtime;
                svc->syncMonitor();
                if (app.controller().enabled()) {
                    bool ime = app.controller().mode() == Mode::Ime;
                    std::wstring hint;
                    if (!app.dictReady()) hint = L"正在加载离线词典…";
                    else if (!AXIsProcessTrusted()) hint = L"请从菜单栏「词镜」授权辅助功能";
                    else if (ime && macos::currentSource() == macos::ime::Source::ApplePinyin) hint = L"苹果拼音暂未支持，请切换到搜狗输入法";
                    else if (ime && macos::currentSource() != macos::ime::Source::Sogou) hint = L"请切换到搜狗输入法";
                    else if ((ime && !haveZh) || (!ime && !haveEn)) hint = L"未找到离线词典，请检查应用资源";
                    else if (ime) hint = L"搜狗输入法 · 等待候选词";
                    macos::setOverlayHint(*overlay, hint);
                }
                app.tick();
            }];
        [NSApp run];
        [timer invalidate];
        services.stopMonitor();
    }
    return 0;
}
