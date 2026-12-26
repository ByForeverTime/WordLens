#pragma once

#include <atomic>
#include <mutex>
#include <thread>

#include <uiautomation.h>

#include "../../core/ime_adapter.hpp"
#include "ime_monitor.hpp"

namespace wordlens::platform::win {

// 内置微软拼音候选 Provider：后台 STA 线程手写 COM UIA 读取，零注入。
// 实现 ICandidateProvider 契约；poll() 非阻塞返回最新快照。
class MsPinyinProvider : public ICandidateProvider {
public:
    explicit MsPinyinProvider(ImeMonitor& monitor);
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
    uint64_t revision_ = 0;
    mutable std::mutex mu_;
    CandidateSnapshot latest_;
    std::thread worker_;
};

} // namespace wordlens::platform::win
