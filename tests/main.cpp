// Runs every core test group and reports the total. Each group is a function in its own file.
#include <cstdio>

#include "Check.h"

void runPermissionsTests();
void runGatewayTests();
void runModelTests();
void runReactionsAndEmbedsTests();

int main() {
    runPermissionsTests();
    runGatewayTests();
    runModelTests();
    runReactionsAndEmbedsTests();
    if (core_test::failures != 0) {
        std::fprintf(stderr, "core tests: %d check(s) failed\n", core_test::failures);
        return 1;
    }
    std::printf("core tests: all checks passed\n");
    return 0;
}
