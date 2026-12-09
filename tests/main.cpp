// Runs every core test group and reports the total. Each group is a function in its own file.
#include <cstdio>

#include "Check.h"

void runPermissionsTests();
void runGatewayTests();
void runGatewaySessionTests();
void runUnreadTests();
void runModelTests();
void runReactionsAndEmbedsTests();
void runMembersTests();

int main() {
    runPermissionsTests();
    runGatewayTests();
    runGatewaySessionTests();
    runUnreadTests();
    runModelTests();
    runReactionsAndEmbedsTests();
    runMembersTests();
    if (core_test::failures != 0) {
        std::fprintf(stderr, "core tests: %d check(s) failed\n", core_test::failures);
        return 1;
    }
    std::printf("core tests: all checks passed\n");
    return 0;
}
