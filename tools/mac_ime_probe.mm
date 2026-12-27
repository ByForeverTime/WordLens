// WordLens · macOS 输入法候选探针（控制台，只读，零第三方库）
// TIS 识别输入源，窗口列表提供位置，AX 输出原始节点文本，不假定每个节点都是候选词。
#import <AppKit/AppKit.h>
#import <Carbon/Carbon.h>
#import <ApplicationServices/ApplicationServices.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <charconv>

namespace {

struct Options {
    int pid = 0, interval = 200;
    bool discover = false, tree = false, once = false, test = false, point = false, apple = false;
};

void usage() {
    puts("mac_ime_probe [--discover | --pid PID | --point | --apple] [--tree] [--once] [--interval 100..2000]\n"
         "  --apple     苹果拼音服务入口和插入点命中诊断，默认只显示统计；加 --tree 显示服务文本\n"
         "  --point     苹果简体拼音：鼠标悬停候选栏，比较窗口和 AX 命中，不读文字\n"
         "  默认自动跟随输入源，显示匹配进程可见窗口的 AX 文本（非最终候选解析）。\n"
         "  --discover  报告窗口新增(+)、消失(-)、位置/尺寸/层级变化(~)，不读文本\n"
         "  --pid PID   仅检查指定输入法进程（请勿指定编辑器或浏览器）\n"
         "  --tree      同时展示无文本的节点和角色\n"
         "  --once      只采样一次；--interval 设置采样间隔（毫秒）\n"
         "  --self-test 离线自测，不访问桌面");
}

bool number(const char* s, int& value) {
    auto end = s + strlen(s);
    auto r = std::from_chars(s, end, value);
    return r.ec == std::errc{} && r.ptr == end && value > 0;
}

NSString* clean(NSString* s) {
    if (![s isKindOfClass:NSString.class]) return @"";
    if (s.length > 200)
        s = [s substringWithRange:[s rangeOfComposedCharacterSequencesForRange:NSMakeRange(0, 200)]];
    return [[s componentsSeparatedByCharactersInSet:NSCharacterSet.controlCharacterSet]
        componentsJoinedByString:@" "];
}

NSString* sourceProperty(TISInputSourceRef src, CFStringRef key) {
    return src ? clean((__bridge NSString*)TISGetInputSourceProperty(src, key)) : @"";
}

id attr(AXUIElementRef el, CFStringRef key, AXError* status = nullptr) {
    CFTypeRef value = nullptr;
    AXError err = AXUIElementCopyAttributeValue(el, key, &value);
    if (status) *status = err;
    return CFBridgingRelease(value);
}

struct Scan {
    int remaining = 160;
    int texts = 0;
    bool tree;
    bool timedOut = false;
    std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(350);
};

void walk(AXUIElementRef el, int depth, Scan& scan, NSMutableString* out) {
    if (scan.remaining <= 0 || depth > 10 || scan.timedOut) return;
    if (std::chrono::steady_clock::now() > scan.deadline) {
        scan.timedOut = true;
        return;
    }
    --scan.remaining;
    NSString* role = clean(attr(el, kAXRoleAttribute));
    NSString* sub = clean(attr(el, kAXSubroleAttribute));
    if ([sub isEqualToString:@"AXSecureTextField"]) return;
    NSMutableArray* values = [NSMutableArray array];
    for (NSString* key in @[ @"AXValue", @"AXTitle", @"AXDescription" ]) {
        id v = attr(el, (__bridge CFStringRef)key);
        if ([v isKindOfClass:NSAttributedString.class]) v = [v string];
        NSString* text = clean(v);
        if (text.length && ![values containsObject:text]) [values addObject:text];
    }
    if (values.count) ++scan.texts;
    if (scan.tree || values.count) {
        NSString* indent = [@"" stringByPaddingToLength:depth * 2 withString:@" " startingAtIndex:0];
        bool selected = [attr(el, kAXSelectedAttribute) isEqual:@YES];
        [out appendFormat:@"%@%@%@%@ %@\n", indent, role, sub.length ? [@"/" stringByAppendingString:sub] : @"",
                          selected ? @" [selected]" : @"", [values componentsJoinedByString:@" | "]];
    }
    NSArray* children = attr(el, kAXChildrenAttribute);
    for (id child in children) {
        if (scan.remaining <= 0 || scan.timedOut) break;
        walk((__bridge AXUIElementRef)child, depth + 1, scan, out);
    }
}

bool visible(AXUIElementRef win, NSArray<NSValue*>* rects) {
    id pos = attr(win, kAXPositionAttribute), size = attr(win, kAXSizeAttribute);
    CGPoint p;
    CGSize s;
    if (!pos || !size || !AXValueGetValue((__bridge AXValueRef)pos, kAXValueTypeCGPoint, &p) ||
        !AXValueGetValue((__bridge AXValueRef)size, kAXValueTypeCGSize, &s))
        return true;
    for (NSValue* rect in rects)
        if (CGRectIntersectsRect(rect.rectValue, CGRectMake(p.x, p.y, s.width, s.height))) return true;
    return false;
}

void inspectWindows(int pid, NSArray<NSValue*>* rects, bool tree, NSMutableString* out) {
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, 0.1f);
    AXError err;
    NSArray* windows = attr(app, kAXWindowsAttribute, &err);
    // 部分输入法不提供 AXWindows，仅在显式查看树结构时回退到应用子节点。
    if (!windows.count && tree) {
        NSMutableArray* roots = [NSMutableArray array];
        for (id child in attr(app, kAXChildrenAttribute)) {
            NSString* role = clean(attr((__bridge AXUIElementRef)child, kAXRoleAttribute));
            if (![role isEqualToString:@"AXMenuBar"]) [roots addObject:child];
        }
        if (roots.count) [out appendString:@"  无 AXWindows，改查 AXChildren（排除菜单栏）\n"];
        windows = roots;
    }
    if (!windows.count) {
        [out appendFormat:@"  AXWindows=%lu status=%d（未取得 AX 窗口）\n",
                          (unsigned long)windows.count, err];
    } else {
        Scan scan{160, 0, tree};
        NSUInteger visited = 0;
        for (id obj in windows) {
            AXUIElementRef win = (__bridge AXUIElementRef)obj;
            if (!rects.count || visible(win, rects)) {
                ++visited;
                walk(win, 0, scan, out);
            }
            if (scan.timedOut || scan.remaining <= 0) break;
        }
        if (tree)
            [out appendFormat:@"  [AX] pid=%d roots=%lu visited=%lu nodes=%d texts=%d\n", pid,
                              (unsigned long)windows.count, (unsigned long)visited, 160 - scan.remaining, scan.texts];
        if (!visited) [out appendString:@"  AX 根节点与可见窗口坐标不相交\n"];
        else if (!scan.texts) [out appendString:@"  AX 已遍历，未取得文本属性\n"];
        if (scan.timedOut || scan.remaining <= 0) [out appendString:@"  AX 扫描已截断\n"];
    }
    CFRelease(app);
}

bool matches(NSString* bundle, NSString* source) {
    return source.length &&
           ([bundle isEqualToString:source] || [bundle hasPrefix:[source stringByAppendingString:@"."]]);
}

// 系统简体输入法的扩展、容器和光标界面服务不共享同一个包名前缀。
// 只在 SCIM 输入源下尝试这些宿主，不对其他输入源放宽 AX 扫描范围。
bool isSCIM(NSString* bundle, NSString* sourceID) {
    return matches(bundle, @"com.apple.inputmethod.SCIM") || matches(sourceID, @"com.apple.inputmethod.SCIM") ||
           [bundle isEqualToString:@"com.apple.SCIM-Container"];
}

bool isSCIMHost(NSString* bid, NSString* owner) {
    if (!bid.length)
        return [owner isEqualToString:@"CursorUIViewService"] || [owner isEqualToString:@"SCIM_Extension"];
    return [bid isEqualToString:@"com.apple.TextInputUI.xpc.CursorUIViewService"] ||
           [bid isEqualToString:@"com.apple.SCIM-Container"] || [bid isEqualToString:@"com.apple.inputmethod.SCIM"];
}

// CG 与 AX 均以主屏左上角为原点。按位置交叉检查，不假定窗口与输入源同属一个 PID。
void inspectPoint(NSArray* windows, NSMutableString* out) {
    NSPoint mouse = NSEvent.mouseLocation;
    CGPoint point = CGPointMake(mouse.x, CGRectGetHeight(CGDisplayBounds(CGMainDisplayID())) - mouse.y);
    int hits = 0;
    for (NSDictionary* w in windows) {
        CGRect r;
        NSDictionary* bounds = w[(id)kCGWindowBounds];
        if (!bounds || !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)bounds, &r) ||
            !CGRectContainsPoint(r, point)) continue;
        NSNumber* pid = w[(id)kCGWindowOwnerPID];
        NSString* bid = [NSRunningApplication runningApplicationWithProcessIdentifier:pid.intValue].bundleIdentifier;
        [out appendFormat:@"[CG] pid=%@ owner=%@ bundle=%@ layer=%@ size=%.0fx%.0f\n", pid,
            clean(w[(id)kCGWindowOwnerName]), clean(bid), w[(id)kCGWindowLayer], r.size.width, r.size.height];
        if (++hits == 5) break;
    }
    if (!hits) [out appendString:@"[CG] 鼠标下未匹配到窗口\n"];
    AXUIElementRef system = AXUIElementCreateSystemWide();
    AXUIElementSetMessagingTimeout(system, 0.15f);
    AXUIElementRef hit = nullptr;
    AXError status = AXUIElementCopyElementAtPosition(system, point.x, point.y, &hit);
    CFRelease(system);
    id current = CFBridgingRelease(hit);
    if (!current) [out appendFormat:@"[AX] hit status=%d\n", status];
    for (int depth = 0; current && depth < 6; ++depth) {
        auto node = (__bridge AXUIElementRef)current;
        pid_t pid = 0;
        AXUIElementGetPid(node, &pid);
        NSString* role = clean(attr(node, kAXRoleAttribute));
        NSString* sub = clean(attr(node, kAXSubroleAttribute));
        CFArrayRef names = nullptr;
        AXError err = AXUIElementCopyAttributeNames(node, &names);
        NSArray* attrs = CFBridgingRelease(names);
        NSMutableArray* fields = [NSMutableArray array];
        for (NSString* key in @[@"AXValue", @"AXTitle", @"AXDescription", @"AXChildren", @"AXRows", @"AXSelectedChildren"])
            if ([attrs containsObject:key]) [fields addObject:key];
        [out appendFormat:@"[AX:%d] pid=%d %@ %@ attrs=%@ status=%d\n", depth, pid, role, sub,
            [fields componentsJoinedByString:@","], err];
        if ([role isEqualToString:@"AXWindow"] || [role isEqualToString:@"AXApplication"] ||
            [sub isEqualToString:@"AXSecureTextField"]) break;
        current = attr(node, kAXParentAttribute);
    }
}

NSArray* elements(id value) {
    if (!value) return @[];
    if ([value isKindOfClass:NSArray.class]) return value;
    return CFGetTypeID((__bridge CFTypeRef)value) == AXUIElementGetTypeID() ? @[value] : @[];
}

struct AppleScan {
    NSMutableString* out;
    bool tree;
    NSMutableSet* hosts = [NSMutableSet set];
    NSMutableSet* seen = [NSMutableSet set];
    int texts = 0;
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now() + std::chrono::milliseconds(600);

    bool stop() const {
        return seen.count >= 160 || std::chrono::steady_clock::now() >= end || IsSecureEventInputEnabled();
    }

    // 即使系统服务返回了编辑器节点，也不跟随到其他进程读取文字。
    void inspect(id value, int depth = 0) {
        if (!value || depth > 8 || stop() || CFGetTypeID((__bridge CFTypeRef)value) != AXUIElementGetTypeID()) return;
        auto node = (__bridge AXUIElementRef)value;
        pid_t pid = 0;
        if (AXUIElementGetPid(node, &pid) || ![hosts containsObject:@(pid)] || [seen containsObject:value]) return;
        [seen addObject:value];
        NSString* role = clean(attr(node, kAXRoleAttribute));
        if (!role.length || [role hasPrefix:@"AXMenu"] || [role hasPrefix:@"AXText"] ||
            [role isEqual:@"AXApplication"] || [role isEqual:@"AXWebArea"] ||
            [attr(node, kAXSubroleAttribute) isEqual:@"AXSecureTextField"]) return;
        for (auto key : {kAXValueAttribute, kAXTitleAttribute, kAXDescriptionAttribute}) {
            if (stop()) return;
            id raw = attr(node, key);
            if ([raw isKindOfClass:NSAttributedString.class]) raw = [raw string];
            NSString* text = clean(raw);
            if (!text.length) continue;
            ++texts;
            if (tree) [out appendFormat:@"  [service] pid=%d %@ %@=%@\n", pid, role, (__bridge NSString*)key, text];
        }
        for (auto key : {kAXChildrenAttribute, CFSTR("AXChildrenInNavigationOrder"), kAXRowsAttribute}) {
            if (stop()) return;
            for (id child in elements(attr(node, key))) {
                if (stop()) return;
                inspect(child, depth + 1);
            }
        }
    }

    NSMutableArray* serviceFocus = [NSMutableArray array];

    void routes(NSNumber* host) {
        id owner = CFBridgingRelease(AXUIElementCreateApplication(host.intValue));
        auto app = (__bridge AXUIElementRef)owner;
        AXUIElementSetMessagingTimeout(app, 0.06f);
        for (NSString* name in @[@"AXWindows", @"AXChildren", @"AXFocusedUIElement", @"AXFocusedWindow",
                                  @"AXMainWindow", @"AXChildrenInNavigationOrder", @"AXFunctionRowTopLevelElements"]) {
            if (stop()) return;
            AXError status{};
            NSArray* entries = elements(attr(app, (__bridge CFStringRef)name, &status));
            [out appendFormat:@"[route] %@ %@ status=%d count=%lu", host, name, int(status), (unsigned long)entries.count];
            for (id item in entries) {
                if (stop()) break;
                if (CFGetTypeID((__bridge CFTypeRef)item) != AXUIElementGetTypeID()) continue;
                pid_t pid = 0;
                AXUIElementGetPid((__bridge AXUIElementRef)item, &pid);
                [out appendFormat:@" pid=%d", pid];
                if ([name isEqualToString:@"AXFocusedUIElement"]) [serviceFocus addObject:item];
            }
            [out appendString:@"\n"];
            for (id item in entries) { if (stop()) break; inspect(item); }
        }
    }

    bool locate(id focus, pid_t front, NSString* source, CGRect& r) {
        if (!focus || stop() || CFGetTypeID((__bridge CFTypeRef)focus) != AXUIElementGetTypeID()) return false;
        auto field = (__bridge AXUIElementRef)focus;
        pid_t pid = 0;
        if (AXUIElementGetPid(field, &pid) || pid != front) {
            [out appendFormat:@"[focus] %@ skipped pid=%d front=%d\n", source, pid, front];
            return false;
        }
        AXError status{};
        AXUIElementSetMessagingTimeout(field, 0.06f);
        if ([attr(field, kAXSubroleAttribute) isEqual:@"AXSecureTextField"] || stop()) {
            [out appendString:@"[caret] skipped\n"]; return false;
        }
        [out appendFormat:@"[focus] %@ role=%@ ", source, clean(attr(field, kAXRoleAttribute))];
        id selection = attr(field, kAXSelectedTextRangeAttribute, &status);
        CFRange range{};
        if (!selection || CFGetTypeID((__bridge CFTypeRef)selection) != AXValueGetTypeID() ||
            !AXValueGetValue((__bridge AXValueRef)selection, kAXValueTypeCFRange, &range) || range.location < 0) {
            [out appendFormat:@"noRange=%d\n", int(status)]; return false;
        }
        // 组合中系统可能选中整段拼音，只定位末端，不读取内容。
        range.location += range.length;
        range.length = 0;
        AXValueRef insertion = AXValueCreate(kAXValueTypeCFRange, &range);
        CFTypeRef raw = nullptr;
        status = AXUIElementCopyParameterizedAttributeValue(field, kAXBoundsForRangeParameterizedAttribute, insertion, &raw);
        CFRelease(insertion);
        id bounds = CFBridgingRelease(raw);
        if (!bounds || CFGetTypeID((__bridge CFTypeRef)bounds) != AXValueGetTypeID() ||
            !AXValueGetValue((__bridge AXValueRef)bounds, kAXValueTypeCGRect, &r) || r.size.height <= 0) {
            [out appendFormat:@"noBounds=%d\n", int(status)]; return false;
        }
        [out appendString:@"bounds=ok\n"];
        return true;
    }

    void caret() {
        NSRunningApplication* front = NSWorkspace.sharedWorkspace.frontmostApplication;
        pid_t editor = front.processIdentifier;
        [out appendFormat:@"[front] pid=%d bundle=%@\n", editor, front.bundleIdentifier ?: @"-"];
        if (editor <= 0) return;
        id system = CFBridgingRelease(AXUIElementCreateSystemWide());
        auto ax = (__bridge AXUIElementRef)system;
        AXUIElementSetMessagingTimeout(ax, 0.06f);
        AXError status{};
        CGRect r{};
        id focus = attr(ax, kAXFocusedUIElementAttribute, &status);
        if (!focus) [out appendFormat:@"[focus] system status=%d\n", int(status)];
        bool found = locate(focus, editor, @"system", r);
        if (!found && !stop()) {
            id owner = CFBridgingRelease(AXUIElementCreateApplication(editor));
            auto app = (__bridge AXUIElementRef)owner;
            AXUIElementSetMessagingTimeout(app, 0.06f);
            id direct = attr(app, kAXFocusedUIElementAttribute, &status);
            if (!direct) [out appendFormat:@"[focus] front status=%d\n", int(status)];
            found = locate(direct, editor, @"front", r);
        }
        for (id ref in serviceFocus) {
            if (found || stop()) break;
            found = locate(ref, editor, @"service", r);
        }
        if (!found || NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier != editor) {
            [out appendString:@"[caret] not sampled\n"];
            return;
        }
        [out appendFormat:@"[caret] editor=%d", editor];
        for (int dy : {16, -16, 40, -40}) {
            if (stop()) break;
            AXUIElementRef hit = nullptr;
            status = AXUIElementCopyElementAtPosition(ax, CGRectGetMinX(r) + 24,
                (dy > 0 ? CGRectGetMaxY(r) : CGRectGetMinY(r)) + dy, &hit);
            id current = CFBridgingRelease(hit);
            pid_t pid = 0;
            if (current) AXUIElementGetPid(hit, &pid);
            [out appendFormat:@" dy%d=%d@%d", dy, int(status), pid];
            for (int i = 0; current && i < 4 && !stop(); ++i) {
                auto node = (__bridge AXUIElementRef)current;
                if (AXUIElementGetPid(node, &pid) || ![hosts containsObject:@(pid)]) break;
                inspect(current);
                current = attr(node, kAXParentAttribute);
            }
        }
        [out appendString:@"\n"];
    }

    void run() {
        for (NSString* bid in @[@"com.apple.inputmethod.SCIM", @"com.apple.SCIM-Container",
                                @"com.apple.TextInputUI.xpc.CursorUIViewService"]) {
            for (NSRunningApplication* app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bid]) {
                if (app.terminated || app.processIdentifier <= 0) continue;
                [hosts addObject:@(app.processIdentifier)];
                [out appendFormat:@"[host] %@ pid=%d\n", bid, app.processIdentifier];
            }
        }
        for (NSNumber* host in [hosts.allObjects sortedArrayUsingSelector:@selector(compare:)]) routes(host);
        if (!stop()) caret();
        [out appendFormat:@"[summary] hosts=%lu nodes=%lu textFields=%d incomplete=%d\n",
            (unsigned long)hosts.count, (unsigned long)seen.count, texts, int(stop())];
    }
};

int run(Options opt) {
    if (!opt.discover && !AXIsProcessTrusted()) {
        puts(
            "未获得辅助功能权限。请在 系统设置 → 隐私与安全性 → 辅助功能 中允许启动探针的终端或系统列出的探针，然后重启终端再试。\n也可先运行 --discover，无需读取 AX 文本。");
        return 2;
    }
    if (opt.apple) puts(opt.tree ? "仅用测试词，--tree 输出苹果服务文本。" : "苹果拼音入口与插入点诊断，不输出正文或候选文字。");
    else if (opt.point) puts("切到苹果简体拼音，输入 shipin，悬停在候选字上，保持鼠标不动按 Esc。仅输出命中窗口和节点结构，不读取文本。");
    else puts(
        opt.discover
            ? "仅观察窗口元数据。请切到编辑器后反复输入 shipin 并按 Esc，寻找同步出现/消失的 PID。"
            : "只读 AX 诊断：可能显示输入法窗口内的其他文字。请仅使用测试文本，切换到编辑器输入 shipin，翻页后按 Esc。");
    puts("仅输出变化，Ctrl+C 停止。坐标单位为点；ms 为本轮扫描耗时。 ");
    NSDictionary* previous = nil;
    NSString* last = nil;
    const auto started = std::chrono::steady_clock::now();
    auto lastOutput = started;
    do {
        @autoreleasepool {
            auto start = std::chrono::steady_clock::now();
            TISInputSourceRef src = TISCopyCurrentKeyboardInputSource();
            NSString* bundle = sourceProperty(src, kTISPropertyBundleID);
            NSString* sourceID = sourceProperty(src, kTISPropertyInputSourceID);
            bool scim = isSCIM(bundle, sourceID);
            NSMutableString* out = [NSMutableString
                stringWithFormat:@"[IME] %@ id=%@ bundle=%@\n", sourceProperty(src, kTISPropertyLocalizedName),
                                 sourceID, bundle];
            if (src) CFRelease(src);
            if (opt.point || opt.apple) {
                if (!scim) {
                    [out appendString:@"[等待] 当前不是苹果简体拼音\n"];
                } else if (IsSecureEventInputEnabled()) {
                    [out appendString:@"[暂停] secureInput=1，系统安全输入开启，本轮未查询窗口或 AX\n"];
                } else {
                    if (opt.apple) {
                        AppleScan{out, opt.tree}.run();
                    } else {
                        [out appendString:@"[采样] secureInput=0\n"];
                        NSArray* list = CFBridgingRelease(CGWindowListCopyWindowInfo(
                            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
                        if (!list) return 3;
                        inspectPoint(list, out);
                    }
                }
                if (opt.apple && start - lastOutput >= std::chrono::seconds(1) && [last isEqualToString:out]) {
                    printf("[+%.1fs] unchanged\n", std::chrono::duration<double>(start - started).count());
                    fflush(stdout);
                    lastOutput = start;
                } else if (![last isEqualToString:out]) {
                    if (opt.apple) printf("[+%.1fs] ", std::chrono::duration<double>(start - started).count());
                    puts(out.UTF8String);
                    fflush(stdout);
                    last = out;
                    lastOutput = start;
                }
                if (!opt.once)
                    [NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:opt.interval / 1000.0]];
                continue;
            }
            if (scim && opt.tree && !opt.pid) [out appendString:@"[SCIM] 同时匹配扩展、容器和 CursorUIViewService\n"];
            NSArray* list = CFBridgingRelease(CGWindowListCopyWindowInfo(
                kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
            if (!list) {
                puts("无法读取窗口列表，请在已登录的图形桌面中运行。");
                return 3;
            }
            NSMutableDictionary* current = [NSMutableDictionary dictionary];
            NSMutableDictionary<NSNumber*, NSMutableArray<NSValue*>*>* targets = [NSMutableDictionary dictionary];
            for (NSDictionary* w in list) {
                NSNumber *pid = w[(id)kCGWindowOwnerPID], *wid = w[(id)kCGWindowNumber];
                CGRect r;
                if (!pid || !wid ||
                    !CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)w[(id)kCGWindowBounds],
                                                            &r) ||
                    CGRectIsEmpty(r))
                    continue;
                if (opt.pid && pid.intValue != opt.pid) continue;
                NSString* owner = clean(w[(id)kCGWindowOwnerName]);
                NSString* bid =
                    [NSRunningApplication runningApplicationWithProcessIdentifier:pid.intValue].bundleIdentifier;
                if (!opt.discover && !opt.pid && !matches(bid, bundle) &&
                    !(sourceID.length && [bid isEqualToString:sourceID]) && !(scim && isSCIMHost(bid, owner)))
                    continue;
                NSString* line = [NSString stringWithFormat:@"pid=%@ %@ (%@) window=%@ layer=%@ rect=%.0f,%.0f %.0fx%.0f",
                                                            pid, owner, bid ?: @"-", wid, w[(id)kCGWindowLayer],
                                                            r.origin.x, r.origin.y, r.size.width, r.size.height];
                if (opt.discover) {
                    current[wid] = line;
                    if (previous && !previous[wid]) printf("+ %s\n", line.UTF8String);
                    else if (previous && ![previous[wid] isEqualToString:line]) printf("~ %s\n", line.UTF8String);
                } else {
                    [out appendFormat:@"%@\n", line];
                    if (!targets[pid]) targets[pid] = [NSMutableArray array];
                    [targets[pid] addObject:[NSValue valueWithRect:r]];
                }
            }
            if (opt.discover) {
                for (NSNumber* wid in previous)
                    if (!current[wid]) printf("- %s\n", [previous[wid] UTF8String]);
                previous = current;
            } else {
                // 窗口可能由客户端托管；仅在树诊断中直接查询已知的系统输入服务。
                if (scim && opt.tree && !opt.pid && !targets.count) {
                    for (NSString* bid in @[@"com.apple.inputmethod.SCIM", @"com.apple.TextInputUI.xpc.CursorUIViewService"]) {
                        for (NSRunningApplication* app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bid]) {
                            if (app.terminated || app.processIdentifier <= 0) continue;
                            NSNumber* pid = @(app.processIdentifier);
                            targets[pid] = [NSMutableArray array];
                            [out appendFormat:@"[SCIM] 无匹配可见窗口，直接查询 AX pid=%@ %@\n", pid, bid];
                        }
                    }
                }
                if (!targets.count)
                    [out appendString:@"[等待] 未找到窗口或可直接查询的进程，请用 --discover 观察窗口变化。\n"];
                for (NSNumber* pid in targets) {
                    if (opt.tree) [out appendFormat:@"[AX] pid=%@\n", pid];
                    inspectWindows(pid.intValue, targets[pid], opt.tree, out);
                }
            }
            if (![last isEqualToString:out]) {
                auto ms =
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
                printf("\n%s[scan %.1f ms]\n", out.UTF8String, ms);
                last = out;
            }
            fflush(stdout);
            if (!opt.once)
                [NSRunLoop.currentRunLoop
                    runUntilDate:[NSDate dateWithTimeIntervalSinceNow:opt.interval / 1000.0]];
        }
    } while (!opt.once);
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    @autoreleasepool {
        Options opt;
        for (int i = 1; i < argc; ++i) {
            const char* arg = argv[i];
            if (!strcmp(arg, "--help")) {
                usage();
                return 0;
            }
            if (!strcmp(arg, "--apple"))
                opt.apple = true;
            else if (!strcmp(arg, "--point"))
                opt.point = true;
            else if (!strcmp(arg, "--discover"))
                opt.discover = true;
            else if (!strcmp(arg, "--tree"))
                opt.tree = true;
            else if (!strcmp(arg, "--once"))
                opt.once = true;
            else if (!strcmp(arg, "--self-test"))
                opt.test = true;
            else if (!strcmp(arg, "--pid") && i + 1 < argc && number(argv[++i], opt.pid))
                continue;
            else if (!strcmp(arg, "--interval") && i + 1 < argc && number(argv[++i], opt.interval))
                continue;
            else {
                usage();
                return 1;
            }
        }
        if (opt.interval < 100 || opt.interval > 2000 || (opt.discover && (opt.pid || opt.tree || opt.once)) ||
            (opt.point && (opt.tree || opt.discover || opt.pid)) ||
            (opt.apple && (opt.pid || opt.point || opt.discover))) {
            usage();
            return 1;
        }
        if (opt.test) {
            if (elements(nil).count || elements(@"not a node").count || elements(@[@1, @2]).count != 2) return 4;
            int n;
            if (!isSCIM(@"", @"com.apple.inputmethod.SCIM.ITABC") || !isSCIM(@"com.apple.SCIM-Container", @"") ||
                isSCIM(@"ime.demo", @"ime.demo.pinyin") || isSCIM(@"com.apple.inputmethod.SCIM2", @"") ||
                !isSCIMHost(@"com.apple.TextInputUI.xpc.CursorUIViewService", @"") ||
                !isSCIMHost(nil, @"CursorUIViewService") || isSCIMHost(@"ime.other", @"CursorUIViewService"))
                return 4;
            if (!matches(@"ime.demo", @"ime.demo") || !matches(@"ime.demo.panel", @"ime.demo") ||
                matches(@"ime.demo2", @"ime.demo") || matches(@"app", @"") ||
                ![clean(@"视频\n食品") isEqualToString:@"视频 食品"] || number("12a", n) || !number("123", n) ||
                n != 123)
                return 4;
            puts("PASS: SCIM hosts, bundle matching, text sanitization, numeric arguments");
            return 0;
        }
        return run(opt);
    }
}
