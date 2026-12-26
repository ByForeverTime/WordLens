#include "test_util.hpp"

void test_state_machine();
void test_dictionary();
void test_translator();
void test_wordbook();

int main() {
    test_state_machine();
    test_dictionary();
    test_translator();
    test_wordbook();

    std::cout << "[wordlens] checks=" << wordlens::test::checks
              << ", failures=" << wordlens::test::failures << "\n";
    return wordlens::test::failures == 0 ? 0 : 1;
}
