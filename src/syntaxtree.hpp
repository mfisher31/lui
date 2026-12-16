#pragma once

#include <memory>
#include <variant>
#include <vector>

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

struct Number {
    double value { 0.0 };
};

struct Unary {
    char op;
    ExprPtr operand;
};

struct Binary {
    ExprPtr lhs;
    char op;
    ExprPtr rhs;
};

struct Variable {
    std::string name;
};

using ExprNode = std::variant<Number, Unary, Binary, Variable>;

struct Expr {
    ExprNode node;
};

template <class Nd, typename... Args>
ExprPtr make_expr (Args&&... args) {
    return std::make_unique<Expr> (Expr {
        Nd { std::forward<Args> (args)... } });
}

struct Stmt;
using StmtPtr = std::unique_ptr<Stmt>;

struct If {};
struct For {};
struct Return {};
struct ExprStmt {};
struct VarAssign {
    std::string name;
    ExprPtr init;
};

// Temporary: replaced by a built-in print() function once functions exist
struct Print {
    ExprPtr expr;
};

using StmtNode = std::variant<If, For, Return, VarAssign, Print>;

struct Stmt {
    StmtNode node;
};

template <class Nd, typename... Args>
StmtPtr make_stmt (Args&&... args) {
    Nd node { std::forward<Args> (args)... };
    return std::make_unique<Stmt> (Stmt {
        std::move (node) });
}

using Program = std::vector<StmtPtr>;
