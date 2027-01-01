// Opens a file by its name in UTF-8, on Windows too, where fopen takes the letters of the computer's own language.
#pragma once

#include <cstdio>
#include <filesystem>
#include <string>

namespace ash::vfs {

inline std::FILE* openFile(const std::string& utf8, const char* mode) {
#ifdef _WIN32
    const std::filesystem::path p(std::u8string(utf8.begin(), utf8.end()));
    return _wfopen(p.c_str(), std::wstring(mode, mode + std::char_traits<char>::length(mode)).c_str());
#else
    return std::fopen(utf8.c_str(), mode);
#endif
}

}  // namespace ash::vfs
