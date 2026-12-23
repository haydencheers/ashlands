#include <cstdlib>
#include <filesystem>

#include "test.h"

namespace ashtest {
std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}
int g_failures = 0;
bool g_skipped = false;

std::string dataDir() {
    // ASH_MW_DATA overrides; otherwise try the developer machine's Steam path.
    if (const char* env = std::getenv("ASH_MW_DATA")) return std::filesystem::exists(env) ? env : "";
    const char* fallback = "D:/SteamLibrary/steamapps/common/Morrowind/Data Files";
    return std::filesystem::exists(std::filesystem::path(fallback) / "Morrowind.esm") ? fallback : "";
}
}  // namespace ashtest

int main(int argc, char** argv) {
    std::string filter = argc > 1 ? argv[1] : "";
    int failedCases = 0, skipped = 0, run = 0;
    for (auto& c : ashtest::registry()) {
        if (!filter.empty() && std::string(c.name).find(filter) == std::string::npos) continue;
        int before = ashtest::g_failures;
        ashtest::g_skipped = false;
        std::printf("[ RUN  ] %s\n", c.name);
        c.fn();
        ++run;
        if (ashtest::g_failures != before) {
            ++failedCases;
            std::printf("[ FAIL ] %s\n", c.name);
        } else if (ashtest::g_skipped) {
            ++skipped;
            std::printf("[ SKIP ] %s (no game data; set ASH_MW_DATA)\n", c.name);
        } else {
            std::printf("[  OK  ] %s\n", c.name);
        }
    }
    std::printf("\n%d run, %d failed, %d skipped\n", run, failedCases, skipped);
    return failedCases ? 1 : 0;
}

namespace ashtest {
std::vector<uint8_t> readFile(const std::string& path) {
    std::vector<uint8_t> out;
    if (FILE* f = std::fopen(path.c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        long n = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (n > 0) {
            out.resize(size_t(n));
            if (std::fread(out.data(), 1, out.size(), f) != out.size()) out.clear();
        }
        std::fclose(f);
    }
    return out;
}
}  // namespace ashtest
