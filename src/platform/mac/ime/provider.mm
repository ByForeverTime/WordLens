#include "provider.hpp"
#include "parser.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>

#include <atomic>
#include <algorithm>
#include <chrono>
#include "log/log.hpp"

namespace wordlens::platform::mac {
static int activeInterval = 120, idleInterval = 300;

void configureSampling(int activeMs, int idleMs) {
    activeInterval = std::clamp(activeMs, 30, 1000);
    idleInterval = std::clamp(idleMs, activeInterval, 3000);
}

// TIS 在主线程采样；AX 查询只在后台串行队列中执行。
ime::Source currentSource() {
    TISInputSourceRef source = TISCopyCurrentKeyboardInputSource();
    if (!source) return ime::Source::Unknown;
    auto property = [source](CFStringRef key) {
        NSString* value = (__bridge NSString*)TISGetInputSourceProperty(source, key);
        return value.UTF8String ?: "";
    };
    auto kind = ime::route(property(kTISPropertyBundleID), property(kTISPropertyInputSourceID));
    CFRelease(source);
    return kind;
}

namespace {
struct Session {
    using Clock = std::chrono::steady_clock;
    Clock::time_point next{}, lastGood{}, lastReport{};
    uint64_t generation = 0;
    pid_t front = 0;
    std::shared_ptr<const CandidateSnapshot> latest;
    uint64_t revision = 0;
    bool busy = false;
    ime::Source source = ime::Source::Unknown;

    void publish(CandidateSnapshot snapshot) {
        snapshot.revision = ++revision;
        std::atomic_store(&latest, std::make_shared<const CandidateSnapshot>(std::move(snapshot)));
    }
};

// 所有调度状态均归主队列；关闭/重启只切换会话，旧任务不会覆盖新快照。
void sample(const std::shared_ptr<Session>& session, dispatch_queue_t queue) {
    auto source = currentSource();
    pid_t front = NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier;
    if (source != session->source || front != session->front) {
        session->front = front;
        ++session->generation;
        session->next = session->lastGood = {};
        session->source = source;
        session->publish({});
    }
    bool apple = source == ime::Source::ApplePinyin;
    if (source == ime::Source::Unknown || (apple && IsSecureEventInputEnabled())) {
        session->lastGood = {};
        session->publish({});
        return;
    }
    if (session->busy || Session::Clock::now() < session->next) return;
    auto generation = session->generation;
    session->busy = true;
    auto state = session;
    dispatch_async(queue, ^{
        @autoreleasepool {
            auto result = apple ? readApplePinyin() : readSogou();
            dispatch_async(dispatch_get_main_queue(), ^{
                state->busy = false;
                if (generation != state->generation || currentSource() != source || (apple && IsSecureEventInputEnabled()) ||
                    front != NSWorkspace.sharedWorkspace.frontmostApplication.processIdentifier) return;
                auto now = Session::Clock::now();
                auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - state->lastGood).count();
                bool found = !result.snapshot.candidates.empty();
                if (found) state->lastGood = now;
                bool active = found || (!apple && result.hosts) || age < 1000;
                state->next = now + std::chrono::milliseconds(active ? activeInterval : idleInterval);
                if (now - state->lastReport > std::chrono::seconds(1)) {
                    state->lastReport = now;
                    if (apple) WL_LOG_INFO(L"[apple] hosts=%zu roots=%zu nodes=%zu texts=%zu candidates=%zu truncated=%d error=%d",
                        result.hosts, result.windows, result.nodes, result.texts, result.snapshot.candidates.size(),
                        int(result.truncated), result.error);
                    else WL_LOG_INFO(L"[sogou] hosts=%zu windows=%zu nodes=%zu candidates=%zu truncated=%d",
                                result.hosts, result.windows, result.nodes, result.snapshot.candidates.size(),
                                int(result.truncated));
                }
                // AX 树在候选窗重建时可能暂时为空。保留原 revision，避免重复计算空帧。
                if (!apple && !found && result.hosts && age < 750) return;
                state->publish(result.snapshot);
            });
        }
    });
}

class MacProvider final : public ICandidateProvider {
public:
    ~MacProvider() override { stop(); }
    ProviderInfo info() const override { return {L"mac-ax", L"macOS 输入法", CAP_COMPOSITION | CAP_SELECTION}; }
    bool init(const ProviderContext&) override { return true; }
    void start() override {
        if (timer_) return;
        auto state = std::make_shared<Session>();
        std::atomic_store(&session_, state);
        auto queue = queue_;
        timer_ = dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER, 0, 0, dispatch_get_main_queue());
        dispatch_source_set_timer(timer_, DISPATCH_TIME_NOW, 30 * NSEC_PER_MSEC, 5 * NSEC_PER_MSEC);
        dispatch_source_set_event_handler(timer_, ^{ sample(state, queue); });
        dispatch_resume(timer_);
    }
    void stop() override {
        if (timer_) dispatch_source_cancel(timer_);
        timer_ = nil;
        std::atomic_store(&session_, std::shared_ptr<Session>{});
    }
    CandidateSnapshot poll() const noexcept override {
        auto state = std::atomic_load(&session_);
        if (state) {
            auto snapshot = std::atomic_load(&state->latest);
            if (snapshot) return *snapshot;
        }
        return {};
    }

private:
    std::shared_ptr<Session> session_;
    dispatch_queue_t queue_ = dispatch_queue_create("wordlens.ime.ax", DISPATCH_QUEUE_SERIAL);
    dispatch_source_t timer_ = nil;
};

} // namespace

std::unique_ptr<ICandidateProvider> makeProvider() { return std::make_unique<MacProvider>(); }

} // namespace wordlens::platform::mac
