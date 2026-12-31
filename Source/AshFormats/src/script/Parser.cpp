#include "ash/script/Parser.h"

#include <cctype>

#include "ash/script/Functions.h"

namespace ash::script {

namespace {

bool iequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i)
        if (std::tolower((unsigned char)a[i]) != std::tolower((unsigned char)b[i])) return false;
    return true;
}

enum class LineKind { Blank, Begin, End, Decl, Set, If, ElseIf, Else, EndIf, While, EndWhile, Return, Other, Eof };
enum class Block { None, If, While };

class Parser {
public:
    Parser(std::string_view src, ParseResult& res) : res_(res) { toks_ = lex(src, res_.notes); }

    void parseScript() {
        // Blank lines (comments) may precede Begin.
        for (;;) {
            LineKind k = classify();
            if (k == LineKind::Blank) { nextLine(); continue; }
            if (k != LineKind::Begin) return fail("expected Begin");
            break;
        }
        res_.script.beginLine = peek().line;
        advance();
        if (peek().kind == TokKind::Name || peek().kind == TokKind::String) {
            res_.script.name = peek().text;
            advance();
        } else {
            return fail("Begin without a script name");
        }
        finishLine();
        LineKind term = parseBlock(res_.script.body, Block::None);
        if (failed_) return;
        if (term == LineKind::End) {
            res_.script.endLine = peek().line;
            nextLine();
            for (;;) {
                LineKind k = classify();
                if (k == LineKind::Eof) break;
                if (k != LineKind::Blank) note(Tolerance::TextAfterEnd, peek().text);
                nextLine();
            }
        } else {
            return fail("missing End");
        }
        res_.ok = true;
    }

    void parseFragment() {
        LineKind term = parseBlock(res_.script.body, Block::None);
        if (failed_) return;
        if (term != LineKind::Eof) return fail("End in a result fragment");
        res_.ok = true;
    }

private:
    // ---- token helpers ----
    const Token& peek(size_t k = 0) const {
        size_t p = pos_ + k;
        return p < toks_.size() ? toks_[p] : toks_.back();
    }
    void advance() {
        if (pos_ < toks_.size() - 1) ++pos_;
    }
    bool atEol() const { return peek().kind == TokKind::Newline || peek().kind == TokKind::End; }
    bool isOp(Op op, size_t k = 0) const { return peek(k).kind == TokKind::Op && peek(k).op == op; }
    bool isName(std::string_view kw, size_t k = 0) const {
        return peek(k).kind == TokKind::Name && iequals(peek(k).text, kw);
    }
    void nextLine() {
        while (!atEol()) advance();
        if (peek().kind == TokKind::Newline) advance();
    }
    std::string restOfLine() const {
        std::string rest;
        for (size_t k = 0; peek(k).kind != TokKind::Newline && peek(k).kind != TokKind::End; ++k) {
            if (!rest.empty()) rest += ' ';
            rest += peek(k).kind == TokKind::String ? "\"" + peek(k).text + "\"" : peek(k).text;
        }
        return rest;
    }
    // End of a statement: anything left on the line is ignored.
    void finishLine() {
        if (!atEol()) {
            bool onlyParens = true;
            for (size_t k = 0; peek(k).kind != TokKind::Newline && peek(k).kind != TokKind::End; ++k)
                if (!isOp(Op::RParen, k)) onlyParens = false;
            note(onlyParens ? Tolerance::ExtraCloseParen : Tolerance::TrailingTokens, restOfLine());
        }
        nextLine();
    }
    bool isLocal(std::string_view name) const {
        for (const LocalVar& v : res_.script.locals)
            if (iequals(v.name, name)) return true;
        return false;
    }
    void note(Tolerance t, std::string detail) { res_.notes.push_back({t, peek().line, std::move(detail)}); }
    void fail(std::string msg) {
        if (failed_) return;
        failed_ = true;
        res_.ok = false;
        res_.errorLine = peek().line;
        std::string tok = peek().kind == TokKind::Newline ? "end of line" : peek().kind == TokKind::End ? "end of text" : "'" + peek().text + "'";
        res_.error = std::move(msg) + " at " + tok;
    }

    LineKind classify() const {
        const Token& t = peek();
        if (t.kind == TokKind::End) return LineKind::Eof;
        if (t.kind == TokKind::Newline) return LineKind::Blank;
        if (t.kind != TokKind::Name) return LineKind::Other;
        const std::string& s = t.text;
        if (iequals(s, "begin")) return LineKind::Begin;
        if (iequals(s, "end")) return LineKind::End;
        if (iequals(s, "short") || iequals(s, "long") || iequals(s, "float")) return LineKind::Decl;
        if (iequals(s, "set")) return LineKind::Set;
        if (iequals(s, "if")) return LineKind::If;
        if (iequals(s, "elseif")) return LineKind::ElseIf;
        if (iequals(s, "else")) return LineKind::Else;
        if (iequals(s, "endif")) return LineKind::EndIf;
        if (iequals(s, "while")) return LineKind::While;
        if (iequals(s, "endwhile")) return LineKind::EndWhile;
        if (iequals(s, "return")) return LineKind::Return;
        return LineKind::Other;
    }

    // Parses statements until a line that closes the current block (returned, not consumed).
    LineKind parseBlock(std::vector<Stmt>& out, Block inner) {
        while (!failed_) {
            LineKind k = classify();
            switch (k) {
                case LineKind::Blank: nextLine(); break;
                case LineKind::Eof:
                case LineKind::End: return k;
                case LineKind::ElseIf:
                case LineKind::Else:
                case LineKind::EndIf:
                    if (inner == Block::If) return k;
                    if (k != LineKind::EndIf && !out.empty() && out.back().kind == StmtKind::If &&
                        out.back().branches.back().hasCondition) {
                        // A surplus endif closed the previous if early; this elseif/else rejoins it.
                        note(Tolerance::ReopenedIf, peek().text + " rejoins if at line " + std::to_string(out.back().line));
                        continueIf(out.back(), k);
                        break;
                    }
                    note(Tolerance::UnmatchedTerminator, peek().text);
                    nextLine();
                    break;
                case LineKind::EndWhile:
                    if (inner == Block::While) return k;
                    note(Tolerance::UnmatchedTerminator, peek().text);
                    nextLine();
                    break;
                case LineKind::Begin:
                    // "Begin Pub_RavenRock" followed by a bare "begin" line: the repeat is ignored.
                    if (inner == Block::None && out.empty() && !res_.script.name.empty()) {
                        note(Tolerance::DuplicateBegin, peek().text);
                        nextLine();
                    } else {
                        fail("Begin inside a script");
                    }
                    break;
                case LineKind::Decl: parseDecl(out); break;
                case LineKind::Set: parseSet(out); break;
                case LineKind::If: parseIf(out); break;
                case LineKind::While: parseWhile(out); break;
                case LineKind::Return: {
                    Stmt s;
                    s.kind = StmtKind::Return;
                    s.line = peek().line;
                    advance();
                    finishLine();
                    out.push_back(std::move(s));
                    break;
                }
                case LineKind::Other:
                    if (peek().kind == TokKind::Name || (peek().kind == TokKind::String && isOp(Op::Arrow, 1))) {
                        parseCommand(out);
                    } else {
                        // A line that cannot start a statement, e.g. "( GetDisabled == 1 )" with no if.
                        note(Tolerance::JunkLine, peek().text);
                        nextLine();
                    }
                    break;
            }
        }
        return LineKind::Eof;
    }

    void parseDecl(std::vector<Stmt>& out) {
        Stmt s;
        s.kind = StmtKind::Declare;
        s.line = peek().line;
        const std::string& kw = peek().text;
        s.varType = iequals(kw, "short") ? VarType::Short : iequals(kw, "long") ? VarType::Long : VarType::Float;
        advance();
        if (peek().kind != TokKind::Name && peek().kind != TokKind::String) return fail("declaration without a name");  // short "DoorState", in plugins
        s.name = peek().text;
        advance();
        finishLine();
        // A repeated declaration still gets its own slot (SadriFight: SCVR lists nolore twice).
        if (isLocal(s.name)) res_.notes.push_back({Tolerance::DuplicateLocal, s.line, s.name});
        res_.script.locals.push_back({s.name, s.varType, s.line});
        out.push_back(std::move(s));
    }

    void parseSet(std::vector<Stmt>& out) {
        Stmt s;
        s.kind = StmtKind::Set;
        s.line = peek().line;
        advance();
        if (peek().kind == TokKind::String || peek().kind == TokKind::Name) {
            bool quoted = peek().kind == TokKind::String;
            std::string first = peek().text;
            advance();
            if ((isOp(Op::Dot) || isOp(Op::Arrow)) && peek(1).kind == TokKind::Name) {
                if (isOp(Op::Arrow)) note(Tolerance::ArrowAsMember, first + "->" + peek(1).text);
                advance();
                s.object = first;
                s.objectQuoted = quoted;
                s.name = peek().text;
                advance();
            } else {
                s.name = first;  // set "SomeState" to 1, as plugins write it
            }
        } else {
            return fail("set without a target");
        }
        if (isName("to")) {
            advance();
        } else {
            note(Tolerance::MissingTo, peek().text);
            if (isOp(Op::Assign) || isOp(Op::EqEq)) advance();
        }
        if (atEol()) return fail("set without a value");
        s.value = parseExpr();
        if (failed_) return;
        finishLine();
        out.push_back(std::move(s));
    }

    void parseCondition(Branch& b) {
        b.line = peek().line;
        advance();  // if / elseif / while
        if (atEol()) return fail("missing condition");
        b.condition = parseExpr();
        if (failed_) return;
        finishLine();
    }

    void parseIf(std::vector<Stmt>& out) {
        Stmt s;
        s.kind = StmtKind::If;
        s.line = peek().line;
        s.branches.emplace_back();
        parseCondition(s.branches.back());
        LineKind term = parseBlock(s.branches.back().body, Block::If);
        continueIf(s, term);
        out.push_back(std::move(s));
    }

    // Parses the remaining branches of an if, starting at terminator `term` (not yet consumed).
    void continueIf(Stmt& s, LineKind term) {
        while (!failed_) {
            if (term == LineKind::ElseIf) {
                s.branches.emplace_back();
                parseCondition(s.branches.back());
                term = parseBlock(s.branches.back().body, Block::If);
            } else if (term == LineKind::Else) {
                s.branches.emplace_back();
                Branch& b = s.branches.back();
                b.hasCondition = false;
                b.line = peek().line;
                advance();
                // "else set x to 8": the set belongs to the branch; anything else behind the word is ignored.
                const bool set = classify() == LineKind::Set;
                if (!atEol()) note(Tolerance::ElseJunk, set ? peek().text : restOfLine());
                if (!set) nextLine();
                term = parseBlock(b.body, Block::If);
                // Another branch after the else is never reached: the else is taken whenever none before it was.
                if (term == LineKind::ElseIf || term == LineKind::Else) note(Tolerance::UnmatchedTerminator, peek().text + " after else");
            } else if (term == LineKind::EndIf) {
                advance();
                finishLine();
                break;
            } else {
                note(Tolerance::MissingEndif, "if at line " + std::to_string(s.line));
                break;
            }
        }
    }

    void parseWhile(std::vector<Stmt>& out) {
        Stmt s;
        s.kind = StmtKind::While;
        s.line = peek().line;
        s.branches.emplace_back();
        parseCondition(s.branches.back());
        LineKind term = parseBlock(s.branches.back().body, Block::While);
        if (failed_) return;
        if (term == LineKind::EndWhile) {
            advance();
            finishLine();
        } else {
            return fail("missing endwhile");
        }
        out.push_back(std::move(s));
    }

    void parseCommand(std::vector<Stmt>& out) {
        Stmt s;
        s.kind = StmtKind::Call;
        s.line = peek().line;
        Expr call;
        call.kind = ExprKind::Call;
        call.line = peek().line;
        if ((peek().kind == TokKind::Name || peek().kind == TokKind::String) && isOp(Op::Arrow, 1)) {
            call.object = peek().text;
            call.objectQuoted = peek().kind == TokKind::String;
            advance();
            advance();
        }
        if (peek().kind != TokKind::Name) return fail("expected a command");
        call.text = peek().text;
        advance();
        const FunctionSig* sig = findFunction(call.text);
        if (!sig) note(Tolerance::UnknownFunction, call.text);
        if (isOp(Op::Colon)) {
            note(Tolerance::ColonAfterName, call.text);
            advance();
        }
        // Statement arguments run to the end of the line.
        while (!failed_ && !atEol()) {
            if (isOp(Op::Comma)) {
                note(Tolerance::CommaSeparator, call.text);
                advance();
                continue;
            }
            const FunctionSig* inner = peek().kind == TokKind::Name ? findFunction(peek().text) : nullptr;
            if (inner && inner->returnsValue && !isLocal(peek().text)) {
                // SetAngle, x, GetStartingAngle, x: a value function used as an argument.
                note(Tolerance::CallAsArgument, call.text + " <- " + peek().text);
                Expr arg;
                arg.kind = ExprKind::Call;
                arg.line = peek().line;
                arg.text = peek().text;
                advance();
                parseCallArgs(arg);
                call.children.push_back(std::move(arg));
                continue;
            }
            call.children.push_back(parseArgument());
        }
        if (failed_) return;
        if (sig) checkArgCount(call, *sig);
        nextLine();
        s.value = std::move(call);
        out.push_back(std::move(s));
    }

    // Arguments beyond the signature are dropped (with a note); missing ones are only noted.
    void checkArgCount(Expr& call, const FunctionSig& sig) {
        if (sig.maxArgs != kVariadic && call.children.size() > sig.maxArgs && sig.maxArgs > 0 &&
            sig.args[std::string_view(sig.args).find_last_not_of("|*")] == 's') {
            // ShowMap Dren Plantation: bare words after a final string parameter are one spaced name.
            bool allNames = true;
            for (size_t i = sig.maxArgs - 1; i < call.children.size(); ++i)
                if (call.children[i].kind != ExprKind::Name) allNames = false;
            if (allNames) {
                Expr& last = call.children[sig.maxArgs - 1];
                for (size_t i = sig.maxArgs; i < call.children.size(); ++i) last.text += " " + call.children[i].text;
                last.kind = ExprKind::String;
                res_.notes.push_back({Tolerance::UnquotedSpaces, call.line, call.text + " " + last.text});
                call.children.resize(sig.maxArgs);
            }
        }
        if (sig.maxArgs != kVariadic && call.children.size() > sig.maxArgs) {
            std::string extra;
            for (size_t i = sig.maxArgs; i < call.children.size(); ++i) extra += " " + toSExpr(call.children[i]);
            res_.notes.push_back({Tolerance::ExtraArgument, call.line, call.text + ":" + extra});
            call.children.resize(sig.maxArgs);
        }
        if (call.children.size() < sig.minArgs)
            res_.notes.push_back({Tolerance::MissingArgument, call.line,
                                  call.text + " has " + std::to_string(call.children.size()) + " of " + std::to_string(sig.minArgs)});
    }

    // One argument; with * / or + behind it a sum of several (a minus begins the next one).
    Expr parseArgument() {
        Expr e = parseOneArgument();
        while (!failed_ && e.kind != ExprKind::String && (isOp(Op::Star) || isOp(Op::Slash) || isOp(Op::Plus))) {
            const BinOp op = isOp(Op::Star) ? BinOp::Mul : isOp(Op::Slash) ? BinOp::Div : BinOp::Add;
            const int line = peek().line;
            advance();
            Expr rhs = parseOneArgument();
            e = binary(op, std::move(e), std::move(rhs), line);
        }
        return e;
    }

    // A literal, a name, object.variable, -number, -name or a parenthesised expression.
    Expr parseOneArgument() {
        Expr e;
        e.line = peek().line;
        const Token& t = peek();
        if (t.kind == TokKind::Op && t.op == Op::Minus && peek(1).kind == TokKind::Number) {
            advance();
            e.kind = ExprKind::Number;
            e.number = -peek().number;
            e.isInteger = peek().isInteger;
            advance();
            return e;
        }
        if (t.kind == TokKind::Op && t.op == Op::Minus && isOp(Op::Minus, 1) && peek(2).kind == TokKind::Number) {  // --63.4: one too many
            advance();
            return parseOneArgument();
        }
        if (t.kind == TokKind::Op && t.op == Op::Minus && (peek(1).kind == TokKind::Name || isOp(Op::LParen, 1))) {
            advance();
            e.kind = ExprKind::Negate;
            e.children.push_back(parseOneArgument());
            return e;
        }
        if (t.kind == TokKind::Op && t.op == Op::LParen) return parsePrimary();
        if (t.kind == TokKind::Number) {
            e.kind = ExprKind::Number;
            e.number = t.number;
            e.isInteger = t.isInteger;
            advance();
            return e;
        }
        if (t.kind == TokKind::String || t.kind == TokKind::Name) {
            bool quoted = t.kind == TokKind::String;
            e.kind = quoted ? ExprKind::String : ExprKind::Name;
            e.text = t.text;
            advance();
            if (isOp(Op::Dot) && peek(1).kind == TokKind::Name && !peek(1).spaceBefore) {
                advance();
                e.kind = ExprKind::Member;
                e.object = std::move(e.text);
                e.objectQuoted = quoted;
                e.text = peek().text;
                advance();
            }
            return e;
        }
        fail("unexpected token in arguments");
        return e;
    }

    // ---- expressions ----
    Expr parseExpr() {
        Expr lhs = parseAdditive();
        if (failed_) return lhs;
        if (peek().kind == TokKind::Op) {
            BinOp op;
            bool isCmp = true;
            switch (peek().op) {
                case Op::EqEq: op = BinOp::Eq; break;
                case Op::Assign: op = BinOp::Eq; note(Tolerance::SingleEquals, "="); break;
                case Op::NotEq: op = BinOp::Ne; break;
                case Op::Lt: op = BinOp::Lt; break;
                case Op::Le: op = BinOp::Le; break;
                case Op::Gt: op = BinOp::Gt; break;
                case Op::Ge: op = BinOp::Ge; break;
                default: isCmp = false; op = BinOp::Eq; break;
            }
            if (isCmp) {
                int line = peek().line;
                advance();
                Expr rhs = parseAdditive();
                return binary(op, std::move(lhs), std::move(rhs), line);
            }
        }
        return lhs;
    }
    static Expr binary(BinOp op, Expr lhs, Expr rhs, int line) {
        Expr e;
        e.kind = ExprKind::Binary;
        e.op = op;
        e.line = line;
        e.children.push_back(std::move(lhs));
        e.children.push_back(std::move(rhs));
        return e;
    }
    Expr parseAdditive() {
        Expr lhs = parseTerm();
        while (!failed_ && (isOp(Op::Plus) || isOp(Op::Minus))) {
            BinOp op = isOp(Op::Plus) ? BinOp::Add : BinOp::Sub;
            int line = peek().line;
            advance();
            Expr rhs = parseTerm();
            lhs = binary(op, std::move(lhs), std::move(rhs), line);
        }
        return lhs;
    }
    Expr parseTerm() {
        Expr lhs = parseUnary();
        while (!failed_ && (isOp(Op::Star) || isOp(Op::Slash))) {
            BinOp op = isOp(Op::Star) ? BinOp::Mul : BinOp::Div;
            int line = peek().line;
            advance();
            Expr rhs = parseUnary();
            lhs = binary(op, std::move(lhs), std::move(rhs), line);
        }
        return lhs;
    }
    Expr parseUnary() {
        if (isOp(Op::Minus)) {
            int line = peek().line;
            advance();
            Expr inner = parseUnary();
            if (inner.kind == ExprKind::Number) {
                inner.number = -inner.number;
                return inner;
            }
            Expr e;
            e.kind = ExprKind::Negate;
            e.line = line;
            e.children.push_back(std::move(inner));
            return e;
        }
        return parsePrimary();
    }

    // Can the current token start a space-separated argument of a function inside an expression?
    bool argStart(bool required, size_t k = 0) const {
        const Token& t = peek(k);
        if (t.kind == TokKind::Name || t.kind == TokKind::String || t.kind == TokKind::Number) return true;
        if (required && t.kind == TokKind::Op && t.op == Op::Minus && peek(k + 1).kind == TokKind::Number) return true;
        return false;
    }

    // Within a sum what follows an argument belongs to the sum: ( GetAngle Z + 5 ).
    void parseCallArgs(Expr& call) {
        const FunctionSig* sig = findFunction(call.text);
        int maxArgs = sig ? (sig->maxArgs == kVariadic ? 1 << 30 : sig->maxArgs) : 1 << 30;
        int minArgs = sig ? sig->minArgs : 0;
        for (int i = 0; i < maxArgs && !failed_; ++i) {
            if (isOp(Op::Comma)) {
                size_t save = pos_;
                advance();
                if (!argStart(i < minArgs) && !(i < minArgs && isOp(Op::LParen))) {
                    pos_ = save;
                    break;
                }
                note(Tolerance::CommaSeparator, call.text);
            }
            // (GetSquareRoot ( x * x + 1 ): what it needs may stand in brackets)
            if (!argStart(i < minArgs) && !(i < minArgs && isOp(Op::LParen))) break;
            call.children.push_back(parseOneArgument());
        }
        if (!sig) return;
        // Words where an operator should follow are surplus arguments (GetDisabled "x" == 0).
        while (!failed_ && (argStart(false) || (isOp(Op::Comma) && argStart(false, 1)))) {
            if (isOp(Op::Comma)) advance();
            call.children.push_back(parseOneArgument());
        }
        checkArgCount(call, *sig);
    }

    static void applyReference(Expr& e, const std::string& object, bool quoted) {
        if (e.kind == ExprKind::Call && e.object.empty()) {
            e.object = object;
            e.objectQuoted = quoted;
        }
        if (e.kind != ExprKind::Call)
            for (Expr& c : e.children) applyReference(c, object, quoted);
    }

    Expr parsePrimary() {
        Expr e;
        e.line = peek().line;
        const Token& t = peek();
        if (t.kind == TokKind::Number) {
            e.kind = ExprKind::Number;
            e.number = t.number;
            e.isInteger = t.isInteger;
            advance();
            return e;
        }
        if (t.kind == TokKind::Op && t.op == Op::LParen) {
            advance();
            e = parseExpr();
            if (failed_) return e;
            if (isOp(Op::RParen)) {
                advance();
            } else if (atEol()) {
                note(Tolerance::UnclosedParen, "(");
            } else {
                fail("expected )");
            }
            return e;
        }
        if (t.kind == TokKind::String || t.kind == TokKind::Name) {
            bool quoted = t.kind == TokKind::String;
            std::string text = t.text;
            advance();
            if (isOp(Op::Arrow) && isOp(Op::LParen, 1)) {
                // player->(GetItemCount "x") == 1: the reference applies to the calls inside the parentheses.
                note(Tolerance::ArrowParen, text + "->(");
                advance();
                e = parsePrimary();
                applyReference(e, text, quoted);
                return e;
            }
            if (isOp(Op::Arrow) && peek(1).kind == TokKind::Name && !findFunction(peek(1).text) && !argStart(false, 2)) {
                // ref->variable: the arrow used for member access (Player->fakeiswere == 0).
                note(Tolerance::ArrowAsMember, text + "->" + peek(1).text);
                advance();
                e.kind = ExprKind::Member;
                e.object = std::move(text);
                e.objectQuoted = quoted;
                e.text = peek().text;
                advance();
                return e;
            }
            if (isOp(Op::Arrow) && peek(1).kind == TokKind::Name) {
                advance();
                e.kind = ExprKind::Call;
                e.object = std::move(text);
                e.objectQuoted = quoted;
                e.text = peek().text;
                advance();
                if (!findFunction(e.text)) note(Tolerance::UnknownFunction, e.text);
                parseCallArgs(e);
                return e;
            }
            if (isOp(Op::Dot) && peek(1).kind == TokKind::Name) {
                advance();
                e.kind = ExprKind::Member;
                e.object = std::move(text);
                e.objectQuoted = quoted;
                e.text = peek().text;
                advance();
                return e;
            }
            if (isOp(Op::Dot) && peek(1).kind != TokKind::Name) {
                // "Torasa Aram". == 2: no variable after the dot.
                note(Tolerance::MissingMemberName, text + ".");
                advance();
                e.kind = ExprKind::Member;
                e.object = std::move(text);
                e.objectQuoted = quoted;
                return e;
            }
            if (quoted) {  // by itself in a sum it is a variable: ( "SomeState" + 1 ), as plugins write it
                e.kind = text.size() == 1 ? ExprKind::String : ExprKind::Name;  // (an axis: "z")
                e.text = std::move(text);
                return e;
            }
            e.text = std::move(text);
            if (findFunction(e.text) && !isLocal(e.text)) {
                e.kind = ExprKind::Call;
                parseCallArgs(e);
                return e;
            }
            if (!isLocal(e.text) && (argStart(false) || (isOp(Op::Comma) && argStart(false, 1)))) {
                note(Tolerance::UnknownFunction, e.text);
                e.kind = ExprKind::Call;
                parseCallArgs(e);
                return e;
            }
            e.kind = ExprKind::Name;
            return e;
        }
        fail("expected an expression");
        return e;
    }

    ParseResult& res_;
    std::vector<Token> toks_;
    size_t pos_ = 0;
    bool failed_ = false;
};

}  // namespace

ParseResult parseScript(std::string_view source) {
    ParseResult r;
    Parser p(source, r);
    p.parseScript();
    return r;
}

ParseResult parseFragment(std::string_view source) {
    ParseResult r;
    Parser p(source, r);
    p.parseFragment();
    return r;
}

}  // namespace ash::script
