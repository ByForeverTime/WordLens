#include "state_machine.hpp"

namespace wordlens {

AppController::AppController(bool sentinel_while_off, Mode initial_mode, bool initial_enabled)
    : enabled_(initial_enabled),
      mode_(static_cast<int>(initial_mode == Mode::Prefix ? Mode::Prefix : Mode::Ime)),
      sentinel_while_off_(sentinel_while_off) {}

bool AppController::toggleEnabled() {
    enabled_.store(!enabled_.load());
    clearSession();
    return enabled();
}

Mode AppController::toggleMode() {
    const Mode next = (mode() == Mode::Ime) ? Mode::Prefix : Mode::Ime;
    mode_.store(static_cast<int>(next));
    clearSession();
    return next;
}

bool AppController::shouldReadCandidates() const noexcept {
    return enabled() && mode() == Mode::Ime;
}

bool AppController::shouldCollectLetters() const noexcept {
    return enabled() && mode() == Mode::Prefix;
}

bool AppController::acceptCandidateSnapshot(const CandidateSnapshot& snap) {
    if (!shouldReadCandidates()) {
        return false;
    }
    return stabilizer_.update(snap);
}

std::wstring AppController::letters() const {
    std::lock_guard<std::mutex> lk(letters_mu_);
    return letters_;
}

bool AppController::hasLetters() const {
    std::lock_guard<std::mutex> lk(letters_mu_);
    return !letters_.empty();
}

void AppController::feedLetter(wchar_t ch) {
    if (!shouldCollectLetters()) {
        return;
    }
    std::lock_guard<std::mutex> lk(letters_mu_);
    if (ch >= L'A' && ch <= L'Z') {
        letters_.push_back(static_cast<wchar_t>(ch - L'A' + 'a'));
    } else if (ch >= L'a' && ch <= L'z') {
        letters_.push_back(ch);
    }
}

void AppController::backspace() {
    if (!shouldCollectLetters()) {
        return;
    }
    std::lock_guard<std::mutex> lk(letters_mu_);
    if (!letters_.empty()) letters_.pop_back();
}

void AppController::clearLetters() {
    std::lock_guard<std::mutex> lk(letters_mu_);
    letters_.clear();
}

void AppController::clearSession() {
    stabilizer_.reset();
    clearLetters();
}

} // namespace wordlens
