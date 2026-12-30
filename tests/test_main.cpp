#include "test_util.hpp"

void test_state_machine();
void test_dictionary();
void test_translator();
void test_wordbook();
void test_ui_stability();
void test_empty_read_hold();
void test_app_render_hold();
void test_app_idle_clear_setting();
void test_app_ime_session_hold();
void test_log();
void test_settings_and_wordbook_template();

int main() {
#ifdef __APPLE__
    void test_mac_ime();
    test_mac_ime();
#endif
    test_state_machine();
    test_dictionary();
    test_translator();
    test_wordbook();
    test_ui_stability();
    test_empty_read_hold();
    test_app_render_hold();
    test_app_idle_clear_setting();
    test_app_ime_session_hold();
    test_log();
    test_settings_and_wordbook_template();

    std::cout << "[wordlens] checks=" << wordlens::test::checks
              << ", failures=" << wordlens::test::failures << "\n";
    return wordlens::test::failures == 0 ? 0 : 1;
}
