// Tests for spec/bsa.md.
#include <cstring>
#include <map>

#include "ash/bsa/BsaArchive.h"
#include "test.h"

using namespace ash::bsa;

TEST(bsa_normalize_paths) {
    CHECK(BsaArchive::normalize("Meshes/X/Foo.NIF") == "meshes\\x\\foo.nif");
}

TEST(bsa_masters_match_oracle) {
    REQUIRE_DATA();
    struct { const char* file; size_t count; } oracle[] = {
        {"Morrowind.bsa", 11090}, {"Tribunal.bsa", 1174}, {"Bloodmoon.bsa", 1545}};
    for (auto& o : oracle) {
        BsaArchive a;
        std::string err;
        CHECK(a.open(ashtest::dataDir() + "/" + o.file, err));
        CHECK_EQ(a.entries().size(), o.count);
        // Signature oracle: every file starts with the magic for its extension.
        std::map<std::string, std::pair<size_t, size_t>> byExt;  // ext -> (ok, total)
        std::vector<uint8_t> bytes;
        for (const BsaEntry& e : a.entries()) {
            std::string ext = BsaArchive::normalize(e.path.substr(e.path.find_last_of('.') + 1));
            const char* magic = ext == "nif" || ext == "kf" ? "NetImmerse File Format" : ext == "dds" ? "DDS " : nullptr;
            if (!magic) continue;
            CHECK(a.read(e, bytes, err));
            auto& s = byExt[ext];
            ++s.second;
            if (bytes.size() >= std::strlen(magic) && std::memcmp(bytes.data(), magic, std::strlen(magic)) == 0) ++s.first;
        }
        for (auto& [ext, s] : byExt) {
            std::printf("    %s .%s: %zu/%zu signatures ok\n", o.file, ext.c_str(), s.first, s.second);
            CHECK_EQ(s.first, s.second);
        }
        CHECK(a.find("MESHES/BASE_ANIM.NIF") != nullptr || std::string(o.file) != "Morrowind.bsa");
    }
}
