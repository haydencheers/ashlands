#include "ash/script/Lexer.h"

#include <cstdlib>

namespace ash::script {

const char* toleranceName(Tolerance t) {
    switch (t) {
        case Tolerance::UnterminatedString: return "UnterminatedString";
        case Tolerance::BracketAsParen: return "BracketAsParen";
        case Tolerance::StrayCharacter: return "StrayCharacter";
        case Tolerance::HyphenInName: return "HyphenInName";
        case Tolerance::SingleEquals: return "SingleEquals";
        case Tolerance::ExtraEquals: return "ExtraEquals";
        case Tolerance::SpacedArrow: return "SpacedArrow";
        case Tolerance::UnclosedParen: return "UnclosedParen";
        case Tolerance::ExtraCloseParen: return "ExtraCloseParen";
        case Tolerance::TrailingTokens: return "TrailingTokens";
        case Tolerance::CommaSeparator: return "CommaSeparator";
        case Tolerance::ColonAfterName: return "ColonAfterName";
        case Tolerance::ExtraArgument: return "ExtraArgument";
        case Tolerance::MissingArgument: return "MissingArgument";
        case Tolerance::UnknownFunction: return "UnknownFunction";
        case Tolerance::ArrowAsMember: return "ArrowAsMember";
        case Tolerance::MissingMemberName: return "MissingMemberName";
        case Tolerance::MissingTo: return "MissingTo";
        case Tolerance::MissingEndif: return "MissingEndif";
        case Tolerance::ReopenedIf: return "ReopenedIf";
        case Tolerance::UnquotedSpaces: return "UnquotedSpaces";
        case Tolerance::CallAsArgument: return "CallAsArgument";
        case Tolerance::ArrowParen: return "ArrowParen";
        case Tolerance::UnmatchedTerminator: return "UnmatchedTerminator";
        case Tolerance::ElseJunk: return "ElseJunk";
        case Tolerance::JunkLine: return "JunkLine";
        case Tolerance::DuplicateBegin: return "DuplicateBegin";
        case Tolerance::DuplicateLocal: return "DuplicateLocal";
        case Tolerance::TextAfterEnd: return "TextAfterEnd";
        default: return "?";
    }
}

namespace {

bool isNameStart(unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c >= 0x80; }
bool isDigit(unsigned char c) { return c >= '0' && c <= '9'; }
bool isNameChar(unsigned char c) { return isNameStart(c) || isDigit(c); }

}  // namespace

std::vector<Token> lex(std::string_view src, std::vector<Note>& notes) {
    std::vector<Token> out;
    int line = 1;
    size_t i = 0;
    const size_t n = src.size();
    bool space = true;
    auto push = [&](TokKind k, Op op, std::string text) {
        Token t;
        t.kind = k;
        t.op = op;
        t.line = line;
        t.spaceBefore = space;
        t.text = std::move(text);
        out.push_back(std::move(t));
        space = false;
    };
    auto newline = [&]() {
        push(TokKind::Newline, Op::None, {});
        ++line;
        space = true;
    };
    while (i < n) {
        const unsigned char c = (unsigned char)src[i];
        if (c == '\r') {
            // CRLF or a lone CR both end the line.
            ++i;
            if (i < n && src[i] == '\n') ++i;
            newline();
            continue;
        }
        if (c == '\n') {
            ++i;
            newline();
            continue;
        }
        if (c == ' ' || c == '\t' || c == '\v' || c == '\f' || c == 0) {
            ++i;
            space = true;
            continue;
        }
        if (c == ';') {
            while (i < n && src[i] != '\r' && src[i] != '\n') ++i;
            continue;
        }
        if (c == '"') {
            size_t j = i + 1;
            while (j < n && src[j] != '"' && src[j] != '\r' && src[j] != '\n') ++j;
            push(TokKind::String, Op::None, std::string(src.substr(i + 1, j - i - 1)));
            if (j < n && src[j] == '"') {
                i = j + 1;
            } else {
                notes.push_back({Tolerance::UnterminatedString, line, out.back().text});
                i = j;
            }
            continue;
        }
        // Numbers: digits with an optional fraction. A digit run glued to letters is a name (1st_floor).
        if (isDigit(c) || (c == '.' && i + 1 < n && isDigit((unsigned char)src[i + 1]))) {
            size_t j = i;
            while (j < n && isDigit((unsigned char)src[j])) ++j;
            bool isInt = true;
            if (j < n && src[j] == '.') {
                isInt = false;
                ++j;
                while (j < n && isDigit((unsigned char)src[j])) ++j;
            }
            if (!(j < n && isNameStart((unsigned char)src[j]))) {
                std::string text(src.substr(i, j - i));
                push(TokKind::Number, Op::None, text);
                out.back().number = std::strtod(text.c_str(), nullptr);
                out.back().isInteger = isInt;
                i = j;
                continue;
            }
            // fall through: lex as a name
        }
        if (isNameChar(c)) {
            size_t j = i;
            bool hyphen = false;
            for (;;) {
                while (j < n && isNameChar((unsigned char)src[j])) ++j;
                // A hyphen between two name characters stays inside the name.
                if (j + 1 < n && src[j] == '-' && isNameChar((unsigned char)src[j + 1])) {
                    hyphen = true;
                    ++j;
                    continue;
                }
                break;
            }
            push(TokKind::Name, Op::None, std::string(src.substr(i, j - i)));
            if (hyphen) notes.push_back({Tolerance::HyphenInName, line, out.back().text});
            i = j;
            continue;
        }
        auto next = [&](size_t k) -> char { return i + k < n ? src[i + k] : '\0'; };
        Op op = Op::None;
        size_t len = 1;
        switch (c) {
            case '(': op = Op::LParen; break;
            case ')': op = Op::RParen; break;
            case '[': op = Op::LParen; notes.push_back({Tolerance::BracketAsParen, line, "["}); break;
            case ']': op = Op::RParen; notes.push_back({Tolerance::BracketAsParen, line, "]"}); break;
            case ',': op = Op::Comma; break;
            case '.': op = Op::Dot; break;
            case ':': op = Op::Colon; break;
            case '+': op = Op::Plus; break;
            case '*': op = Op::Star; break;
            case '/': op = Op::Slash; break;
            case '-': {
                if (next(1) == '>') {
                    op = Op::Arrow;
                    len = 2;
                    break;
                }
                // "- >" (spaces inside the arrow).
                size_t k = 1;
                while (next(k) == ' ' || next(k) == '\t') ++k;
                if (k > 1 && next(k) == '>') {
                    op = Op::Arrow;
                    len = k + 1;
                    notes.push_back({Tolerance::SpacedArrow, line, "- >"});
                    break;
                }
                op = Op::Minus;
                break;
            }
            case '=':
                if (next(1) == '=') { op = Op::EqEq; len = 2; }
                else op = Op::Assign;
                break;
            case '!':
                if (next(1) == '=') { op = Op::NotEq; len = 2; }
                else op = Op::Bang;
                break;
            case '<':
                if (next(1) == '=') { op = Op::Le; len = 2; }
                else op = Op::Lt;
                break;
            case '>':
                if (next(1) == '=') { op = Op::Ge; len = 2; }
                else op = Op::Gt;
                break;
            default: break;
        }
        if (op == Op::None) {
            // Unknown character: dropped, but it still separates words.
            notes.push_back({Tolerance::StrayCharacter, line, std::string(1, char(c))});
            ++i;
            space = true;
            continue;
        }
        if ((op == Op::Le || op == Op::Ge || op == Op::EqEq || op == Op::NotEq) && next(len) == '=') {
            // "<==": the doubled '=' is absorbed.
            notes.push_back({Tolerance::ExtraEquals, line, std::string(src.substr(i, len + 1))});
            push(TokKind::Op, op, std::string(src.substr(i, len)));
            i += len + 1;
            continue;
        }
        push(TokKind::Op, op, std::string(src.substr(i, len)));
        i += len;
    }
    newline();
    out.back().kind = TokKind::Newline;
    Token end;
    end.kind = TokKind::End;
    end.line = line;
    out.push_back(end);
    return out;
}

}  // namespace ash::script
