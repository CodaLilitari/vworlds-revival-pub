// Internal VWorlds worker lifetime regression. See the repository license.
#include <cstdio>

extern "C" __declspec(dllimport) int RunCommLifetimeProbe();

int main() {
    const int failures = RunCommLifetimeProbe();
    std::printf("Worker lifetime failures: %d\n", failures);
    return failures == 0 ? 0 : 1;
}
