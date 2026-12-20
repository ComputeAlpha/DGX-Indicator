// Minimal dependency-free test harness.
#pragma once

#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace t {

struct Case {
    const char* name;
    std::function<void()> fn;
};
std::vector<Case>& registry();
extern int g_failures;

struct Registrar {
    Registrar(const char* n, std::function<void()> f) { registry().push_back({n, std::move(f)}); }
};

std::string tmpdir();  // fresh temp directory, removed at exit
void write_file(const std::string& path, const std::string& content);  // creates parents
void mkdirs(const std::string& path);
void symlink_to(const std::string& target, const std::string& link);

}  // namespace t

#define TEST(name)                                         \
    static void name();                                    \
    static ::t::Registrar reg_##name(#name, name);         \
    static void name()

#define CHECK(c)                                                                 \
    do {                                                                         \
        if (!(c)) {                                                              \
            std::fprintf(stderr, "  %s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #c); \
            ++::t::g_failures;                                                   \
        }                                                                        \
    } while (0)

#define CHECK_EQ(a, b)                                                                     \
    do {                                                                                   \
        auto _a = (a);                                                                     \
        auto _b = (b);                                                                     \
        if (!(_a == _b)) {                                                                 \
            std::fprintf(stderr, "  %s:%d: CHECK_EQ(%s, %s) failed: %s vs %s\n", __FILE__, \
                         __LINE__, #a, #b, std::to_string(_a).c_str(),                     \
                         std::to_string(_b).c_str());                                      \
            ++::t::g_failures;                                                             \
        }                                                                                  \
    } while (0)

#define CHECK_STR(a, b)                                                                   \
    do {                                                                                  \
        std::string _a = (a), _b = (b);                                                   \
        if (_a != _b) {                                                                   \
            std::fprintf(stderr, "  %s:%d: CHECK_STR failed: \"%s\" vs \"%s\"\n", __FILE__, \
                         __LINE__, _a.c_str(), _b.c_str());                               \
            ++::t::g_failures;                                                            \
        }                                                                                 \
    } while (0)

#define CHECK_NEAR(a, b, eps)                                                                   \
    do {                                                                                        \
        double _a = (a), _b = (b);                                                              \
        if (!(_a >= _b - (eps) && _a <= _b + (eps))) {                                          \
            std::fprintf(stderr, "  %s:%d: CHECK_NEAR(%s, %s) failed: %f vs %f\n", __FILE__, \
                         __LINE__, #a, #b, _a, _b);                                             \
            ++::t::g_failures;                                                                  \
        }                                                                                       \
    } while (0)
