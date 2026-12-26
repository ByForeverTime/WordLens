#include "test_util.hpp"

void test_state_machine();
void test_dictionary();
void test_translator();

int main() {
    test_state_machine();
    test_dictionary();
    test_translator();

    std::cout << "[cijing] checks=" << cijing::test::checks
              << ", failures=" << cijing::test::failures << "\n";
    return cijing::test::failures == 0 ? 0 : 1;
}
