#pragma once

#import <AppKit/AppKit.h>
#include "platform.hpp"

namespace wordlens::platform::mac {
namespace settings {

// 与 Windows 端共用 UiSettings；对话框编辑副本，取消时不影响运行状态。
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
    HotkeyBinding value() const {
        return {KeyCode(int(KeyCode::F1) + key.indexOfSelectedItem), ctrl.state == NSControlStateValueOn,
                option.state == NSControlStateValueOn, shift.state == NSControlStateValueOn};
    }
};

inline bool edit(UiSettings& s) {
    NSAlert* dialog = [NSAlert new];
    dialog.messageText = @"词镜 · 设置";
    [dialog addButtonWithTitle:@"保存"];
    [dialog addButtonWithTitle:@"取消"];
    [dialog addButtonWithTitle:@"恢复默认"];
    NSTabView* tabs = [[NSTabView alloc] initWithFrame:NSMakeRect(0, 0, 602, 442)];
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
    dialog.accessoryView = tabs;
    for (;;) {
        auto result = [dialog runModal];
        if (result == NSAlertThirdButtonReturn) {
            UiSettings defaults;
            defaults.panel_x = s.panel_x;
            defaults.panel_y = s.panel_y;
            s = defaults;
            return true;
        }
        if (result != NSAlertFirstButtonReturn) return false;
        if (!valid(width, 320, 700) || !valid(rows, 3, 10) || formatHotkey(toggle.value()) == formatHotkey(mode.value())) {
            dialog.informativeText = @"请检查面板数值范围，并为两个操作选择不同的快捷键。";
            [tabs selectTabViewItemAtIndex:0];
            continue;
        }
        break;
    }
    s.theme = ThemePreference(theme.indexOfSelectedItem);
    s.layout = LayoutMode(layout.indexOfSelectedItem);
    constexpr int fonts[] = {14, 15, 17};
    s.zh_font_pt = fonts[font.indexOfSelectedItem];
    s.en_ratio = ratio.titleOfSelectedItem.intValue / 100.0;
    s.show_numbers = numbers.state == NSControlStateValueOn;
    s.click_to_copy = copy.state == NSControlStateValueOn;
    s.transparent = transparent.state == NSControlStateValueOn;
    s.toggle_key = toggle.value();
    s.mode_key = mode.value();
    s.initial_mode = initial.indexOfSelectedItem ? Mode::Prefix : Mode::Ime;
    s.panel_width = width.intValue;
    s.max_rows = rows.intValue;
    return true;
}

} // namespace settings
} // namespace wordlens::platform::mac
