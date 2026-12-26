#include "mac_overlay.hpp"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <cmath>

using namespace wordlens;
using namespace wordlens::platform;

namespace {

constexpr CGFloat kBar = 30, kFooter = 24, kPad = 12, kRowsTop = kBar + 4;
constexpr int kNone = -1, kDrag = -2, kSettings = -3, kHide = -4;

NSString* text(const std::wstring& s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() * sizeof(wchar_t)
                                encoding:NSUTF32LittleEndianStringEncoding] ?: @"";
}

std::wstring shortcut(HotkeyBinding binding) {
    std::wstring result;
    if (binding.ctrl) result += L"⌃";
    if (binding.alt) result += L"⌥";
    if (binding.shift) result += L"⇧";
    return result + formatHotkey(HotkeyBinding{binding.key});
}

NSColor* color(uint32_t rgb) {
    return [NSColor colorWithSRGBRed:(rgb >> 16 & 255) / 255.0 green:(rgb >> 8 & 255) / 255.0
                               blue:(rgb & 255) / 255.0 alpha:1];
}

void fill(NSRect rect, uint32_t rgb) {
    [color(rgb) setFill];
    NSRectFill(rect);
}

void label(NSString* value, NSRect rect, NSFont* font, uint32_t rgb, NSTextAlignment align = NSTextAlignmentLeft) {
    if (rect.size.width <= 0 || !value.length) return;
    NSMutableParagraphStyle* style = [NSMutableParagraphStyle new];
    style.alignment = align;
    style.lineBreakMode = NSLineBreakByTruncatingTail;
    CGFloat height = ceil(font.ascender - font.descender + font.leading);
    rect.origin.y = floor(NSMidY(rect) - height / 2);
    rect.size.height = height;
    [value drawWithRect:rect options:NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingTruncatesLastVisibleLine
             attributes:@{NSFontAttributeName: font, NSForegroundColorAttributeName: color(rgb),
                          NSParagraphStyleAttributeName: style} context:nil];
}

// 保存 AppKit 全局坐标系中的左上角，行数改变时只向下扩展。允许副屏负坐标。
NSPoint topLeft(NSWindow* window) {
    return NSMakePoint(NSMinX(window.frame), NSMaxY(window.frame));
}

NSRect frameFor(NSPoint anchor, NSSize size) {
    NSScreen* screen = NSScreen.mainScreen;
    for (NSScreen* candidate in NSScreen.screens) {
        if (NSPointInRect(NSMakePoint(anchor.x, anchor.y - 1), candidate.frame)) {
            screen = candidate;
            break;
        }
    }
    NSRect work = screen.visibleFrame;
    size.width = std::min(size.width, NSWidth(work));
    size.height = std::min(size.height, NSHeight(work));
    return NSMakeRect(std::clamp(anchor.x, NSMinX(work), NSMaxX(work) - size.width),
                      std::clamp(anchor.y - size.height, NSMinY(work), NSMaxY(work) - size.height),
                      size.width, size.height);
}

} // namespace

@interface WLOverlayPanel : NSPanel
@end

@implementation WLOverlayPanel
- (BOOL)canBecomeKeyWindow { return NO; }
- (BOOL)canBecomeMainWindow { return NO; }
@end

@interface WLOverlayCanvas : NSView {
  @public
    PanelCallbacks callbacks;
    UiSettings settings;
    Mode mode;
    bool dark;
    std::wstring composition, hint;
    std::vector<DisplayRow> rows;
  @private
    int pressed, flash;
    NSPoint dragStart, anchorStart;
}
- (void)resizeAt:(NSPoint)anchor;
- (void)resetFeedback;
@end

@implementation WLOverlayCanvas
- (BOOL)isFlipped { return YES; }
- (void)viewDidChangeEffectiveAppearance {
    [super viewDidChangeEffectiveAppearance];
    // AppRuntime 对相同内容去重；系统外观变化时无需等待下一次输入。
    dark = [[self.effectiveAppearance bestMatchFromAppearancesWithNames:
             @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua];
    self.needsDisplay = YES;
}
- (BOOL)acceptsFirstMouse:(NSEvent*)event { return YES; }
- (CGFloat)rowHeight { return settings.layout == LayoutMode::DoubleLine ? 54 : 34; }
- (NSRect)hideRect { return NSMakeRect(NSWidth(self.bounds) - kPad - 24, 0, 24, kBar); }
- (NSRect)settingsRect { return NSMakeRect(NSMinX(self.hideRect) - 46, 0, 40, kBar); }

- (void)resizeAt:(NSPoint)anchor {
    CGFloat height = kBar + kFooter + 8 + std::max<size_t>(1, rows.size()) * self.rowHeight;
    NSSize size = NSMakeSize(std::max(260, settings.panel_width), height);
    NSRect frame = frameFor(anchor, size);
    if (!NSEqualRects(frame, self.window.frame)) [self.window setFrame:frame display:NO];
    self.window.alphaValue = settings.transparent ? 220.0 / 255 : 1;
    self.needsDisplay = YES;
}

- (void)drawRect:(NSRect)dirtyRect {
    const Palette p = resolvePalette(settings.theme, dark);
    const CGFloat w = NSWidth(self.bounds), footerY = NSHeight(self.bounds) - kFooter;
    NSFont* small = [NSFont systemFontOfSize:12];
    NSFont* source = [NSFont systemFontOfSize:settings.zh_font_pt weight:NSFontWeightSemibold];
    NSFont* gloss = [NSFont systemFontOfSize:settings.zh_font_pt * settings.en_ratio];
    [NSGraphicsContext saveGraphicsState];
    [[NSBezierPath bezierPathWithRoundedRect:self.bounds xRadius:8 yRadius:8] addClip];
    fill(self.bounds, p.bg);
    fill(NSMakeRect(0, 0, w, kBar), p.bar);
    fill(NSMakeRect(0, footerY, w, kFooter), p.bar);
    [color(p.accent) setFill];
    [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(kPad, 12, 6, 6)] fill];
    NSString* title = mode == Mode::Ime ? @"模式一 · 输入中" : @"模式二 · 英文补全";
    label(title, NSMakeRect(24, 0, 110, kBar), small, p.sub);
    label(text(composition), NSMakeRect(134, 0, NSMinX(self.settingsRect) - 142, kBar), source, p.accent,
          NSTextAlignmentRight);
    label(@"设置", self.settingsRect, small, p.sub, NSTextAlignmentCenter);
    label(@"×", self.hideRect, [NSFont systemFontOfSize:18], p.sub, NSTextAlignmentCenter);

    CGFloat h = self.rowHeight;
    if (rows.empty()) {
        NSString* wait = mode == Mode::Ime ? @"等待输入法候选…" : @"等待输入英文前缀…";
        label(hint.empty() ? wait : text(hint), NSMakeRect(kPad, kRowsTop, w - 2 * kPad, h), small, p.sub);
    }
    CGFloat x = kPad + (settings.show_numbers ? 22 : 0), available = w - kPad - x;
    CGFloat column = 78;
    for (const auto& row : rows) {
        CGFloat width = [text(row.source_text) sizeWithAttributes:@{NSFontAttributeName: source}].width;
        column = std::max(column, ceil(width) + 8);
    }
    column = std::min(column, available / 2);
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        const auto& row = rows[i];
        CGFloat y = kRowsTop + i * h;
        if (i == flash || i % 2) fill(NSMakeRect(0, y, w, h), i == flash ? p.sel : p.bar);
        if (settings.show_numbers)
            label([NSString stringWithFormat:@"%d", i + 1], NSMakeRect(kPad, y, 22, h), small, p.sub);
        bool two = settings.layout == LayoutMode::DoubleLine;
        CGFloat offset = two ? 10 : column + 8;
        label(text(row.source_text), NSMakeRect(x, y, two ? available : column, two ? h / 2 : h), source, p.zh);
        label(text(row.tag + row.gloss), NSMakeRect(x + offset, two ? y + h / 2 : y, available - offset,
                                                   two ? h / 2 : h), gloss, row.tag == L"★" ? p.accent : p.en);
    }
    auto keys = shortcut(settings.toggle_key) + L" 开关 · " + shortcut(settings.mode_key) + L" 切换模式";
    label(text(keys), NSMakeRect(kPad, footerY, w - 2 * kPad - 64, kFooter), small, p.sub);
    label(@"离线词典", NSMakeRect(w - kPad - 60, footerY, 60, kFooter), small, p.sub, NSTextAlignmentRight);
    [NSGraphicsContext restoreGraphicsState];
    [color(p.border) setStroke];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 0.5, 0.5) xRadius:7.5 yRadius:7.5] stroke];
}

- (int)targetAt:(NSEvent*)event {
    NSPoint point = [self convertPoint:event.locationInWindow fromView:nil];
    if (!NSPointInRect(point, self.bounds)) return kNone;
    if (NSPointInRect(point, self.hideRect)) return kHide;
    if (NSPointInRect(point, self.settingsRect)) return kSettings;
    if (point.y < kBar) return kDrag;
    if (!settings.click_to_copy || point.y < kRowsTop) return kNone;
    int index = static_cast<int>((point.y - kRowsTop) / self.rowHeight);
    return index < static_cast<int>(rows.size()) ? index : kNone;
}

- (void)mouseDown:(NSEvent*)event {
    pressed = [self targetAt:event];
    dragStart = NSEvent.mouseLocation;
    anchorStart = topLeft(self.window);
}

- (void)mouseDragged:(NSEvent*)event {
    if (pressed != kDrag) return;
    NSPoint mouse = NSEvent.mouseLocation;
    NSPoint anchor = NSMakePoint(anchorStart.x + mouse.x - dragStart.x, anchorStart.y + mouse.y - dragStart.y);
    [self.window setFrameOrigin:frameFor(anchor, self.window.frame.size).origin];
}

- (void)clearFlash {
    flash = kNone;
    self.needsDisplay = YES;
}

- (void)resetFeedback {
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(clearFlash) object:nil];
    [self clearFlash];
    if (pressed != kDrag) pressed = kNone;
}

- (void)mouseUp:(NSEvent*)event {
    int hit = pressed;
    pressed = kNone;
    if (hit == kDrag) {
        NSPoint anchor = topLeft(self.window);
        if (callbacks.on_move) callbacks.on_move(std::lround(anchor.x), std::lround(anchor.y));
        return;
    }
    if (hit != [self targetAt:event]) return;
    if (hit == kHide && callbacks.on_hide) callbacks.on_hide();
    else if (hit == kSettings && callbacks.on_settings) callbacks.on_settings();
    else if (hit >= 0 && callbacks.on_copy_row) {
        [self resetFeedback];
        flash = hit;
        [self performSelector:@selector(clearFlash) withObject:nil afterDelay:0.4];
        callbacks.on_copy_row(hit);
    }
}
@end

namespace wordlens::platform::mac {
namespace {

class MacOverlay final : public IOverlayView {
public:
    ~MacOverlay() override {
        [canvas_ resetFeedback];
        [panel_ orderOut:nil];
        [panel_ close];
    }

    bool init(const PanelCallbacks& cb, const UiSettings& settings) override {
        panel_ = [[WLOverlayPanel alloc] initWithContentRect:NSMakeRect(0, 0, 440, 96)
                                                 styleMask:NSWindowStyleMaskBorderless | NSWindowStyleMaskNonactivatingPanel
                                                   backing:NSBackingStoreBuffered defer:NO];
        if (!panel_) return false;
        panel_.releasedWhenClosed = NO;
        panel_.opaque = NO;
        panel_.backgroundColor = NSColor.clearColor;
        panel_.hasShadow = YES;
        panel_.hidesOnDeactivate = NO;
        panel_.level = NSFloatingWindowLevel;
        panel_.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
                                    NSWindowCollectionBehaviorFullScreenAuxiliary |
                                    NSWindowCollectionBehaviorIgnoresCycle;
        canvas_ = [[WLOverlayCanvas alloc] initWithFrame:panel_.contentView.bounds];
        canvas_->callbacks = cb;
        canvas_->settings = settings;
        canvas_->mode = settings.initial_mode;
        canvas_->dark = [[NSApp.effectiveAppearance bestMatchFromAppearancesWithNames:
                          @[NSAppearanceNameAqua, NSAppearanceNameDarkAqua]] isEqualToString:NSAppearanceNameDarkAqua];
        panel_.contentView = canvas_;
        [canvas_ resetFeedback];
        setPos(settings.panel_x, settings.panel_y);
        return true;
    }

    void show() override {
        [canvas_ resizeAt:topLeft(panel_)];
        [panel_ orderFrontRegardless];
    }
    void hide() override { [panel_ orderOut:nil]; }
    bool visible() const override { return panel_.visible; }
    void setPos(int x, int y) override {
        NSPoint anchor = NSMakePoint(x, y);
        if (x == -1 && y == -1) {
            NSRect work = NSScreen.mainScreen.visibleFrame;
            anchor = NSMakePoint(NSMaxX(work) - canvas_->settings.panel_width - 16, NSMaxY(work) - 64);
        }
        [canvas_ resizeAt:anchor];
    }

    void render(const std::vector<DisplayRow>& rows, const std::wstring& composition, Mode mode,
                const UiSettings& settings, bool system_dark) override {
        [canvas_ resetFeedback];
        canvas_->settings = settings;
        canvas_->mode = mode;
        canvas_->dark = system_dark;
        canvas_->composition = composition;
        auto count = std::min<size_t>(rows.size(), std::clamp(settings.max_rows, 1, 10));
        canvas_->rows.assign(rows.begin(), rows.begin() + count);
        [canvas_ resizeAt:topLeft(panel_)];
    }

    void setHint(const std::wstring& hint) {
        if (!canvas_ || canvas_->hint == hint) return;
        canvas_->hint = hint;
        if (canvas_->rows.empty()) canvas_.needsDisplay = YES;
    }

private:
    WLOverlayPanel* panel_ = nil;
    WLOverlayCanvas* canvas_ = nil;
};

} // namespace

std::unique_ptr<IOverlayView> makeOverlay() {
    return std::make_unique<MacOverlay>();
}

void setOverlayHint(IOverlayView& view, const std::wstring& hint) {
    if (auto* overlay = dynamic_cast<MacOverlay*>(&view)) overlay->setHint(hint);
}

} // namespace wordlens::platform::mac
