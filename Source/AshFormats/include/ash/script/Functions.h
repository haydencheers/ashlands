// Function / command signature table. Spec: spec/scripts.md §5.
//
// The parser only needs this to know how many space-separated arguments a function consumes when
// it appears inside an expression (GetItemCount "gold_001" > 5) and to tell a zero-argument
// function (OnActivate, MenuMode) from a variable. The table was filled from what the shipped data
// uses; it is not a complete list of the engine's functions.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <span>
#include <string_view>

namespace ash::script {

// Argument kind letters used in FunctionSig::args:
//   i  object / record ID (bare name or "string")
//   s  string (text, file path, cell name, topic, journal ID)
//   n  number or numeric variable
//   a  axis letter X / Y / Z
//   f  format string followed by its values and buttons (MessageBox, Say)
//   *  any number of further arguments of the previous kind
// An optional argument is written after a '|': "i|n" = one required ID, one optional number.
struct FunctionSig {
    const char* name;
    const char* args;
    uint8_t minArgs;
    uint8_t maxArgs;      // 255 = variadic
    bool returnsValue;    // usable in expressions
};

constexpr uint8_t kVariadic = 255;

ASH_API std::span<const FunctionSig> functionTable();
// Case-insensitive lookup; null when unknown.
ASH_API const FunctionSig* findFunction(std::string_view name);

}  // namespace ash::script
