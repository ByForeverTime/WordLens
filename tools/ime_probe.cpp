// WordLens · 输入法候选链路验证工具（控制台，零注入，零第三方库）
// 目的：验证「用户输入 -> UIA 读到微软拼音候选 -> 翻译渲染」整条链路。
// 实现 ICandidateProvider 接口，同时用于验证插件契约。
#include <windows.h>
#include <uiautomation.h>

#include "ime_adapter.hpp"
#include "translator.hpp"
#include "wordbook.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

#ifdef WORDLENS_PROBE_DEBUG
bool g_debug = true;
#else
bool g_debug = false;
#endif

template <typename T>
class ComPtr {
public:
    ComPtr() = default;
    explicit ComPtr(T* p) : p_(p) {}
    ~ComPtr() { if (p_) p_->Release(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&& other) noexcept : p_(other.p_) { other.p_ = nullptr; }
    ComPtr& operator=(ComPtr&& other) noexcept {
        if (this != &other) {
            if (p_) p_->Release();
            p_ = other.p_;
            other.p_ = nullptr;
        }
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

double nowSeconds() {
    using namespace std::chrono;
    return duration<double>(steady_clock::now().time_since_epoch()).count();
}

void appendUtf8(std::string& out, unsigned int cp) {
    if (cp < 0x80) {
        out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
}

std::string wideToUtf8(const std::wstring& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        unsigned int cp = static_cast<unsigned int>(s[i]);
        if (sizeof(wchar_t) == 2 && cp >= 0xD800 && cp <= 0xDBFF && i + 1 < s.size()) {
            const unsigned int lo = static_cast<unsigned int>(s[++i]);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
            }
        }
        appendUtf8(out, cp);
    }
    return out;
}

std::wstring bstrToWide(BSTR b) {
    return b ? std::wstring(b, SysStringLen(b)) : std::wstring();
}

// ---------- 轻量键盘跟踪：独立线程 WH_KEYBOARD_LL，仅累积字母，不吞键 ----------
std::mutex g_key_mu;
std::wstring g_typed;
double g_last_key_time = 0.0;

LRESULT CALLBACK LowLevelKeyboardProc(int nCode, WPARAM wParam, LPARAM lParam) {
    if (nCode == HC_ACTION && (wParam == WM_KEYDOWN || wParam == WM_SYSKEYDOWN)) {
        const auto* ks = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lParam);
        const DWORD vk = ks->vkCode;
        std::lock_guard<std::mutex> lk(g_key_mu);
        if (vk >= 'A' && vk <= 'Z') {
            g_typed.push_back(static_cast<wchar_t>(vk - 'A' + 'a'));
        } else if (vk == VK_BACK) {
            if (!g_typed.empty()) g_typed.pop_back();
        } else if (vk == VK_SPACE || vk == VK_RETURN || vk == VK_ESCAPE ||
                   (vk >= '0' && vk <= '9')) {
            g_typed.clear();
        }
        g_last_key_time = nowSeconds();
    }
    return CallNextHookEx(nullptr, nCode, wParam, lParam);
}

void startKeyboardTracker() {
    std::thread([] {
        HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, LowLevelKeyboardProc, nullptr, 0);
        if (!hook) {
            std::cerr << "[ime_probe] SetWindowsHookExW failed, err=" << GetLastError() << "\n";
            return;
        }
        MSG msg;
        while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        UnhookWindowsHookEx(hook);
    }).detach();
}

bool keyActive(double window = 2.0) {
    std::lock_guard<std::mutex> lk(g_key_mu);
    return (nowSeconds() - g_last_key_time) < window;
}

std::wstring typedText() {
    std::lock_guard<std::mutex> lk(g_key_mu);
    return g_typed;
}

void clearTyped() {
    std::lock_guard<std::mutex> lk(g_key_mu);
    g_typed.clear();
}

bool typedStale(double seconds = 1.5) {
    std::lock_guard<std::mutex> lk(g_key_mu);
    return !g_typed.empty() && (nowSeconds() - g_last_key_time) > seconds;
}

// ---------- UIA 读取微软拼音候选（手写 COM，零第三方库） ----------
bool getChildren(IUIAutomation* uia, IUIAutomationElement* node,
                 IUIAutomationElementArray** out) {
    ComPtr<IUIAutomationCondition> cond;
    if (FAILED(uia->CreateTrueCondition(cond.put())) || !cond) return false;
    return SUCCEEDED(node->FindAll(TreeScope_Children, cond.get(), out));
}

bool isHostName(const std::wstring& n) {
    return n.find(L"Windows 输入体验") != std::wstring::npos ||
           n.find(L"Windows Input Experience") != std::wstring::npos;
}

bool isCandidateContainer(CONTROLTYPEID ct, const std::wstring& name,
                          const std::wstring& id) {
    if (id.compare(0, 4, L"IME_") == 0 ||
        id.find(L"Candidate") != std::wstring::npos) return true;
    if (name.find(L"候选项") != std::wstring::npos ||
        name.find(L"Candidate") != std::wstring::npos) {
        if (ct == UIA_ListControlTypeId || ct == UIA_MenuControlTypeId || ct == 50033) return true;
    }
    return false;
}

// 使用输出参数 + 原始指针转移，避免 ComPtr 拷贝
bool findPanelRaw(IUIAutomation* uia, IUIAutomationElement* node, int depth,
                  IUIAutomationElement** out) {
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
        const std::wstring n = bstrToWide(name);
        const std::wstring aid = bstrToWide(id);
        if (name) SysFreeString(name);
        if (id) SysFreeString(id);
        if (isCandidateContainer(ct, n, aid)) {
            *out = child.detach(); // 转移所有权，不 Release
            return true;
        }
        if (findPanelRaw(uia, child.get(), depth + 1, out)) return true;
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

bool readMspyCandidates(IUIAutomation* uia, std::vector<std::wstring>& out) {
    out.clear();
    ComPtr<IUIAutomationElement> root;
    if (FAILED(uia->GetRootElement(root.put())) || !root) return false;

    // 与 dump 一致：从 root 无条件递归查找候选容器，避免依赖宿主所在层级
    // （实测「Windows 输入体验」可能位于 root 的孙节点而非直接子节点）
    IUIAutomationElement* panel_raw = nullptr;
    findPanelRaw(uia, root.get(), 0, &panel_raw);
    if (!panel_raw) return false;
    ComPtr<IUIAutomationElement> panel(panel_raw);
    collectListItems(uia, panel.get(), 0, out);
    return !out.empty();
}

void dumpNode(IUIAutomation* uia, IUIAutomationElement* node, int depth, int& printed) {
    if (!node || depth > 5 || printed >= 40) return;
    ComPtr<IUIAutomationElementArray> arr;
    if (!getChildren(uia, node, arr.put()) || !arr) return;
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
        const bool interesting =
            n.find(L"候选") != std::wstring::npos || n.find(L"Candidate") != std::wstring::npos ||
            n.find(L"输入") != std::wstring::npos || n.find(L"Input") != std::wstring::npos ||
            aid.find(L"IME_") == 0 || ct == UIA_ListItemControlTypeId || ct == 50033;
        if (interesting) {
            std::cout << "[dump] d=" << depth << " ct=" << ct
                      << " name=\"" << wideToUtf8(n) << "\""
                      << " id=\"" << wideToUtf8(aid) << "\"\n";
            ++printed;
        }
        dumpNode(uia, child.get(), depth + 1, printed);
    }
}

void dumpImeTree(IUIAutomation* uia) {
    ComPtr<IUIAutomationElement> root;
    if (FAILED(uia->GetRootElement(root.put())) || !root) return;
    int printed = 0;
    std::cout << "[dump] --- UIA nodes related to IME ---\n";
    dumpNode(uia, root.get(), 0, printed);
    if (printed == 0) std::cout << "[dump] none found\n";
    std::cout << "[dump] -------------------------------\n";
}

void printForegroundInfo() {
    HWND fg = GetForegroundWindow();
    if (!fg) return;
    wchar_t title[256] = {};
    GetWindowTextW(fg, title, 256);
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    wchar_t exe[MAX_PATH] = {};
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (h) {
        DWORD sz = MAX_PATH;
        QueryFullProcessImageNameW(h, 0, exe, &sz);
        CloseHandle(h);
    }
    std::cout << "[dump] foreground: \"" << wideToUtf8(title)
              << "\" pid=" << pid << " exe=\"" << wideToUtf8(exe) << "\"\n";
}

// ---------- 实现 ICandidateProvider 契约 ----------
class MsPinyinUiaProvider : public wordlens::ICandidateProvider {
public:
    wordlens::ProviderInfo info() const override {
        return {L"ms-pinyin", L"微软拼音（UIA 零注入）", wordlens::CAP_COMPOSITION};
    }
    bool init(const wordlens::ProviderContext&) override { return true; }

    void start() override {
        if (running_.load()) return;
        running_.store(true);
        worker_ = std::thread([this] { loop(); });
    }
    void stop() override {
        running_.store(false);
        if (worker_.joinable()) worker_.join();
    }
    wordlens::CandidateSnapshot poll() const noexcept override {
        std::lock_guard<std::mutex> lk(mu_);
        return latest_;
    }
    int lastReadMs() const noexcept { return last_read_ms_.load(); }

private:
    void loop() {
        if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return;
        ComPtr<IUIAutomation> uia;
        const HRESULT hr = CoCreateInstance(CLSID_CUIAutomation, nullptr, CLSCTX_INPROC_SERVER,
                                            IID_IUIAutomation, reinterpret_cast<void**>(uia.put()));
        if (FAILED(hr) || !uia) {
            std::cerr << "[ime_probe] CoCreateInstance(IUIAutomation) failed: " << std::hex << hr << "\n";
            CoUninitialize();
            return;
        }
        bool had_items = false;
        double last_dbg = 0.0;
        double last_dump = 0.0;
        while (running_.load()) {
            // 按键后 3 秒内持续尝试读取，覆盖候选窗出现/重建的时序；
            // 一旦读到候选，had_items 会持续跟踪直到候选窗真正关闭。
            const bool active = keyActive(3.0);
            if (active || had_items) {
                const auto t0 = std::chrono::steady_clock::now();
                std::vector<std::wstring> items;
                bool ok = false;
                for (int attempt = 0; attempt < 3 && (!ok || items.empty()); ++attempt) {
                    if (attempt > 0) {
                        std::this_thread::sleep_for(std::chrono::milliseconds(60));
                    }
                    try {
                        ok = readMspyCandidates(uia.get(), items);
                    } catch (...) {
                        ok = false;
                    }
                }
                const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                    std::chrono::steady_clock::now() - t0).count();
                last_read_ms_.store(static_cast<int>(elapsed));

                if (ok && !items.empty()) {
                    had_items = true;
                    std::lock_guard<std::mutex> lk(mu_);
                    wordlens::CandidateSnapshot s;
                    s.revision = ++revision_;
                    s.ime_id = L"ms-pinyin";
                    s.composition = typedText();
                    s.candidates = std::move(items);
                    latest_ = std::move(s);
                } else {
                    if (g_debug) {
                        const double t = nowSeconds();
                        if (t - last_dbg > 2.0) {
                            last_dbg = t;
                            std::cout << "[dbg] key received, but UIA candidate panel not found/empty; "
                                      << "check: Microsoft Pinyin active, typing in a non-admin window\n";
                        }
                        if (t - last_dump > 4.0) {
                            last_dump = t;
                            printForegroundInfo();
                            dumpImeTree(uia.get());
                        }
                    }
                    if (had_items) {
                        had_items = false;
                        clearTyped();
                    }
                    std::lock_guard<std::mutex> lk(mu_);
                    latest_ = wordlens::CandidateSnapshot{};
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(active ? 120 : 500));
            } else {
                if (typedStale(1.5)) clearTyped();
                if (g_debug) {
                    const double t = nowSeconds();
                    if (t - last_dbg > 2.0) {
                        last_dbg = t;
                        std::cout << "[dbg] no key activity (WH_KEYBOARD_LL); "
                                  << "type in another window, or run as admin for elevated apps\n";
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
        }
        CoUninitialize();
    }

    std::atomic<bool> running_{false};
    std::atomic<int> last_read_ms_{0};
    uint64_t revision_ = 0;
    mutable std::mutex mu_;
    wordlens::CandidateSnapshot latest_;
    std::thread worker_;
};

std::wstring exeDirectory() {
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    const std::wstring p(buf, n);
    const size_t slash = p.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : p.substr(0, slash);
}

// 依次尝试：exe 同级 dict/、exe 上级 dict/（适配 ./build/ime_probe.exe）、当前工作目录 dict/
std::wstring tryLoadDict(wordlens::LocalDictionary& dict) {
    std::vector<std::wstring> dirs;
    const std::wstring exe = exeDirectory();
    if (!exe.empty()) {
        dirs.push_back(exe + L"\\dict\\");
        dirs.push_back(exe + L"\\..\\dict\\");
    }
    dirs.push_back(L"dict\\");

    auto loadIfExists = [&](const std::wstring& dir, const std::wstring& name, bool is_cedict) {
        char buf[1024];
        WideCharToMultiByte(CP_UTF8, 0, (dir + name).c_str(), -1, buf, sizeof(buf), nullptr, nullptr);
        const std::filesystem::path p(buf);
        if (!std::filesystem::exists(p)) return false;
        if (is_cedict) dict.loadCcCedict(p);
        else dict.loadEcdictCsv(p);
        return true;
    };
    for (const auto& dir : dirs) {
        const bool a = loadIfExists(dir, L"cedict.txt", true);
        const bool b = loadIfExists(dir, L"ecdict.csv", false);
        if (a || b) {
            dict.buildPrefixIndex();
            return L"已加载本地词典（" + dir + L"）";
        }
    }
    return L"未找到 dict/ 下的词典，仅显示候选";
}

int runSelfTest() {
    const auto t0 = std::chrono::steady_clock::now();
    wordlens::LocalDictionary dict;
    wordlens::UserWordbook wb;
    wordlens::Translator translator(dict, &wb);
    const std::wstring status = tryLoadDict(dict);
    const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now() - t0).count();
    std::cout << "[selftest] " << wideToUtf8(status) << " (" << elapsed << "ms)\n";
    std::cout << "[selftest] 词条数: zh=" << dict.zhEntryCount()
              << " en=" << dict.enEntryCount()
              << " prefix=" << dict.prefixWordCount() << "\n";

    wordlens::CandidateSnapshot snap;
    snap.revision = 1;
    snap.ime_id = L"ms-pinyin";
    snap.composition = L"ship";
    snap.candidates = {L"视频", L"适配", L"ship", L"船舶", L"你好"};
    std::cout << "[selftest] 模式一 renderIme(composition=ship):\n";
    const auto rows = translator.renderIme(snap, 7);
    for (size_t i = 0; i < rows.size(); ++i) {
        std::cout << "  " << (i + 1) << ". " << wideToUtf8(rows[i].source_text)
                  << " -> " << wideToUtf8(rows[i].gloss)
                  << wideToUtf8(rows[i].tag) << "\n";
    }
    std::cout << "[selftest] 模式二 renderPrefix(spin):\n";
    const auto prefix_rows = translator.renderPrefix(L"spin", 7);
    for (size_t i = 0; i < prefix_rows.size(); ++i) {
        std::cout << "  " << (i + 1) << ". " << wideToUtf8(prefix_rows[i].source_text)
                  << " -> " << wideToUtf8(prefix_rows[i].gloss)
                  << wideToUtf8(prefix_rows[i].tag) << "\n";
    }
    const bool ok = dict.zhEntryCount() > 0 && dict.enEntryCount() > 0 &&
                    !rows.empty() && !prefix_rows.empty();
    std::cout << "[selftest] " << (ok ? "PASS" : "FAIL: 请检查 dict/ 下的词典文件") << "\n";
    return ok ? 0 : 1;
}

} // namespace

int main(int argc, char** argv) {
    SetConsoleOutputCP(CP_UTF8);
    bool selftest = false;
    for (int i = 1; i < argc; ++i) {
        const std::string arg(argv[i]);
        if (arg == "--debug") g_debug = true;
        else if (arg == "--selftest") selftest = true;
    }
    if (selftest) return runSelfTest();
    std::cout << "=== WordLens · 输入法候选链路验证工具 (ime_probe) ===\n";
    std::cout << "可用输入法适配器（通过 ICandidateProvider 接口接入）：\n";
    std::cout << "  [1] 微软拼音（Windows 自带，UIA 零注入，默认）\n";
    std::cout << "  [2] 其他输入法（TODO：尚未实现，可通过插件接入）\n";
    std::cout << "请选择 [1]: ";
    std::string choice;
    std::getline(std::cin, choice);
    if (choice == "2" || choice == "q") {
        std::cout << "[ime_probe] 其他输入法尚未实现，已记录为 TODO。\n";
        return 0;
    }

    wordlens::LocalDictionary dict;
    wordlens::UserWordbook wb;
    const std::wstring dict_status = tryLoadDict(dict);
    wordlens::Translator translator(dict, &wb);

    std::cout << "[ime_probe] " << wideToUtf8(dict_status)
              << "；已安装 WH_KEYBOARD_LL，并在后台线程通过 UIA 读取候选。\n";
    std::cout << "[ime_probe] 请在任意输入框用微软拼音打字，Ctrl+C 退出。\n";
    if (g_debug) {
        std::cout << "[ime_probe] debug output enabled (--debug / WORDLENS_PROBE_DEBUG)\n";
    }

    startKeyboardTracker();
    MsPinyinUiaProvider provider;
    provider.init(wordlens::ProviderContext{});
    provider.start();

    uint64_t last_rev = 0;
    while (true) {
        const auto snap = provider.poll();
        if (snap.revision != last_rev) {
            last_rev = snap.revision;
            if (snap.candidates.empty()) {
                std::cout << "[ime_probe] 候选窗已关闭\n";
            } else {
                const auto rows = translator.renderIme(snap, 7);
                std::cout << "[" << wideToUtf8(snap.composition) << "] ";
                for (size_t i = 0; i < snap.candidates.size(); ++i) {
                    if (i > 0) std::cout << " | ";
                    std::cout << (i + 1) << "." << wideToUtf8(snap.candidates[i]);
                    if (i < rows.size() && rows[i].gloss != L"—") {
                        std::cout << " -> " << wideToUtf8(rows[i].gloss);
                        if (!rows[i].tag.empty()) std::cout << wideToUtf8(rows[i].tag);
                    }
                }
                std::cout << "   (UIA " << provider.lastReadMs() << "ms, rev=" << snap.revision << ")\n";
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(80));
    }
    provider.stop();
    return 0;
}
