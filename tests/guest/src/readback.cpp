// x64 programs write and read all the time, and a read need not wait for the writes before it. Whether the translator's reads do depends on
// the instructions that it takes, and on some processors on which of those with the same order. Always built for x64.
// With an argument it prints the times, too.
#include <windows.h>
#include <cstdio>

alignas(4096) static char data[8192];
static const int kTurns = 100000;

static double now() {
    LARGE_INTEGER t, f;
    QueryPerformanceCounter(&t), QueryPerformanceFrequency(&f);
    return 1e9 * t.QuadPart / f.QuadPart;
}

// The best of many short runs, so that other work of the computer does not matter: nanoseconds for each of the four operations.
template <typename F>
static double best(F &&loop) {
    double least = 1e18;
    for (int i = 0; i < 200; ++i) {
        double start = now();
        loop();
        double t = now() - start;
        if (t < least) least = t;
    }
    return least / (4.0 * kTurns);
}

#define LOOP(body)                                                                                                           \
    [&] {                                                                                                                    \
        long long n = kTurns;                                                                                                \
        asm volatile("1:\n" body "dec %1\n jnz 1b\n" : "+r"(x), "+r"(n) : "r"(data) : "rcx", "rdx", "memory", "cc");         \
    }

int main(int argc, char **) {
    const bool old = !IsProcessorFeaturePresent(45);  // PF_ARM_V83_LRCPC: without that, every read has to wait
    long long x = 3;
    double chain = best(LOOP("imulq %0, %0\n imulq %0, %0\n imulq %0, %0\n imulq %0, %0\n"));
    double other = best(LOOP("movq %0, (%2)\n movq 512(%2), %%rcx\n movq %0, 8(%2)\n movq 520(%2), %%rdx\n"));
    double same = best(LOOP("addq $1, (%2)\n addq $1, 64(%2)\n addq $1, 128(%2)\n addq $1, 192(%2)\n"));
    printf("reading one place after writing another takes less than two multiplications: %d\n", old || other < 2 * chain);
    printf("adding to four places by turns takes less than four: %d\n", old || same < 4 * chain);
    if (argc > 1) printf("a multiplication %.2f ns, a write or a read of another place %.2f, an addition %.2f\n", chain, other, same);
    return 0;
}
