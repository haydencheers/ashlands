// A small JSON reader for pack files (pack.json, provenance.json, the header of a .glb).
#pragma once

#include "ash/Export.h"

#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ash::pack {

struct ASH_API Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    double number = 0;  // also 0 or 1 for a Bool
    std::string text;
    std::vector<Json> items;
    std::vector<std::pair<std::string, Json>> fields;

    // Written out in the source file: a pair with a Json in it can only be made once Json is whole (clang with libstdc++ or libc++).
    Json();
    ~Json();
    Json(const Json&);
    Json(Json&&) noexcept;
    Json& operator=(const Json&);
    Json& operator=(Json&&) noexcept;

    // A missing field or item gives a Null value, so lookups can be chained.
    const Json& operator[](std::string_view key) const;
    const Json& at(size_t i) const;
    bool isNull() const { return type == Type::Null; }
    // False if it is not whole, valid JSON; stoppedAt then says how far it got.
    static bool parse(std::string_view s, Json& out, size_t* stoppedAt = nullptr);
};
ASH_API std::string jsonString(std::string_view s);  // quoted and escaped

}  // namespace ash::pack
