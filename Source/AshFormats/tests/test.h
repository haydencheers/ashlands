// Minimal self-contained test harness (no third-party downloads).
#pragma once

#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <map>
#include <functional>
#include <string>
#include <vector>

namespace ashtest {

struct Case {
    const char* name;
    std::function<void()> fn;
};
std::vector<Case>& registry();
extern int g_failures;
extern bool g_skipped;

struct Registrar {
    Registrar(const char* name, std::function<void()> fn) { registry().push_back({name, std::move(fn)}); }
};

// Path to the original "Data Files" folder, or "" if unavailable (data-driven tests then skip).
std::string dataDir();
std::vector<uint8_t> readFile(const std::string& path);

}  // namespace ashtest

#define ASH_CAT2(a, b) a##b
#define ASH_CAT(a, b) ASH_CAT2(a, b)
#define TEST(name)                                                              \
    static void name();                                                         \
    static ashtest::Registrar ASH_CAT(reg_, name)(#name, name);                 \
    static void name()

#define CHECK(cond)                                                                       \
    do {                                                                                  \
        if (!(cond)) {                                                                    \
            ++ashtest::g_failures;                                                        \
            std::printf("    FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);              \
        }                                                                                 \
    } while (0)

#define CHECK_EQ(a, b)                                                                    \
    do {                                                                                  \
        auto _a = (a);                                                                    \
        auto _b = (b);                                                                    \
        if (!(_a == _b)) {                                                                \
            ++ashtest::g_failures;                                                        \
            std::printf("    FAIL %s:%d: %s == %s (%s vs %s)\n", __FILE__, __LINE__, #a, #b, \
                        std::to_string(_a).c_str(), std::to_string(_b).c_str());          \
        }                                                                                 \
    } while (0)

#define REQUIRE_DATA()                                                     \
    do {                                                                   \
        if (ashtest::dataDir().empty()) {                                  \
            ashtest::g_skipped = true;                                     \
            return;                                                        \
        }                                                                  \
    } while (0)
