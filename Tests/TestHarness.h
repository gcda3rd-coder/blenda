// SPDX-License-Identifier: AGPL-3.0-or-later
// Blenda - Copyright (C) 2026 the Blenda authors (see AUTHORS).
// Free software under the GNU Affero General Public License v3 or later; see LICENSE.
// Blenda - minimal dependency-free test harness.
#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace lyrtest {

struct TestCase { const char* name; std::function<void()> fn; };

std::vector<TestCase>& registry();
void reportFailure(const char* file, int line, const std::string& msg);

// Real-time safety: while an AllocationGuard is alive on this thread, any heap allocation
// fails the current test.
struct AllocationGuard { AllocationGuard(); ~AllocationGuard(); };
long allocationsDuringGuard();

struct Registrar { Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); } };

} // namespace lyrtest

#define LYR_CAT2(a, b) a##b
#define LYR_CAT(a, b) LYR_CAT2(a, b)
#define TEST(name) \
    static void LYR_CAT(test_, name)(); \
    static ::lyrtest::Registrar LYR_CAT(reg_, name)(#name, &LYR_CAT(test_, name)); \
    static void LYR_CAT(test_, name)()

#define CHECK(cond) do { if (!(cond)) ::lyrtest::reportFailure(__FILE__, __LINE__, "CHECK(" #cond ")"); } while (0)

#define CHECK_NEAR(a, b, tol) do { \
    const double lyr_a = double(a), lyr_b = double(b), lyr_t = double(tol); \
    if (!(std::fabs(lyr_a - lyr_b) <= lyr_t)) { \
        char lyr_buf[256]; \
        std::snprintf(lyr_buf, sizeof lyr_buf, "CHECK_NEAR(%s, %s, %s): %.9g vs %.9g (diff %.3g)", \
                      #a, #b, #tol, lyr_a, lyr_b, std::fabs(lyr_a - lyr_b)); \
        ::lyrtest::reportFailure(__FILE__, __LINE__, lyr_buf); \
    } } while (0)

#define CHECK_MSG(cond, msg) do { if (!(cond)) ::lyrtest::reportFailure(__FILE__, __LINE__, std::string("CHECK(" #cond "): ") + (msg)); } while (0)
