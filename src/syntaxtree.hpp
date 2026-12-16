#pragma once

#include <memory>
#include <variant>
#include <vector>

struct Expr;
using ExprPtr = std::unique_ptr<Expr>;

struct Number {
    double value {0.0};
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

using ExprNode = std::variant<Number, Unary, Binary>;

struct Expr {
    ExprNode node;
};

template<class Nd>
ExprPtr make_expr(Nd&& node) {
    return std::make_unique<Expr> (Expr { 
        std::forward<Nd> (node)
    });
}

struct Stmt;
using StmtPtr = std::unique_ptr<Stmt>;

struct If {};
struct For {};
struct Return {};
struct ExprStmt {};

// Temporary: replaced by a built-in print() function once functions exist
struct Print {
    ExprPtr expr;
};

using StmtNode = std::variant<If, For, Return, Print>;

struct Stmt {
    StmtNode node;
};

template<class Nd>
StmtPtr make_stmt(Nd&& node) {
    return std::make_unique<Stmt> (Stmt {
        std::forward<Nd> (node)
    });
}

using Program = std::vector<StmtPtr>;
