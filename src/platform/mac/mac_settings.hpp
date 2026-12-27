#pragma once

#import <AppKit/AppKit.h>
#include "platform.hpp"
#include "wordbook.hpp"
#include <functional>

@interface WLSettingsAction : NSObject
@property(copy) void (^invoke)(void);
@end
@implementation WLSettingsAction
- (void)run:(id)sender { self.invoke(); }
@end

// AppKit 不持有按钮的 target，窗口负责维护操作对象的生命周期。
@interface WLSettingsWindow : NSWindow
@property(strong) NSMutableArray<WLSettingsAction*>* actions;
@end
@implementation WLSettingsWindow
@end

namespace wordlens::platform::mac {
namespace settings {

// 与 Windows 端共用 UiSettings，原生关闭按钮仅丢弃尚未保存的编辑。
inline NSView* page(NSTabView* tabs, NSString* name) {
    NSTabViewItem* item = [[NSTabViewItem alloc] initWithIdentifier:name];
    item.label = name;
    item.view = [[NSView alloc] initWithFrame:tabs.contentRect];
    [tabs addTabViewItem:item];
    return item.view;
}

inline void label(NSView* page, NSString* title, int x, int y, int width, bool heading = false) {
    NSTextField* field = [NSTextField labelWithString:title];
    field.frame = NSMakeRect(x, y, width, 22);
    if (heading) field.font = [NSFont boldSystemFontOfSize:13];
    else field.textColor = NSColor.secondaryLabelColor;
    [page addSubview:field];
}

inline NSPopUpButton* choice(NSView* page, int x, int y, int width, NSArray<NSString*>* values, int index) {
    NSPopUpButton* menu = [[NSPopUpButton alloc] initWithFrame:NSMakeRect(x, y, width, 28) pullsDown:NO];
    [menu addItemsWithTitles:values];
    [menu selectItemAtIndex:index >= 0 && index < int(values.count) ? index : 0];
    [page addSubview:menu];
    return menu;
}

inline NSButton* check(NSView* page, NSString* title, int x, int y, int width, bool enabled) {
    NSButton* box = [NSButton checkboxWithTitle:title target:nil action:nil];
    box.frame = NSMakeRect(x, y, width, 24);
    box.state = enabled ? NSControlStateValueOn : NSControlStateValueOff;
    [page addSubview:box];
    return box;
}

inline NSTextField* number(NSView* page, NSString* title, int x, int y, int value, int low, int high) {
    label(page, title, x, y, 128);
    NSTextField* field = [[NSTextField alloc] initWithFrame:NSMakeRect(x + 130, y, 62, 24)];
    field.intValue = value;
    [page addSubview:field];
    label(page, [NSString stringWithFormat:@"%d–%d", low, high], x + 200, y, 96);
    return field;
}

inline bool valid(NSTextField* field, int low, int high) {
    NSScanner* scanner = [NSScanner scannerWithString:field.stringValue];
    int value;
    return [scanner scanInt:&value] && scanner.isAtEnd && value >= low && value <= high;
}

struct HotkeyRow {
    NSPopUpButton* key;
    NSButton *ctrl, *option, *shift;
    HotkeyRow(NSView* page, NSString* title, int y, const HotkeyBinding& binding) {
        label(page, title, 292, y, 80);
        key = choice(page, 380, y, 102, @[@"F1", @"F2", @"F3", @"F4", @"F5", @"F6", @"F7", @"F8",
                                           @"F9", @"F10", @"F11", @"F12"], int(binding.key) - int(KeyCode::F1));
        ctrl = check(page, @"Ctrl", 292, y - 28, 65, binding.ctrl);
        option = check(page, @"Option", 362, y - 28, 82, binding.alt);
        shift = check(page, @"Shift", 452, y - 28, 72, binding.shift);
    }
    void set(const HotkeyBinding& binding) const {
        [key selectItemAtIndex:int(binding.key) - int(KeyCode::F1)];
        ctrl.state = binding.ctrl;
        option.state = binding.alt;
        shift.state = binding.shift;
    }
    HotkeyBinding value() const {
        return {KeyCode(int(KeyCode::F1) + key.indexOfSelectedItem), ctrl.state == NSControlStateValueOn,
                option.state == NSControlStateValueOn, shift.state == NSControlStateValueOn};
    }
};

inline NSTextField* pathField(NSView* view, int y, NSString* title, const std::wstring& value, NSString* hint) {
    label(view, title, 18, y, 95);
    auto field = [[NSTextField alloc] initWithFrame:NSMakeRect(118, y, 350, 24)];
    field.stringValue = [[NSString alloc] initWithBytes:value.data() length:value.size() * sizeof(wchar_t)
                                              encoding:NSUTF32LittleEndianStringEncoding] ?: @"";
    field.placeholderString = hint;
    [view addSubview:field];
    return field;
}

inline NSWindow* create(UiSettings s, std::filesystem::path data, std::function<NSString*(const UiSettings&)> apply) {
    WLSettingsWindow* dialog = [[WLSettingsWindow alloc] initWithContentRect:NSMakeRect(0, 0, 630, 510)
        styleMask:NSWindowStyleMaskTitled | NSWindowStyleMaskClosable backing:NSBackingStoreBuffered defer:NO];
    dialog.title = @"词镜 · 设置";
    dialog.releasedWhenClosed = NO;
    [dialog center];
    NSTabView* tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(14, 54, 602, 442)];
    NSView* general = page(tabs, @"常规与快捷键");
    label(general, @"外观", 18, 365, 180, true);
    label(general, @"主题", 18, 329, 88);
    auto theme = choice(general, 106, 329, 148, @[@"浅色", @"暗色", @"跟随系统"], int(s.theme));
    label(general, @"布局", 18, 293, 88);
    auto layout = choice(general, 106, 293, 148, @[@"单行", @"双行"], int(s.layout));
    label(general, @"字号", 18, 257, 88);
    auto font = choice(general, 106, 257, 148, @[@"紧凑 (14)", @"标准 (15)", @"放大 (17)"],
                       s.zh_font_pt == 14 ? 0 : s.zh_font_pt == 17 ? 2 : 1);
    label(general, @"英文字号", 18, 221, 88);
    auto ratio = choice(general, 106, 221, 148, @[@"80%", @"90%", @"100%", @"115%"],
                        s.en_ratio == 0.8 ? 0 : s.en_ratio == 1.0 ? 2 : s.en_ratio == 1.15 ? 3 : 1);
    auto numbers = check(general, @"显示候选编号", 18, 185, 140, s.show_numbers);
    auto transparent = check(general, @"半透明面板", 158, 185, 120, s.transparent);
    label(general, @"全局热键", 292, 365, 180, true);
    HotkeyRow toggle(general, @"总开关", 329, s.toggle_key), mode(general, @"模式切换", 257, s.mode_key);
    label(general, @"部分键盘需同时按住 fn。", 292, 185, 280);
    label(general, @"面板与行为", 18, 141, 180, true);
    label(general, @"启动模式", 18, 103, 84);
    auto initial = choice(general, 106, 103, 185, @[@"模式一 · 候选翻译", @"模式二 · 英文补全"],
                          s.initial_mode == Mode::Prefix ? 1 : 0);
    auto copy = check(general, @"点击候选行复制释义", 310, 103, 232, s.click_to_copy);
    auto width = number(general, @"面板宽度（点）", 18, 64, s.panel_width, 320, 700);
    auto rows = number(general, @"最大行数", 310, 64, s.max_rows, 3, 10);
    label(general, @"顶栏 × 仅隐藏面板；请从菜单栏「词镜」恢复显示或退出。", 18, 19, 540);
    NSView* logs = page(tabs, @"日志与词库");
    label(logs, @"诊断日志", 18, 365, 280, true);
    auto enabled = check(logs, @"启用诊断日志（不记录输入文本）", 18, 331, 380, s.enable_log);
    label(logs, @"日志级别", 18, 292, 90);
    auto level = choice(logs, 118, 292, 134, @[@"错误", @"警告", @"信息", @"调试"], s.log_level);
    auto maxKB = number(logs, @"轮转上限（KB）", 274, 292, s.log_max_kb, 32, 4096);
    auto log = pathField(logs, 252, @"日志路径", s.log_path, @"留空使用默认 panel.log");
    label(logs, @"保留最近一次轮转的 .old 备份。", 18, 220, 510);
    label(logs, @"用户单词本 · 优先于内置词典", 18, 173, 500, true);
    auto book = pathField(logs, 133, @"单词本路径", s.wordbook_path, @"留空使用默认 user_wordbook.tsv");
    label(logs, @"方向 zh2en / en2zh，使用 Tab 分隔；保存设置时重新加载。", 18, 96, 540);
    label(logs, @"文件不存在时可创建空模板。路径留空时使用应用数据目录。", 18, 65, 540);
    dialog.actions = [NSMutableArray array];
    auto button = [&](NSView* parent, NSString* title, int x, int y, int width, void (^block)()) {
        WLSettingsAction* target = [WLSettingsAction new];
        target.invoke = block;
        [dialog.actions addObject:target];
        NSButton* button = [NSButton buttonWithTitle:title target:target action:@selector(run:)];
        button.frame = NSMakeRect(x, y, width, 30);
        [parent addSubview:button];
        return button;
    };
    button(logs, @"浏览…", 472, 249, 88, ^{
        NSSavePanel* picker = [NSSavePanel savePanel];
        picker.nameFieldStringValue = @"panel.log";
        picker.prompt = @"选择";
        if ([picker runModal] == NSModalResponseOK) log.stringValue = picker.URL.path;
    });
    button(logs, @"浏览…", 472, 130, 88, ^{
        NSOpenPanel* picker = [NSOpenPanel openPanel];
        if ([picker runModal] == NSModalResponseOK) book.stringValue = picker.URL.path;
    });
    button(logs, @"打开 / 创建单词本", 14, 21, 180, ^{
        auto path = book.stringValue.length ? std::filesystem::path(book.stringValue.stringByExpandingTildeInPath.fileSystemRepresentation)
                                            : data / "user_wordbook.tsv";
        if (!path.is_absolute() || !UserWordbook::ensureFile(path) ||
            ![NSWorkspace.sharedWorkspace openURL:[NSURL fileURLWithFileSystemRepresentation:path.c_str()
                                                                                 isDirectory:NO relativeToURL:nil]]) {
            NSAlert* alert = [NSAlert new];
            alert.messageText = @"无法打开单词本，请检查路径、权限与默认编辑器。";
            [alert runModal];
        }
    });
    NSView* advanced = page(tabs, @"高级");
    label(advanced, @"刷新与读取节奏 · 保存后立即生效", 18, 365, 530, true);
    auto tick = number(advanced, @"主循环刷新间隔", 18, 318, s.tick_interval_ms, 30, 500);
    label(advanced, @"毫秒 · 默认 80", 336, 318, 228);
    auto active = number(advanced, @"AX 活跃读取间隔", 18, 272, s.uia_poll_ms, 50, 1000);
    label(advanced, @"毫秒 · 默认 120", 336, 272, 228);
    auto idle = number(advanced, @"AX 空闲读取间隔", 18, 226, s.uia_idle_ms, 100, 2000);
    label(advanced, @"毫秒 · 默认 300", 336, 226, 228);
    auto hold = number(advanced, @"空候选确认次数", 18, 180, s.empty_hold_ticks, 1, 10);
    label(advanced, @"次 · 连续读空才清屏", 336, 180, 228);
    auto limit = number(advanced, @"每行释义条数", 18, 134, s.gloss_limit, 1, 6);
    label(advanced, @"条 · 默认 3", 336, 134, 228);
    label(advanced, @"说明", 18, 82, 310, true);
    label(advanced, @"更短的读取间隔会增加系统开销。空闲间隔不得短于活跃间隔。", 18, 48, 538);
    label(advanced, @"启动模式在下次启动时生效。当前模式请使用热键或菜单栏切换。", 18, 20, 538);
    [dialog.contentView addSubview:tabs];
    NSTextField* status = [NSTextField labelWithString:@""];
    status.frame = NSMakeRect(130, 17, 387, 22);
    status.textColor = NSColor.secondaryLabelColor;
    [dialog.contentView addSubview:status];
    __block UiSettings saved = s;
    button(dialog.contentView, @"恢复默认", 14, 14, 110, ^{
        UiSettings defaults;
        status.stringValue = @"";
        if (NSString* error = apply(defaults)) { status.stringValue = error; return; }
        saved = defaults;
        [tabs.window makeFirstResponder:nil];
        [theme selectItemAtIndex:int(defaults.theme)];
        [layout selectItemAtIndex:int(defaults.layout)];
        [font selectItemAtIndex:1];
        [ratio selectItemAtIndex:1];
        numbers.state = defaults.show_numbers;
        transparent.state = defaults.transparent;
        copy.state = defaults.click_to_copy;
        toggle.set(defaults.toggle_key);
        mode.set(defaults.mode_key);
        [initial selectItemAtIndex:defaults.initial_mode == Mode::Prefix ? 1 : 0];
        width.intValue = defaults.panel_width;
        rows.intValue = defaults.max_rows;
        enabled.state = defaults.enable_log;
        [level selectItemAtIndex:defaults.log_level];
        maxKB.intValue = defaults.log_max_kb;
        log.stringValue = book.stringValue = @"";
        tick.intValue = defaults.tick_interval_ms;
        active.intValue = defaults.uia_poll_ms;
        idle.intValue = defaults.uia_idle_ms;
        hold.intValue = defaults.empty_hold_ticks;
        limit.intValue = defaults.gloss_limit;
        status.stringValue = @"已恢复默认并保存";
    });
    NSButton* save = button(dialog.contentView, @"保存", 522, 14, 94, ^{
        status.stringValue = @"";
        [tabs.window makeFirstResponder:nil];
        if (!valid(width, 320, 700) || !valid(rows, 3, 10) || formatHotkey(toggle.value()) == formatHotkey(mode.value())) {
            status.stringValue = @"请检查面板数值范围，并为两个操作选择不同的快捷键。";
            [tabs selectTabViewItemAtIndex:0];
            return;
        }
        NSString* bookPath = book.stringValue.stringByExpandingTildeInPath;
        NSString* logPath = log.stringValue.stringByExpandingTildeInPath;
        if (!valid(maxKB, 32, 4096) || (bookPath.length && !bookPath.isAbsolutePath) ||
            (logPath.length && !logPath.isAbsolutePath) || (bookPath.length && [bookPath isEqualToString:logPath])) {
            status.stringValue = @"请检查日志大小，文件路径须留空或使用不同的绝对路径。";
            [tabs selectTabViewItemAtIndex:1];
            return;
        }
        if (!valid(tick, 30, 500) || !valid(active, 50, 1000) || !valid(idle, 100, 2000) ||
            !valid(hold, 1, 10) || !valid(limit, 1, 6) || active.intValue > idle.intValue) {
            status.stringValue = @"请检查高级数值范围，空闲间隔不得短于活跃间隔。";
            [tabs selectTabViewItemAtIndex:2];
            return;
        }
        UiSettings draft = saved;
        // 留空表示使用默认路径，不将空 NSString 传给文件系统路径转换。
        auto readPath = [](NSString* path, std::wstring& value) {
            value.clear();
            if (!path.length) return true;
            NSData* bytes = [path dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
            if (!bytes || bytes.length % sizeof(wchar_t)) return false;
            value.resize(bytes.length / sizeof(wchar_t));
            [bytes getBytes:value.data() length:bytes.length];
            return value.find(L'\0') == std::wstring::npos;
        };
        if (!readPath(logPath, draft.log_path) || !readPath(bookPath, draft.wordbook_path)) {
            status.stringValue = @"路径包含无效字符，未保存。";
            [tabs selectTabViewItemAtIndex:1];
            return;
        }
        draft.theme = ThemePreference(theme.indexOfSelectedItem);
        draft.layout = LayoutMode(layout.indexOfSelectedItem);
        constexpr int fonts[] = {14, 15, 17};
        draft.zh_font_pt = fonts[font.indexOfSelectedItem];
        draft.en_ratio = ratio.titleOfSelectedItem.intValue / 100.0;
        draft.show_numbers = numbers.state == NSControlStateValueOn;
        draft.click_to_copy = copy.state == NSControlStateValueOn;
        draft.transparent = transparent.state == NSControlStateValueOn;
        draft.toggle_key = toggle.value();
        draft.mode_key = mode.value();
        draft.initial_mode = initial.indexOfSelectedItem ? Mode::Prefix : Mode::Ime;
        draft.panel_width = width.intValue;
        draft.max_rows = rows.intValue;
        draft.enable_log = enabled.state == NSControlStateValueOn;
        draft.log_level = int(level.indexOfSelectedItem);
        draft.log_max_kb = maxKB.intValue;
        draft.tick_interval_ms = tick.intValue;
        draft.uia_poll_ms = active.intValue;
        draft.uia_idle_ms = idle.intValue;
        draft.empty_hold_ticks = hold.intValue;
        draft.gloss_limit = limit.intValue;
        if (NSString* error = apply(draft)) { status.stringValue = error; return; }
        saved = draft;
        auto message = L"已保存 · 开关 " + formatHotkey(saved.toggle_key) + L" · 模式 " + formatHotkey(saved.mode_key);
        status.stringValue = [[NSString alloc] initWithBytes:message.data() length:message.size() * sizeof(wchar_t)
                                                    encoding:NSUTF32LittleEndianStringEncoding];
    });
    save.keyEquivalent = @"\r";
    return dialog;
}

} // namespace settings
} // namespace wordlens::platform::mac
