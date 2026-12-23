// Format strings of MessageBox / Say (and journal text, for the host). Spec: spec/script-runtime.md §7.
#pragma once

#include "ash/Export.h"

#include <span>
#include <string>
#include <string_view>

#include "ash/script/Host.h"

namespace ash::script {

// Number of values a format string consumes (one per conversion; "%%" and text that is not a
// conversion, such as the dialogue variable "%PCName", consume none).
ASH_API size_t formatArgCount(std::string_view fmt);

// Expands the conversions with `args` in order. A missing argument reads 0 / "". Text that is not
// a conversion is copied unchanged, so dialogue variables (%PCName, %Name) survive for the host.
ASH_API std::string formatText(std::string_view fmt, std::span<const Value> args);

}  // namespace ash::script
