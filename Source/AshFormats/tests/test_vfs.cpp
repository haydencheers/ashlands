// Tests for spec/vfs.md.
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <string>

#include "ash/vfs/FileSystem.h"
#include "ash/vfs/Ownership.h"
#include "ash/vfs/Sha256.h"
#include "test.h"

using namespace ash::vfs;
namespace fs = std::filesystem;

namespace {

void writeFile(const fs::path& p, const std::string& text) {
    fs::create_directories(p.parent_path());
    std::FILE* f = std::fopen(p.string().c_str(), "wb");
    if (!f) return;
    std::fwrite(text.data(), 1, text.size(), f);
    std::fclose(f);
}

std::string readText(const FileSystem& vfs, const char* path, bool originalOnly = false) {
    std::vector<uint8_t> bytes;
    std::string err;
    if (!vfs.read(path, bytes, err, originalOnly)) return "<" + err + ">";
    return std::string(bytes.begin(), bytes.end());
}

fs::path scratchDir(const char* name) {
    fs::path p = fs::temp_directory_path() / "ash_vfs_tests" / name;
    std::error_code ec;
    fs::remove_all(p, ec);
    fs::create_directories(p);
    return p;
}

}  // namespace

// FIPS 180-4 / NIST test vectors.
TEST(vfs_sha256_vectors) {
    CHECK(Sha256::ofString("") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(Sha256::ofString("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(Sha256::ofString("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") ==
          "248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1");
    // One million 'a', fed in uneven pieces to exercise the block buffer.
    Sha256 h;
    const std::string chunk(997, 'a');
    size_t left = 1000000;
    while (left) {
        const size_t n = left < chunk.size() ? left : chunk.size();
        h.update(chunk.data(), n);
        left -= n;
    }
    CHECK(h.finishHex() == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
}

TEST(vfs_normalize_paths) {
    CHECK(FileSystem::normalize("Meshes\\\\X\\EX_Common_House_01.NIF") == "meshes/x/ex_common_house_01.nif");
    CHECK(FileSystem::normalize("/Sound//Fx/FOOT/walkl_br.wav") == "sound/fx/foot/walkl_br.wav");
    CHECK(FileSystem::normalize("./textures/tx_wood.tga") == "textures/tx_wood.tga");
}

TEST(vfs_layers_priority_and_textures) {
    const fs::path base = scratchDir("layers");
    // "Original" data: loose files below sub-folders; a top-level file that must not be indexed.
    writeFile(base / "orig" / "Meshes" / "X" / "Door.NIF", "orig door");
    writeFile(base / "orig" / "Textures" / "TX_Wood.dds", "orig wood");
    writeFile(base / "orig" / "Textures" / "water" / "Water00.dds", "orig water");
    writeFile(base / "orig" / "Icons" / "w" / "Tx_Sword.dds", "sword");
    writeFile(base / "orig" / "Top.esm", "not an asset");
    // A remaster layer replacing the door and the wood texture.
    writeFile(base / "remaster" / "meshes" / "x" / "door.nif", "new door");
    writeFile(base / "remaster" / "textures" / "tx_wood.dds", "new wood");

    FileSystem vfs;
    std::string err;
    CHECK(vfs.addDirectory((base / "orig").string(), err));
    CHECK(vfs.addDirectory((base / "remaster").string(), err, LayerKind::Remaster));
    CHECK_EQ(vfs.layerCount(), size_t(2));

    CHECK(readText(vfs, "meshes\\x\\door.nif") == "new door");
    CHECK(readText(vfs, "MESHES/X/DOOR.NIF", true) == "orig door");  // original only
    CHECK(!vfs.exists("top.esm"));                                     // top level is not indexed
    CHECK(!vfs.exists("meshes/x/missing.nif"));

    // Texture names (spec/vfs.md §4): extension replaced, folder kept, then bare file name.
    CHECK(vfs.resolveTexture("tx_wood.tga") == "textures/tx_wood.dds");
    CHECK(readText(vfs, vfs.resolveTexture("Textures\\TX_WOOD.TGA").c_str()) == "new wood");
    CHECK(readText(vfs, vfs.resolveTexture("tx_wood.tga", true).c_str(), true) == "orig wood");
    CHECK(vfs.resolveTexture("water\\water00.tga") == "textures/water/water00.dds");
    CHECK(vfs.resolveTexture("other\\water00.tga") == "textures/water00.dds" || vfs.resolveTexture("other\\water00.tga").empty());
    CHECK(vfs.resolveTexture("nothing.tga").empty());
    CHECK(vfs.resolveIcon("w\\Tx_Sword.tga") == "icons/w/tx_sword.dds");
    CHECK(vfs.resolveIcon("tx_wood.tga").empty());  // a texture is no icon

    Hit hit;
    CHECK(vfs.find("meshes/x/door.nif", hit));
    CHECK_EQ(hit.layerIndex, size_t(1));
    CHECK(hit.layer->kind() == LayerKind::Remaster);
    CHECK(!hit.layer->diskPath(hit.ref).empty());
}

TEST(vfs_ownership_rejects_unknown_and_missing) {
    const fs::path base = scratchDir("owner");
    writeFile(base / "Morrowind.esm", "not the real file");
    HashMemo memo;
    const OwnershipResult r = checkOwnership(base.string(), {"Morrowind.esm", "Tribunal.esm"}, &memo);
    CHECK(!r.ok);
    CHECK_EQ(r.files.size(), size_t(2));
    CHECK(r.files[0].status == FileStatus::Unknown);
    CHECK(r.files[1].status == FileStatus::Missing);
    CHECK(r.message.find("Tribunal.esm: missing") != std::string::npos);
    // A rejected file is not remembered.
    CHECK(memo.lookup("Morrowind.esm", r.files[0].size, 0).empty());
}

TEST(vfs_hash_memo_round_trip) {
    const fs::path base = scratchDir("memo");
    HashMemo a;
    a.store("Morrowind.esm", 79837557, 1234, "abc");
    CHECK(a.save((base / "sub" / "hashes.txt").string()));
    HashMemo b;
    CHECK(b.load((base / "sub" / "hashes.txt").string()));
    CHECK(b.lookup("Morrowind.esm", 79837557, 1234) == "abc");
    CHECK(b.lookup("Morrowind.esm", 79837557, 1235).empty());  // modified since
}

TEST(vfs_real_install) {
    REQUIRE_DATA();
    // Ownership: the development install is a known release, and the memo answers the second time.
    HashMemo memo;
    std::vector<std::string> files = requiredMasters();
    files.insert(files.end(), requiredArchives().begin(), requiredArchives().end());
    const auto t0 = std::chrono::steady_clock::now();
    const OwnershipResult first = checkOwnership(ashtest::dataDir(), files, &memo);
    const auto t1 = std::chrono::steady_clock::now();
    CHECK(first.ok);
    if (!first.ok) std::printf("    %s", first.message.c_str());
    const OwnershipResult second = checkOwnership(ashtest::dataDir(), files, &memo);
    CHECK(second.ok);
    size_t remembered = 0;
    for (const FileCheck& c : second.files) remembered += c.fromMemo ? 1 : 0;
    CHECK_EQ(remembered, files.size());
    std::printf("    hashed %zu files in %.2f s\n", files.size(), std::chrono::duration<double>(t1 - t0).count());

    // The original data: archives plus loose sound files, all through one lookup.
    FileSystem vfs;
    std::string err;
    CHECK(vfs.openDataFiles(ashtest::dataDir(), requiredArchives(), err));
    CHECK_EQ(vfs.layerCount(), size_t(4));
    CHECK(vfs.exists("Meshes\\base_anim.nif"));
    CHECK(vfs.exists("Sound\\Fx\\FOOT\\walkl_br.wav"));  // loose, as dialogue and SOUN name it below Sound
    CHECK(vfs.resolveTexture("_land_default.tga") == "textures/_land_default.dds");
    size_t loose = 0;
    vfs.layer(3).forEach([&](const std::string& p, uint64_t) { if (p.rfind("sound/", 0) == 0) ++loose; });
    CHECK_EQ(loose, size_t(7158));
    // No loose file shares a path with an archived one in this install (spec/vfs.md §1).
    size_t overlaps = 0;
    vfs.layer(3).forEach([&](const std::string& p, uint64_t) {
        FileRef ref;
        for (size_t i = 0; i < 3; ++i) overlaps += vfs.layer(i).find(p, ref) ? 1 : 0;
    });
    CHECK_EQ(overlaps, size_t(0));
}
