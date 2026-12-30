// makemods <folder>: writes the small plugins the game's own tests are played with (tests/cases/plugins.txt). They hold nothing of the
// original but the ids of a few of its things. Written anew each time, for plugin files are never committed.
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;

namespace {

struct Mod {
    std::vector<uint8_t> out;
    size_t start = 0;
    void u32(uint32_t v) { for (int i = 0; i < 4; ++i) out.push_back(uint8_t(v >> (8 * i))); }
    void tag(const char* t) { out.insert(out.end(), t, t + 4); }
    void begin(const char* t) { start = out.size(); tag(t); u32(0); u32(0); u32(0); }
    void end() { const uint32_t n = uint32_t(out.size() - start - 16); std::memcpy(&out[start + 4], &n, 4); }
    void raw(const char* t, const std::vector<uint8_t>& b) { tag(t); u32(uint32_t(b.size())); out.insert(out.end(), b.begin(), b.end()); }
    void str(const char* t, const std::string& s, bool ends = true) { std::vector<uint8_t> b(s.begin(), s.end()); if (ends) b.push_back(0); raw(t, b); }
    void num(const char* t, std::initializer_list<uint32_t> v) { std::vector<uint8_t> b; for (uint32_t x : v) for (int i = 0; i < 4; ++i) b.push_back(uint8_t(x >> (8 * i))); raw(t, b); }
    static uint32_t bits(float f) { uint32_t v; std::memcpy(&v, &f, 4); return v; }
    void at(float x, float y, float z) { num("DATA", {bits(x), bits(y), bits(z), 0, 0, 0}); }

    Mod(const char* about, const std::vector<std::string>& masters) {
        begin("TES3");
        std::vector<uint8_t> h(300, 0);
        const float ver = 1.3f;
        std::memcpy(&h[0], &ver, 4);
        std::memcpy(&h[8], "Ashlands", 8);
        std::memcpy(&h[40], about, std::strlen(about));
        raw("HEDR", h);
        for (const std::string& m : masters) { str("MAST", m); raw("DATA", std::vector<uint8_t>(8, 0)); }
        end();
    }
    void room(const char* name) { begin("CELL"); str("NAME", name); num("DATA", {1, 0, 0}); }
    void light() { num("AMBI", {0x00808080, 0x00808080, 0x00000000, 0}); }
    void ref(uint32_t n, const char* id, float x, float y, float z) { num("FRMR", {n}); str("NAME", id); at(x, y, z); }
    void gone(uint32_t n, const char* id) { num("FRMR", {n}); str("NAME", id); num("DELE", {0}); at(0, 0, 0); }
    void line(const char* id, uint32_t type, uint32_t index, const char* actor, const char* text, const char* result) {
        begin("INFO");
        str("INAM", id); str("PNAM", ""); str("NNAM", "");
        num("DATA", {type, index, 0xffffffu});
        if (*actor) str("ONAM", actor);
        str("NAME", text, false);
        if (*result) str("BNAM", result, false);
        end();
    }
    void topic(const char* id, uint8_t type) { begin("DIAL"); str("NAME", id); raw("DATA", {type}); end(); }
    void write(const fs::path& p) const {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(out.data()), std::streamsize(out.size()));
        std::printf("%s\n", p.generic_string().c_str());
    }
};

}  // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: makemods <folder>\n");
        return 2;
    }
    const fs::path to = argv[1];
    constexpr uint32_t kOriginal = 0x01000000;  // a thing of the first master
    const char* pit = "Vivec, Arena Pit";

    Mod land("A room, a coin and an errand, for the tests.", {"Morrowind.esm"});
    land.begin("MISC");
    land.str("NAME", "ash_test_coin");
    land.str("MODL", "m\\Misc_Com_Bottle_01.NIF");
    land.str("FNAM", "Test Coin");
    land.num("MCDT", {Mod::bits(1.5f), 7, 0});
    land.end();
    land.room("Ashlands Test Room");
    land.light();
    land.ref(1, "in_v_arena_01", 14, 0, 707);
    land.ref(2, "ash_test_coin", 300, 0, -80);
    land.end();
    land.room(pit);
    land.light();
    land.num("MVRF", {kOriginal | 466185}); land.str("CNAM", "Ashlands Test Room"); land.ref(kOriginal | 466185, "snat gro-ushug", 200, 200, -80);
    land.gone(kOriginal | 466186, "vilyn rervam");
    land.ref(kOriginal | 466188, "tanusea veloth", 900, 900, -80);
    land.ref(1, "ash_test_coin", 1700, 200, -40);
    land.end();
    land.topic("ash_test_errand", 4);
    land.line("ashtest1", 4, 10, "", "Snat gro-Ushug has told me of a coin.", "");
    land.topic("test coin", 0);
    land.line("ashtest2", 0, 0, "snat gro-ushug", "There is a coin in this room. Take it.", "Journal ash_test_errand 10");
    land.write(to / "Test Land" / "00 Core" / "Test Land.esm");

    Mod more("Adds to what the first one adds.", {"Morrowind.esm", "Test Land.esm"});
    more.room(pit);
    more.light();
    more.ref(1, "misc_com_bottle_05", 1700, 100, -40);
    more.end();
    more.room("Ashlands Test Room");
    more.light();
    more.ref(1, "misc_com_bottle_06", 300, 100, -80);
    more.end();
    more.write(to / "Test More.esp");

    Mod lost("Needs what nobody has.", {"Morrowind.esm", "Test Gone.esm"});
    lost.write(to / "Test Lost.esp");
    return 0;
}
