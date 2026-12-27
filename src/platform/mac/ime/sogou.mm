#include "provider.hpp"
#include "parser.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>

#include <atomic>
#include <chrono>
#include <map>

namespace wordlens::platform::mac {
namespace {

id attr(AXUIElementRef node, CFStringRef key) {
    CFTypeRef value = nullptr;
    AXUIElementCopyAttributeValue(node, key, &value);
    return CFBridgingRelease(value);
}

std::wstring textValue(id value) {
    if ([value isKindOfClass:NSAttributedString.class]) value = [value string];
    if (![value isKindOfClass:NSString.class] || [value length] > 512) return {};
    NSData* bytes = [value dataUsingEncoding:NSUTF32LittleEndianStringEncoding];
    std::wstring result(bytes.length / sizeof(wchar_t), 0);
    if (!result.empty()) [bytes getBytes:result.data() length:bytes.length];
    return result;
}

using Clock = std::chrono::steady_clock;

struct Scan {
    int remaining = 128;
    Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(180);
    bool expired() const { return remaining <= 0 || Clock::now() >= deadline; }
};

void collect(AXUIElementRef node, int depth, Scan& scan, std::vector<ime::TextNode>& nodes) {
    if (depth > 10 || scan.expired()) return;
    --scan.remaining;
    NSString* role = attr(node, kAXRoleAttribute);
    if ([role isEqualToString:@"AXTextField"] || [role isEqualToString:@"AXTextArea"] ||
        [role isEqualToString:@"AXMenuBar"] || [role isEqualToString:@"AXWebArea"]) return;
    NSArray* children = attr(node, kAXChildrenAttribute);
    size_t before = nodes.size();
    for (id child in children) {
        if (scan.expired()) break;
        collect((__bridge AXUIElementRef)child, depth + 1, scan, nodes);
    }
    // 有些版本将整行带编号的候选放在容器的 AXDescription，而叶节点只提供拼音。
    if (!scan.expired()) {
        std::wstring best;
        size_t score = 0;
        for (auto key : {kAXValueAttribute, kAXTitleAttribute, kAXDescriptionAttribute}) {
            auto text = textValue(attr(node, key));
            if (text.empty()) continue;
            size_t count = ime::parseSogou({{text}}).candidates.size();
            if (best.empty() || count > score) {
                best = std::move(text);
                score = count;
            }
        }
        if (best.empty()) return;
        if (nodes.size() != before) {
            if (!score || score <= ime::parseSogou({nodes.begin() + before, nodes.end()}).candidates.size()) return;
            nodes.resize(before);
        }
        if (depth || score) nodes.push_back({std::move(best), [attr(node, kAXSelectedAttribute) isEqual:@YES] == YES});
    }
}

bool intersects(AXUIElementRef window, const std::vector<CGRect>& bounds) {
    id position = attr(window, kAXPositionAttribute);
    id size = attr(window, kAXSizeAttribute);
    CGRect rect{};
    if (!position || !size || !AXValueGetValue((__bridge AXValueRef)position, kAXValueTypeCGPoint, &rect.origin) ||
        !AXValueGetValue((__bridge AXValueRef)size, kAXValueTypeCGSize, &rect.size)) return true;
    for (auto r : bounds) if (CGRectIntersectsRect(rect, r)) return true;
    return false;
}

} // namespace

CandidateRead readSogou() {
    CandidateRead result;
    auto& best = result.snapshot;
    best.ime_id = L"sogou";
    if (!AXIsProcessTrusted()) return result;
    NSArray* list = CFBridgingRelease(CGWindowListCopyWindowInfo(
        kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID));
    std::map<pid_t, std::vector<CGRect>> hosts;
    for (NSDictionary* window in list) {
        pid_t pid = [window[(id)kCGWindowOwnerPID] intValue];
        if (pid <= 0) continue;
        NSString* bundle = [NSRunningApplication runningApplicationWithProcessIdentifier:pid].bundleIdentifier;
        if (!ime::isSogouHost(bundle.UTF8String ?: "")) continue;
        CGRect rect;
        if (CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)window[(id)kCGWindowBounds], &rect) &&
            !CGRectIsEmpty(rect)) hosts[pid].push_back(rect);
    }
    result.hosts = hosts.size();
    for (const auto& [pid, bounds] : hosts) {
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        AXUIElementSetMessagingTimeout(app, 0.08f);
        NSArray* windows = attr(app, kAXWindowsAttribute);
        if (!windows.count) windows = attr(app, kAXChildrenAttribute);
        for (id obj in windows) {
            auto window = (__bridge AXUIElementRef)obj;
            if (!intersects(window, bounds)) continue;
            if (++result.windows > 6) { result.truncated = true; break; }
            Scan scan;
            std::vector<ime::TextNode> nodes;
            collect(window, 0, scan, nodes);
            result.nodes += nodes.size();
            if (scan.expired()) { result.truncated = true; continue; }
            auto snapshot = ime::parseSogou(nodes);
            if (snapshot.candidates.size() > best.candidates.size()) best = std::move(snapshot);
        }
        CFRelease(app);
    }
    return result;
}


} // namespace wordlens::platform::mac
