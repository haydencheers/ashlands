// Tokeniser for Morrowind script source. Spec: spec/scripts.md §2-3.
#pragma once

#include "ash/Export.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace ash::script {

// Every leniency the front end applies is reported as a Note with one of these rules, so the data
// can be surveyed (spec/scripts.md §3 lists each with an example and its count in the masters).
// Numbered T1..T29 in this order in spec/scripts.md §3.
enum class Tolerance : uint8_t {
    UnterminatedString,   // "text<EOL>: the string ends at the line end
    BracketAsParen,       // [ and ] used as ( and )
    StrayCharacter,       // a character with no meaning (e.g. `) is dropped and splits the word
    HyphenInName,         // a-b with no spaces is one name (ShowMap Ald-ruhn)
    SingleEquals,         // = used as == in a comparison
    ExtraEquals,          // <== / >== / === read as <= / >= / ==
    SpacedArrow,          // "- >" with blanks inside the arrow
    TrailingTokens,       // tokens after a complete statement are ignored
    ExtraCloseParen,      // ) with no matching ( at the end of a statement
    UnclosedParen,        // ( not closed by the end of the line
    CommaSeparator,       // commas between arguments (or after the function name) are ignored
    ColonAfterName,       // Choice: "a" 1 -- a colon after the function name is ignored
    ExtraArgument,        // more arguments than the signature takes: the surplus is dropped
    MissingArgument,      // fewer arguments than the signature requires (kept as written)
    UnquotedSpaces,       // ShowMap Dren Plantation: surplus bare words joined into the final string
    CallAsArgument,       // a value function used as a command argument (SetAngle x GetStartingAngle x)
    UnknownFunction,      // call of a name not in the function table (best-effort argument rule)
    ArrowAsMember,        // ref->variable used like ref.variable
    ArrowParen,           // ref->( expression ): the reference applies to the calls inside
    MissingMemberName,    // ref. with nothing after the dot
    MissingTo,            // set x 5 / set x = 5
    MissingEndif,         // if-block still open at End / end of text
    ReopenedIf,           // elseif / else after a surplus endif rejoins the if just closed
    UnmatchedTerminator,  // endif / endwhile / elseif / else with no open block is ignored
    ElseJunk,             // text after else: a set is run, the rest ignored
    JunkLine,             // a line that cannot start a statement is ignored
    DuplicateBegin,       // a second Begin line before any statement is ignored
    DuplicateLocal,       // the same local declared twice: both get a slot, lookups use the first
    TextAfterEnd,         // non-blank lines after End are ignored
    Count
};
ASH_API const char* toleranceName(Tolerance t);

struct Note {
    Tolerance rule = Tolerance::Count;
    int line = 0;
    std::string detail;
};

enum class TokKind : uint8_t { Name, Number, String, Op, Newline, End };

enum class Op : uint8_t {
    None, LParen, RParen, Comma, Dot, Arrow, Plus, Minus, Star, Slash,
    EqEq, Assign, NotEq, Lt, Le, Gt, Ge, Colon, Bang
};

struct Token {
    TokKind kind = TokKind::End;
    Op op = Op::None;
    bool spaceBefore = false;  // whitespace (or line start) precedes the token
    bool isInteger = true;     // Number
    int line = 1;
    double number = 0;
    std::string text;          // Name / String contents; Op spelling
};

// Splits source into tokens. Comments (; to end of line) are dropped; each line end yields one
// Newline token; the stream ends with an End token. Never fails: oddities become notes.
ASH_API std::vector<Token> lex(std::string_view source, std::vector<Note>& notes);

}  // namespace ash::script
