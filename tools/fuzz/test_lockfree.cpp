// Six threads take numbers from the lock-free list in fastcomm/toolkit/lockfree.h and put them back. The server's
// connections and their buffers wait in such lists, so nobody may ever get a number that somebody else has.
#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#define ASSERT(x) assert(x)
#include "../../fastcomm/toolkit/lockfree.h"

CSystemAllocator CLockFreeStackPool::CStackPoolNode::m_SystemAllocator;

namespace {

constexpr int kNumbers = 12;
CLockFreeStackEx<int> g_list;
std::atomic<bool> g_taken[kNumbers];
std::atomic<bool> g_stop{false};
std::atomic<long> g_twice{0}, g_turns{0};

void TakeAndPutBack(unsigned random) {
    while (!g_stop && g_twice == 0) {
        int mine[3], count = 0;
        for (int i = 0; i < 3; ++i) {
            int number;
            if (!g_list.pop(number)) continue;
            if (number < 0 || number >= kNumbers || g_taken[number].exchange(true)) {
                ++g_twice;
                return;
            }
            mine[count++] = number;
        }
        random = random * 1103515245 + 12345;
        for (volatile unsigned wait = 0; wait < (random >> 16) % 60; wait = wait + 1) {}
        for (int i = 0; i < count; ++i) {
            g_taken[mine[i]] = false;
            g_list.push(mine[i]);
        }
        ++g_turns;
    }
}

}  // namespace

int main() {
    for (int number = 0; number < kNumbers; ++number) g_list.push(number);

    // A damaged list can go round in circles.
    std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(60));
        std::puts("FAIL: the list is stuck");
        std::fflush(stdout);
        std::_Exit(1);
    }).detach();

    std::vector<std::thread> threads;
    for (unsigned i = 0; i < 6; ++i) threads.emplace_back(TakeAndPutBack, 12345 + i);
    std::this_thread::sleep_for(std::chrono::seconds(3));
    g_stop = true;
    for (std::thread& each : threads) each.join();
    if (g_twice != 0) {
        std::printf("FAIL: after %ld turns, two threads had the same number\n", g_turns.load());
        return 1;
    }

    int left = 0;
    for (int number; left <= kNumbers && g_list.pop(number); ++left) {
        if (number < 0 || number >= kNumbers || g_taken[number].exchange(true)) ++g_twice;
    }
    if (left != kNumbers || g_twice != 0) {
        std::printf("FAIL: %d of %d numbers are left\n", left, kNumbers);
        return 1;
    }
    std::printf("ok: %ld turns, and nobody got what somebody else had\n", g_turns.load());
    return 0;
}
