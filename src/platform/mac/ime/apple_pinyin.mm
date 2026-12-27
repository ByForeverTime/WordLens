#include "provider.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>
#include <chrono>
#include <set>

namespace wordlens::platform::mac {
namespace {
using Clock = std::chrono::steady_clock;

id attribute(AXUIElementRef node, CFStringRef key, CandidateRead& result) {
    CFTypeRef value = nullptr;
    AXError error = AXUIElementCopyAttributeValue(node, key, &value);
    if (error != kAXErrorSuccess && error != kAXErrorAttributeUnsupported && error != kAXErrorNoValue)
        result.error = error;
    return CFBridgingRelease(value);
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
    if (!AXIsProcessTrusted() || IsSecureEventInputEnabled()) return result;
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
        NSArray* roots = attribute(app, kAXWindowsAttribute, result);
        if (!roots.count) roots = attribute(app, kAXChildrenAttribute, result);
        for (id root in roots) {
            if (scan.done()) break;
            ++result.windows;
            std::vector<ime::TextNode> items;
            scan.visit((__bridge AXUIElementRef)root, 0, items);
        }
        CFRelease(app);
    }
    return result;
}


} // namespace wordlens::platform::mac
