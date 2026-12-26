#include "provider.hpp"
#include "parser.hpp"

#import <AppKit/AppKit.h>
#import <ApplicationServices/ApplicationServices.h>
#import <Carbon/Carbon.h>

#include <atomic>

namespace wordlens::platform::mac {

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
    if (source != session->source) {
        session->source = source;
        session->publish({});
    }
    if (source != ime::Source::Sogou) {
        session->publish(source == ime::Source::ApplePinyin ? readApplePinyin() : CandidateSnapshot{});
        return;
    }
    if (session->busy) return;
    session->busy = true;
    auto state = session;
    dispatch_async(queue, ^{
        @autoreleasepool {
            auto result = readSogou();
            dispatch_async(dispatch_get_main_queue(), ^{
                state->busy = false;
                if (state->source == ime::Source::Sogou && currentSource() == ime::Source::Sogou)
                    state->publish(result);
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
        dispatch_source_set_timer(timer_, DISPATCH_TIME_NOW, 120 * NSEC_PER_MSEC, 10 * NSEC_PER_MSEC);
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
    dispatch_queue_t queue_ = dispatch_queue_create("wordlens.sogou.ax", DISPATCH_QUEUE_SERIAL);
    dispatch_source_t timer_ = nil;
};

} // namespace

std::unique_ptr<ICandidateProvider> makeProvider() { return std::make_unique<MacProvider>(); }

} // namespace wordlens::platform::mac
