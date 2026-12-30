#include "ms_pinyin_provider.hpp"

#include <algorithm>
#include <chrono>
#include <string>
#include <vector>

namespace wordlens::platform::win {
namespace {

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    explicit ComPtr(T* p) : p_(p) {}
    ~ComPtr() { if (p_) p_->Release(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& o) noexcept : p_(o.p_) { o.p_ = nullptr; }
    ComPtr& operator=(ComPtr&& o) noexcept {
        if (this != &o) { if (p_) p_->Release(); p_ = o.p_; o.p_ = nullptr; }
        return *this;
    }
    ComPtr& operator=(std::nullptr_t) noexcept {
        if (p_) p_->Release();
        p_ = nullptr;
        return *this;
    }
    T* get() const { return p_; }
    T** put() { return &p_; }
    T* detach() noexcept { T* p = p_; p_ = nullptr; return p; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }
private:
    T* p_ = nullptr;
};

std::wstring bstrToWide(BSTR b) {
    return b ? std::wstring(b, SysStringLen(b)) : std::wstring();
}

bool getChildren(IUIAutomation* uia, IUIAutomationElement* node,
                 IUIAutomationElementArray** out) {
    ComPtr<IUIAutomationCondition> cond;
    if (FAILED(uia->CreateTrueCondition(cond.put())) || !cond) return false;
    return SUCCEEDED(node->FindAll(TreeScope_Children, cond.get(), out));
}

// 候选窗关闭后 UIA 树里可能仍残留隐藏的 IME 容器，必须过滤掉不可见元素，
// 否则会把「已选完/已取消」误判为「仍在选词」，导致翻译永不清屏。
bool isLivePanel(IUIAutomationElement* el) {
    if (!el) return false;
    BOOL offscreen = FALSE;
    if (FAILED(el->get_CurrentIsOffscreen(&offscreen)) || offscreen) return false;
    UIA_HWND hwnd = nullptr;
    if (SUCCEEDED(el->get_CurrentNativeWindowHandle(&hwnd)) && hwnd) {
        if (!IsWindowVisible(reinterpret_cast<HWND>(hwnd))) return false;
    }
    return true;
}

bool isCandidateContainer(CONTROLTYPEID ct, const std::wstring& name,
                          const std::wstring& id, bool exact_only = false) {
    if (exact_only) return id == L"IME_Candidate_Window";
    if (id.compare(0, 4, L"IME_") == 0 ||
        id.find(L"Candidate") != std::wstring::npos) return true;
    if ((name.find(L"候选项") != std::wstring::npos ||
         name.find(L"Candidate") != std::wstring::npos) &&
        (ct == UIA_ListControlTypeId || ct == UIA_MenuControlTypeId || ct == 50033)) {
        return true;
    }
    return false;
}

bool findPanelRaw(IUIAutomation* uia, IUIAutomationElement* node, int depth,
                  IUIAutomationElement** out, bool exact_only = false) {
    if (!node || depth > 5) return false;
    ComPtr<IUIAutomationElementArray> arr;
    if (!getChildren(uia, node, arr.put()) || !arr) return false;
    int len = 0;
    arr->get_Length(&len);
    for (int i = 0; i < len; ++i) {
        ComPtr<IUIAutomationElement> child;
        if (FAILED(arr->GetElement(i, child.put())) || !child) continue;
        BSTR name = nullptr, id = nullptr;
        CONTROLTYPEID ct = 0;
        child->get_CurrentName(&name);
        child->get_CurrentAutomationId(&id);
        child->get_CurrentControlType(&ct);
        const std::wstring n = bstrToWide(name), aid = bstrToWide(id);
        if (name) SysFreeString(name);
        if (id) SysFreeString(id);
        if (!isLivePanel(child.get())) continue;
        if (isCandidateContainer(ct, n, aid, exact_only)) {
            *out = child.detach();
            return true;
        }
        if (findPanelRaw(uia, child.get(), depth + 1, out, exact_only)) return true;
    }
    return false;
}

void collectListItems(IUIAutomation* uia, IUIAutomationElement* node, int depth,
                      std::vector<std::wstring>& out) {
    if (!node || depth > 3 || out.size() >= 16) return;
    ComPtr<IUIAutomationElementArray> arr;
    if (!getChildren(uia, node, arr.put()) || !arr) return;
    int len = 0;
    arr->get_Length(&len);
    static const std::wstring kButtons[] = {
        L"上一页", L"下一页", L"表情符号和符号", L"搜索建议",
        L"Previous page", L"Next page", L"Emoji and symbols", L"Search suggestion"
    };
    for (int i = 0; i < len; ++i) {
        ComPtr<IUIAutomationElement> child;
        if (FAILED(arr->GetElement(i, child.put())) || !child) continue;
        CONTROLTYPEID ct = 0;
        child->get_CurrentControlType(&ct);
        if (ct == UIA_ListItemControlTypeId) {
            BSTR name = nullptr;
            child->get_CurrentName(&name);
            const std::wstring n = bstrToWide(name);
            if (name) SysFreeString(name);
            if (!n.empty() &&
                std::find(std::begin(kButtons), std::end(kButtons), n) == std::end(kButtons)) {
                out.push_back(n);
            }
        } else {
            collectListItems(uia, child.get(), depth + 1, out);
        }
    }
}

bool readMspyCandidates(IUIAutomation* uia, std::vector<std::wstring>& out,
                        ComPtr<IUIAutomationElement>& cached_panel) {
    out.clear();
    // 命中缓存的候选面板时只读其子树，避免每 120ms 全量遍历 UIA 根树造成卡顿
    if (cached_panel) {
        if (isLivePanel(cached_panel.get())) {
            collectListItems(uia, cached_panel.get(), 0, out);
            if (!out.empty()) return true;
        }
        cached_panel = nullptr;
    }
    ComPtr<IUIAutomationElement> root;
    if (FAILED(uia->GetRootElement(root.put())) || !root) return false;
    IUIAutomationElement* panel_raw = nullptr;
    // 优先精确匹配 IME_Candidate_Window，避免先命中 IME_Prediction_Window
    if (!findPanelRaw(uia, root.get(), 0, &panel_raw, true)) {
        findPanelRaw(uia, root.get(), 0, &panel_raw, false);
    }
    if (!panel_raw) return false;
    ComPtr<IUIAutomationElement> panel(panel_raw);
    collectListItems(uia, panel.get(), 0, out);
    if (!out.empty()) cached_panel = std::move(panel);
    return !out.empty();
}

} // namespace

MsPinyinProvider::MsPinyinProvider(ImeMonitor& monitor, LogFn logger,
                                   std::shared_ptr<TimingConfig> timing,
                                   std::shared_ptr<ImeSessionState> session)
    : monitor_(monitor), logger_(std::move(logger)),
      timing_(timing ? std::move(timing) : std::make_shared<TimingConfig>()),
      session_(session ? std::move(session) : std::make_shared<ImeSessionState>()) {
    stop_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    resume_event_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    last_clear_epoch_ = monitor_.clearEpoch();
}

void MsPinyinProvider::log(const std::wstring& msg) const {
    if (logger_) logger_(msg);
}

void MsPinyinProvider::setCandidateOpen(bool open) {
    const bool was_open = session_->candidate_open.exchange(open);
    if (was_open == open) return;
    if (open) {
        log(L"[provider] ime candidate window open (selection in progress)");
    } else {
        // 候选窗确认关闭 = 用户已选完 / 取消输入法；记录时刻让清屏延迟从此处重新计时
        session_->last_close_ms.store(GetTickCount64());
        log(L"[provider] ime candidate window closed (selection finished)");
    }
}

void MsPinyinProvider::publishEmpty() {
    std::lock_guard<std::mutex> lk(mu_);
    CandidateSnapshot s;
    s.revision = ++revision_;
    latest_ = std::move(s);
}

MsPinyinProvider::~MsPinyinProvider() {
    running_.store(false);
    if (stop_event_) SetEvent(stop_event_);
    if (resume_event_) SetEvent(resume_event_);
    // 后台线程只创建一次；退出时限时等待，超时则交由进程收尾，不阻塞热键路径
    bool joined = false;
    if (worker_.joinable() &&
        WaitForSingleObject(worker_.native_handle(), 1500) == WAIT_OBJECT_0) {
        worker_.join();
        joined = true;
    } else if (worker_.joinable()) {
        worker_.detach();
    }
    if (joined) {
        if (stop_event_) CloseHandle(stop_event_);
        if (resume_event_) CloseHandle(resume_event_);
    }
}

ProviderInfo MsPinyinProvider::info() const {
    return {L"ms-pinyin", L"微软拼音（UIA 零注入）", CAP_COMPOSITION};
}

void MsPinyinProvider::start() {
    if (running_.exchange(true)) return;
    empty_gate_.reset();
    last_clear_epoch_ = monitor_.clearEpoch();
    setCandidateOpen(false);
    publishEmpty(); // 清除上一轮残留，避免重新开启时闪出旧释义
    if (stop_event_) ResetEvent(stop_event_);
    if (resume_event_) SetEvent(resume_event_);
    if (!worker_.joinable()) worker_ = std::thread([this] { loop(); });
}

void MsPinyinProvider::stop() {
    if (!running_.exchange(false)) return;
    if (stop_event_) SetEvent(stop_event_);
    setCandidateOpen(false);
    publishEmpty();
    // 零阻塞：只切换信号，常驻后台线程立即进入暂停等待，不 join
}

CandidateSnapshot MsPinyinProvider::poll() const noexcept {
    std::lock_guard<std::mutex> lk(mu_);
    return latest_;
}

void MsPinyinProvider::loop() {
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
    ComPtr<IUIAutomation> uia;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                IID_IUIAutomation, reinterpret_cast<void**>(uia.put()))) || !uia) {
        CoUninitialize();
        return;
    }
    bool had_items = false;
    ComPtr<IUIAutomationElement> cached_panel;
    while (true) {
        if (!running_.load()) {
            if (WaitForSingleObject(resume_event_, INFINITE) != WAIT_OBJECT_0) break;
            ResetEvent(resume_event_);
            empty_gate_.reset();
            last_clear_epoch_ = monitor_.clearEpoch();
            setCandidateOpen(false);
            had_items = false;
            cached_panel = nullptr;
            continue;
        }

        const bool active = monitor_.active(3.0);
        const bool has_typed = !monitor_.typed().empty();
        const uint64_t epoch = monitor_.clearEpoch();
        const bool session_ended = epoch != last_clear_epoch_;
        last_clear_epoch_ = epoch;

        // 确定性结束：定稿键（空格/回车/Esc/数字）或退格删空组字串。
        // 立即关闭候选窗状态并清空快照，避免残留候选窗/UIA 缓存把已结束的会话
        // 误判为「仍在选词」，导致翻译永不清屏。
        if (session_ended || !has_typed) {
            if (had_items || session_->candidate_open.load()) {
                log(L"[provider] candidate session closed (session_ended=" +
                    std::wstring(session_ended ? L"1" : L"0") + L")");
                had_items = false;
                cached_panel = nullptr;
                setCandidateOpen(false);
                monitor_.clear();
                last_clear_epoch_ = monitor_.clearEpoch();
                empty_gate_.reset();
                publishEmpty();
            }
            const DWORD wait_ms = static_cast<DWORD>(std::max(30, timing_->idle_ms.load()));
            if (WaitForSingleObject(stop_event_, wait_ms) == WAIT_OBJECT_0) continue;
            continue;
        }

        if (!active && !had_items) {
            if (monitor_.stale(1.5)) monitor_.clear();
            const DWORD wait_ms = static_cast<DWORD>(std::max(30, timing_->idle_ms.load()));
            if (WaitForSingleObject(stop_event_, wait_ms) == WAIT_OBJECT_0) continue;
            continue;
        }

        std::vector<std::wstring> items;
        bool ok = false;
        for (int attempt = 0; running_.load() && attempt < 3 && (!ok || items.empty()); ++attempt) {
            if (attempt > 0 && WaitForSingleObject(stop_event_, 60) == WAIT_OBJECT_0) break;
            try { ok = readMspyCandidates(uia.get(), items, cached_panel); } catch (...) { ok = false; }
        }
        if (!running_.load()) continue;

        // UIA 读取期间用户可能已经定稿或删空，复核后再决定是否保持候选窗状态。
        const uint64_t epoch2 = monitor_.clearEpoch();
        const bool still_composing = (epoch2 == last_clear_epoch_) && !monitor_.typed().empty();
        last_clear_epoch_ = epoch2;

        if (still_composing && ok && !items.empty()) {
            if (!had_items) {
                log(L"[provider] candidates visible n=" + std::to_wstring(items.size()));
                setCandidateOpen(true);
            }
            empty_gate_.onItemsRead();
            had_items = true;
            std::lock_guard<std::mutex> lk(mu_);
            CandidateSnapshot s;
            s.revision = ++revision_;
            s.ime_id = L"ms-pinyin";
            s.composition = monitor_.typed();
            s.candidates = std::move(items);
            latest_ = std::move(s);
        } else {
            const bool confirmed = !still_composing || empty_gate_.onEmptyRead();
            if (confirmed) {
                log(L"[provider] candidate session closed (session_ended=" +
                    std::wstring(!still_composing ? L"1" : L"0") + L")");
                had_items = false;
                cached_panel = nullptr;
                setCandidateOpen(false);
                if (still_composing) monitor_.clear();
                last_clear_epoch_ = monitor_.clearEpoch();
                empty_gate_.reset();
                publishEmpty();
            } else {
                // 瞬时读空：保持上一帧快照与候选窗状态，防止候选窗重建时翻译被刷掉
                log(L"[provider] transient UIA empty (streak=" +
                    std::to_wstring(empty_gate_.streak()) + L")");
            }
        }
        const DWORD wait_ms = static_cast<DWORD>(std::max(30, active
            ? timing_->active_ms.load() : timing_->idle_ms.load()));
        if (WaitForSingleObject(stop_event_, wait_ms) == WAIT_OBJECT_0) continue;
    }
    CoUninitialize();
}

} // namespace wordlens::platform::win
