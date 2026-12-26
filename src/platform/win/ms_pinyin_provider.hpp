#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <thread>

#include <uiautomation.h>

#include "../../core/ime_adapter.hpp"
#include "../../core/ui_stability.hpp"
#include "ime_monitor.hpp"

namespace wordlens::platform::win {

// 内置微软拼音候选 Provider：后台 STA 线程手写 COM UIA 读取，零注入。
// 实现 ICandidateProvider 契约；poll() 非阻塞返回最新快照。
class MsPinyinProvider : public ICandidateProvider {
public:
    using LogFn = std::function<void(const std::wstring&)>;
    struct TimingConfig {
        std::atomic<int> active_ms{120};
        std::atomic<int> idle_ms{300};
    };
    explicit MsPinyinProvider(ImeMonitor& monitor, LogFn logger = nullptr,
                              std::shared_ptr<TimingConfig> timing = nullptr);
    ~MsPinyinProvider() override;

    ProviderInfo info() const override;
    bool init(const ProviderContext&) override { return true; }
    void start() override;
    void stop() override;
    CandidateSnapshot poll() const noexcept override;

private:
    void loop();

    ImeMonitor& monitor_;
    HANDLE stop_event_ = nullptr;   // 有信号 = 请求暂停/停止
    HANDLE resume_event_ = nullptr; // 有信号 = 请求恢复运行
    std::atomic<bool> running_{false};
    LogFn logger_;
    std::shared_ptr<TimingConfig> timing_;
    uint64_t revision_ = 0;
    uint64_t last_clear_epoch_ = 0;
    EmptyReadGate empty_gate_{4};
    mutable std::mutex mu_;
    CandidateSnapshot latest_;
    std::thread worker_;

    void log(const std::wstring& msg) const;
    void publishEmpty();
};

} // namespace wordlens::platform::win
