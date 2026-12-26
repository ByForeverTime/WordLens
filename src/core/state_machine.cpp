#include "state_machine.hpp"

namespace wordlens {

AppController::AppController(bool sentinel_while_off, Mode initial_mode)
    : enabled_(false),
      mode_(initial_mode == Mode::Prefix ? Mode::Prefix : Mode::Ime),
      sentinel_while_off_(sentinel_while_off) {}

bool AppController::toggleEnabled() {
    enabled_ = !enabled_;
    clearSession();
    // 允许 F11 开启瞬间立即补读当前候选（输入中途开启即时生效）
    last_revision_ = 0;
    return enabled_;
}

Mode AppController::toggleMode() {
    mode_ = (mode_ == Mode::Ime) ? Mode::Prefix : Mode::Ime;
    clearSession();
    last_revision_ = 0;
    return mode_;
}

bool AppController::shouldReadCandidates() const noexcept {
    return enabled_ && mode_ == Mode::Ime;
}

bool AppController::shouldCollectLetters() const noexcept {
    return enabled_ && mode_ == Mode::Prefix;
}

bool AppController::acceptCandidateSnapshot(const CandidateSnapshot& snap) {
    if (!shouldReadCandidates()) {
        return false;
    }
    if (snap.revision <= last_revision_) {
        return false;
    }
    last_revision_ = snap.revision;
    snapshot_ = snap;
    return true;
}

void AppController::feedLetter(wchar_t ch) {
    if (!shouldCollectLetters()) {
        return;
    }
    if (ch >= L'A' && ch <= L'Z') {
        letters_.push_back(static_cast<wchar_t>(ch - L'A' + L'a'));
    } else if (ch >= L'a' && ch <= L'z') {
        letters_.push_back(ch);
    }
}

void AppController::backspace() {
    if (!shouldCollectLetters() || letters_.empty()) {
        return;
    }
    letters_.pop_back();
}

void AppController::clearLetters() {
    letters_.clear();
}

void AppController::clearSession() {
    snapshot_ = CandidateSnapshot{};
    letters_.clear();
}

} // namespace wordlens
