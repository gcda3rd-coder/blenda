// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Blenda - test runner with a global allocation tracker.
#include "TestHarness.h"

#include <atomic>
#include <cstdlib>
#include <new>

namespace {
thread_local int tGuardDepth = 0;
thread_local long tGuardAllocs = 0;
int gFailures = 0;
const char* gCurrent = "";
} // namespace

void* operator new(std::size_t n) {
    if (tGuardDepth > 0) ++tGuardAllocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void* operator new[](std::size_t n) {
    if (tGuardDepth > 0) ++tGuardAllocs;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}
void operator delete(void* p) noexcept { std::free(p); }
void operator delete[](void* p) noexcept { std::free(p); }
void operator delete(void* p, std::size_t) noexcept { std::free(p); }
void operator delete[](void* p, std::size_t) noexcept { std::free(p); }

namespace lyrtest {

std::vector<TestCase>& registry() { static std::vector<TestCase> r; return r; }

void reportFailure(const char* file, int line, const std::string& msg) {
    ++gFailures;
    std::printf("  FAIL [%s] %s:%d %s\n", gCurrent, file, line, msg.c_str());
}

AllocationGuard::AllocationGuard() { if (tGuardDepth++ == 0) tGuardAllocs = 0; }
AllocationGuard::~AllocationGuard() {
    if (--tGuardDepth == 0 && tGuardAllocs > 0) {
        const long n = tGuardAllocs;
        tGuardAllocs = 0;
        reportFailure(__FILE__, __LINE__, "heap allocation inside real-time section: " + std::to_string(n));
    }
}
long allocationsDuringGuard() { return tGuardAllocs; }

} // namespace lyrtest

int main(int argc, char** argv) {
    const char* filter = argc > 1 ? argv[1] : nullptr;
    int run = 0;
    for (auto& t : lyrtest::registry()) {
        if (filter && std::string(t.name).find(filter) == std::string::npos) continue;
        gCurrent = t.name;
        const int before = gFailures;
        t.fn();
        ++run;
        std::printf("%s %s\n", gFailures == before ? "[ ok ]" : "[FAIL]", t.name);
    }
    std::printf("\n%d tests, %d failed checks\n", run, gFailures);
    return gFailures == 0 ? 0 : 1;
}
