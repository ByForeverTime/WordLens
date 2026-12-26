#pragma once

#include <cstdint>
#include <string>

#include "types.hpp"

namespace wordlens {

enum ProviderCap : uint32_t {
    CAP_NONE         = 0,
    CAP_COMPOSITION  = 1u << 0,
    CAP_SELECTION    = 1u << 1,
    CAP_RECT         = 1u << 2,
    CAP_EVENT_DRIVEN = 1u << 3,
};

struct ProviderInfo {
    std::wstring id;
    std::wstring display_name;
    uint32_t capabilities = CAP_NONE;
};

struct ProviderContext {
    uint32_t api_version = 1;
    std::wstring config_dir;
    // 宿主提供的日志与通知回调由 Win32 应用层在以后填充；核心层保持可移植
};

// 输入法适配接口：宿主只认快照，不关心候选内容具体如何获取。
// 具体输入法（微软拼音 UIA、第三方插件、未来的 OCR 兜底）均实现此接口。
class ICandidateProvider {
public:
    virtual ~ICandidateProvider() = default;
    virtual ProviderInfo info() const = 0;
    virtual bool init(const ProviderContext& ctx) = 0;
    virtual void start() = 0;
    virtual void stop() = 0;

    // 硬契约：非阻塞（微秒级），只原子返回最新快照；重活在 provider 后台线程完成
    virtual CandidateSnapshot poll() const noexcept = 0;
};

} // namespace wordlens
