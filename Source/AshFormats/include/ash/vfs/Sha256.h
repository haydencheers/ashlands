// SHA-256 (FIPS 180-4), for the ownership check (spec/vfs.md §5).
#pragma once

#include "ash/Export.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace ash::vfs {

class ASH_API Sha256 {
public:
    Sha256();
    void update(const void* data, size_t size);
    std::array<uint8_t, 32> finish();
    // Lower-case hex of finish().
    std::string finishHex();

    static std::string hex(const std::array<uint8_t, 32>& digest);
    static std::string ofString(std::string_view s);
    // Hashes a whole file. False (and err) if it cannot be read.
    static bool ofFile(const std::string& path, std::string& hexOut, std::string& err);

private:
    void block(const uint8_t* p);
    uint32_t h_[8];
    uint8_t buf_[64];
    size_t bufLen_ = 0;
    uint64_t total_ = 0;
};

}  // namespace ash::vfs
