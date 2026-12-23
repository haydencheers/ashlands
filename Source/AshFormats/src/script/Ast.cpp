#include "ash/script/Ast.h"

#include <cstdio>

namespace ash::script {

const char* binOpText(BinOp op) {
    switch (op) {
        case BinOp::Add: return "+";
        case BinOp::Sub: return "-";
        case BinOp::Mul: return "*";
        case BinOp::Div: return "/";
        case BinOp::Eq: return "==";
        case BinOp::Ne: return "!=";
        case BinOp::Lt: return "<";
        case BinOp::Le: return "<=";
        case BinOp::Gt: return ">";
        case BinOp::Ge: return ">=";
    }
    return "?";
}

const char* varTypeName(VarType t) {
    switch (t) {
        case VarType::Short: return "short";
        case VarType::Long: return "long";
        case VarType::Float: return "float";
    }
    return "?";
}

namespace {

std::string objectPrefix(const std::string& object, bool quoted) {
    return quoted ? "\"" + object + "\"" : object;
}

std::string numberText(const Expr& e) {
    char buf[64];
    if (e.isInteger) std::snprintf(buf, sizeof(buf), "%.0f", e.number);
    else std::snprintf(buf, sizeof(buf), "%g", e.number);
    std::string s = buf;
    if (!e.isInteger && s.find_first_of(".e") == std::string::npos) s += ".0";
    return s;
}

}  // namespace

std::string toSExpr(const Expr& e) {
    switch (e.kind) {
        case ExprKind::Number: return numberText(e);
        case ExprKind::String: return "\"" + e.text + "\"";
        case ExprKind::Name: return e.text;
        case ExprKind::Member: return objectPrefix(e.object, e.objectQuoted) + "." + e.text;
        case ExprKind::Negate: return "(neg " + toSExpr(e.children[0]) + ")";
        case ExprKind::Binary:
            return std::string("(") + binOpText(e.op) + " " + toSExpr(e.children[0]) + " " + toSExpr(e.children[1]) + ")";
        case ExprKind::Call: {
            std::string s = "(call ";
            if (!e.object.empty()) s += objectPrefix(e.object, e.objectQuoted) + "->";
            s += e.text;
            for (const Expr& c : e.children) s += " " + toSExpr(c);
            return s + ")";
        }
    }
    return "?";
}

std::string toSExpr(const Stmt& s) {
    switch (s.kind) {
        case StmtKind::Declare: return std::string("(") + varTypeName(s.varType) + " " + s.name + ")";
        case StmtKind::Set:
            return "(set " + (s.object.empty() ? "" : objectPrefix(s.object, s.objectQuoted) + ".") + s.name + " " +
                   toSExpr(s.value) + ")";
        case StmtKind::Return: return "(return)";
        case StmtKind::Call: return toSExpr(s.value);
        case StmtKind::While:
            return "(while " + toSExpr(s.branches[0].condition) + " " + toSExpr(s.branches[0].body) + ")";
        case StmtKind::If: {
            std::string out = "(if";
            for (const Branch& b : s.branches) {
                out += b.hasCondition ? " " + toSExpr(b.condition) : std::string(" else");
                out += " " + toSExpr(b.body);
            }
            return out + ")";
        }
    }
    return "?";
}

std::string toSExpr(const std::vector<Stmt>& body) {
    std::string out = "[";
    for (size_t i = 0; i < body.size(); ++i) {
        if (i) out += " ";
        out += toSExpr(body[i]);
    }
    return out + "]";
}

}  // namespace ash::script
