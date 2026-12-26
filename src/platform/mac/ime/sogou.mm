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
    if (depth && (!children.count || [role isEqualToString:@"AXStaticText"])) {
        for (auto key : {kAXValueAttribute, kAXTitleAttribute, kAXDescriptionAttribute}) {
            auto text = textValue(attr(node, key));
            if (text.empty()) continue;
            bool selected = [attr(node, kAXSelectedAttribute) isEqual:@YES];
            nodes.push_back({std::move(text), selected});
            break;
        }
    }
    for (id child in children) {
        if (scan.expired()) break;
        collect((__bridge AXUIElementRef)child, depth + 1, scan, nodes);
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

CandidateSnapshot readSogou() {
    CandidateSnapshot best;
    best.ime_id = L"sogou";
    if (!AXIsProcessTrusted()) return best;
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
    Scan scan;
    for (const auto& [pid, bounds] : hosts) {
        if (scan.expired()) break;
        AXUIElementRef app = AXUIElementCreateApplication(pid);
        AXUIElementSetMessagingTimeout(app, 0.08f);
        NSArray* windows = attr(app, kAXWindowsAttribute);
        if (!windows.count) windows = attr(app, kAXChildrenAttribute);
        for (id obj in windows) {
            if (scan.expired()) break;
            auto window = (__bridge AXUIElementRef)obj;
            if (!intersects(window, bounds)) continue;
            std::vector<ime::TextNode> nodes;
            collect(window, 0, scan, nodes);
            auto snapshot = ime::parseSogou(nodes);
            if (snapshot.candidates.size() > best.candidates.size()) best = std::move(snapshot);
        }
        CFRelease(app);
    }
    return best;
}


} // namespace wordlens::platform::mac
