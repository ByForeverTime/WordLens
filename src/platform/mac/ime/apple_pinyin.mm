#include "provider.hpp"
#include "log/log.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <chrono>
#include <set>

namespace wordlens::platform::mac {
namespace {
using Clock = std::chrono::steady_clock;

id attribute(AXUIElementRef node, CFStringRef key, CandidateRead& result, AXError* status = nullptr) {
    CFTypeRef value = nullptr;
    AXError error = AXUIElementCopyAttributeValue(node, key, &value);
    if (status) *status = error;
    if (error != kAXErrorSuccess && error != kAXErrorAttributeUnsupported && error != kAXErrorNoValue)
        result.error = error;
    return CFBridgingRelease(value);
}

NSString* describe(AXError status, NSArray* values) {
    NSString* kind = @"error";
    switch (status) {
        case kAXErrorSuccess: kind = values.count ? @"ok" : @"empty"; break;
        case kAXErrorAttributeUnsupported: kind = @"unsupported"; break;
        case kAXErrorNoValue: kind = @"noValue"; break;
        case kAXErrorCannotComplete: kind = @"cannotComplete"; break;
        case kAXErrorAPIDisabled: kind = @"disabled"; break;
        default: break;
    }
    return [NSString stringWithFormat:@"%d/%@/%lu", int(status), kind, (unsigned long)values.count];
}

// 只记录服务标识与属性名，不输出属性值。诊断查询放到正常候选扫描之后。
void reportHost(pid_t pid, NSArray* visible, NSString* roots) {
    NSRunningApplication* service = [NSRunningApplication runningApplicationWithProcessIdentifier:pid];
    NSUInteger count = 0;
    for (NSDictionary* window in visible)
        if ([window[(id)kCGWindowOwnerPID] intValue] == pid) ++count;
    AXUIElementRef app = AXUIElementCreateApplication(pid);
    AXUIElementSetMessagingTimeout(app, 0.08f);
    CFArrayRef raw = nullptr;
    AXError status = AXUIElementCopyAttributeNames(app, &raw);
    NSArray* names = CFBridgingRelease(raw);
    CFRelease(app);
    NSString* line = [NSString stringWithFormat:
        @"[apple.host] pid=%d name=%@ bundle=%@ visible=%ld %@ AXNames=%@ attrs=[%@]",
        pid, service.localizedName ?: @"-", service.bundleIdentifier ?: @"-", visible ? (long)count : -1L,
        roots ?: @"scan=skipped", describe(status, names),
        [[names sortedArrayUsingSelector:@selector(compare:)] componentsJoinedByString:@","] ?: @""];
    NSData* bytes = [line dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    if (!bytes.length) return;
    std::wstring message(bytes.length / sizeof(wchar_t), 0);
    [bytes getBytes:message.data() length:bytes.length];
    base::Logger::instance().log(base::LogLevel::Info, message);
}

struct Scan {
    CandidateRead& result;
    Clock::time_point end = Clock::now() + std::chrono::milliseconds(250);
    bool done() {
        if (result.nodes >= 160 || Clock::now() >= end) result.truncated = true;
        return result.truncated;
    }

    void visit(AXUIElementRef node, int depth, std::vector<ime::TextNode>& items) {
        if (done() || depth > 10) return;
        ++result.nodes;
        NSString* role = attribute(node, kAXRoleAttribute, result);
        if (!role || [role hasPrefix:@"AXMenu"] || [role isEqual:@"AXTextArea"] || [role isEqual:@"AXTextField"] ||
            [role isEqual:@"AXWebArea"] || [role isEqual:@"AXButton"] ||
            [attribute(node, kAXSubroleAttribute, result) isEqual:@"AXSecureTextField"] ||
            [attribute(node, CFSTR("AXHidden"), result) isEqual:@YES]) return;
        NSString* identifier = attribute(node, kAXIdentifierAttribute, result);
        bool candidate = [identifier localizedCaseInsensitiveContainsString:@"candidate"] ||
                         [role localizedCaseInsensitiveContainsString:@"candidate"];
        NSArray* children = attribute(node, kAXVisibleChildrenAttribute, result);
        if (!children) children = attribute(node, kAXChildrenAttribute, result);
        if (!children.count) children = attribute(node, kAXRowsAttribute, result);
        std::vector<ime::TextNode> group;
        for (id child in children) {
            if (done()) return;
            visit((__bridge AXUIElementRef)child, depth + 1, group);
        }
        auto consider = [&](CandidateSnapshot snapshot) {
            if (snapshot.candidates.size() > result.snapshot.candidates.size()) result.snapshot = std::move(snapshot);
        };
        if (!group.empty()) consider(ime::parseApplePinyin(group, candidate));
        std::wstring leaf;
        for (auto key : {kAXValueAttribute, kAXTitleAttribute, kAXDescriptionAttribute}) {
            if (done()) return;
            id value = attribute(node, key, result);
            if ([value isKindOfClass:NSAttributedString.class]) value = [value string];
            if (![value isKindOfClass:NSString.class] || ![value length] || [value length] > 512) continue;
            NSData* bytes = [value dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
            if (!bytes.length) continue;
            std::wstring text(bytes.length / sizeof(wchar_t), 0);
            [bytes getBytes:text.data() length:bytes.length];
            consider(ime::parseApplePinyin({{text}}, false));
            if (leaf.empty()) leaf = std::move(text);
        }
        if (group.empty() && !leaf.empty()) {
            ++result.texts;
            items.push_back({std::move(leaf), [attribute(node, kAXSelectedAttribute, result) isEqual:@YES] == YES});
        } else items.insert(items.end(), group.begin(), group.end());
    }
};
} // namespace

CandidateRead readApplePinyin() {
    CandidateRead result;
    result.snapshot.ime_id = L"apple-pinyin";
    // 读取器在串行队列上执行；关闭诊断日志时不做额外的 AX 或窗口查询。
    static thread_local Clock::time_point nextReport{};
    const bool report = base::Logger::instance().enabled() && Clock::now() >= nextReport;
    if (report) nextReport = Clock::now() + std::chrono::seconds(1);
    if (IsSecureEventInputEnabled()) return result;
    if (!AXIsProcessTrusted()) {
        if (report) WL_LOG_INFO(L"[apple.host] trusted=0 scan=skipped");
        return result;
    }
    NSMutableDictionary<NSNumber*, NSString*>* details = report ? [NSMutableDictionary dictionary] : nil;
    // 直接定位输入服务，不以 CGWindowList 可见为前提，不查询前台编辑器。
    std::set<pid_t> hosts;
    for (NSString* bundle in @[@"com.apple.inputmethod.SCIM", @"com.apple.SCIM-Container",
                               @"com.apple.TextInputUI.xpc.CursorUIViewService"]) {
        for (NSRunningApplication* app in [NSRunningApplication runningApplicationsWithBundleIdentifier:bundle])
            if (!app.terminated && app.processIdentifier > 0) hosts.insert(app.processIdentifier);
    }
    result.hosts = hosts.size();
    Scan scan{result};
    for (pid_t pid : hosts) {
        if (scan.done()) break;
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        AXUIElementSetMessagingTimeout(app, 0.08f);
        AXError windowStatus{}, childStatus{};
        NSArray* windows = attribute(app, kAXWindowsAttribute, result, &windowStatus);
        NSArray* children = windows.count ? nil : attribute(app, kAXChildrenAttribute, result, &childStatus);
        NSArray* roots = windows.count ? windows : children;
        if (report) {
            details[@(pid)] = [NSString stringWithFormat:@"AXWindows=%@ AXChildren=%@",
                describe(windowStatus, windows), windows.count ? @"notNeeded" : describe(childStatus, children)];
        }
        for (id root in roots) {
            if (scan.done()) break;
            ++result.windows;
            std::vector<ime::TextNode> items;
            scan.visit((__bridge AXUIElementRef)root, 0, items);
        }
        CFRelease(app);
    }
    if (report && !hosts.empty() && !IsSecureEventInputEnabled()) {
        NSArray* visible = CFBridgingRelease(CGWindowListCopyWindowInfo(
            kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
        for (pid_t pid : hosts) reportHost(pid, visible, details[@(pid)]);
    }
    return result;
}


} // namespace wordlens::platform::mac
