// Recursive-descent parser for Morrowind scripts. Spec: spec/scripts.md §2-4.
#pragma once

#include "ash/Export.h"

#include <string>
#include <string_view>
#include <vector>

#include "ash/script/Ast.h"
#include "ash/script/Lexer.h"

namespace ash::script {

struct ParseResult {
    bool ok = false;
    std::string error;   // first hard error (ok == false)
    int errorLine = 0;
    ScriptAst script;
    std::vector<Note> notes;  // every tolerance applied, in source order
};

// A full script: Begin name ... End.
ASH_API ParseResult parseScript(std::string_view source);
// A dialogue result fragment (INFO BNAM): statements only, no Begin/End.
ASH_API ParseResult parseFragment(std::string_view source);

}  // namespace ash::script
