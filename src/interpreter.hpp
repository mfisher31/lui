#pragma once

#include <iostream>
#include <stdexcept>
#include <unordered_map>
#include <variant>

#include "syntaxtree.hpp"

class Interpreter {
public:
    explicit Interpreter (std::ostream& out = std::cout)
        : _out (out) {}

    void run (const Program& program) {
        for (const auto& stmt : program)
            execute (*stmt);
    }

    void execute (const Stmt& stmt) {
        std::visit (*this, stmt.node);
    }

    double evaluate (const Expr& expr) {
        return std::visit (*this, expr.node);
    }

    // Statements

    void operator() (const Print& p) {
        _out << evaluate (*p.expr) << std::endl;
    }

    void operator() (const If&) { throw std::runtime_error ("if: not implemented"); }
    void operator() (const For&) { throw std::runtime_error ("for: not implemented"); }
    void operator() (const Return&) { throw std::runtime_error ("return: not implemented"); }
    void operator() (const VarAssign& va) {
        _vars[va.name] = evaluate (*va.init);
    }

    // Expressions
    double operator() (const Variable& var) {
        auto it = _vars.find (var.name);
        if (it == _vars.end())
            throw std::runtime_error ("undefined variable '" + var.name + "'");
        return it->second;
    }

    double operator() (const Number& n) {
        return n.value;
    }

    double operator() (const Unary&) {
        return 0.0; // parser doesn't make these yet
    }

    double operator() (const Binary& b) {
        double l = evaluate (*b.lhs);
        double r = evaluate (*b.rhs);

        switch (b.op) {
            case '+':
                return l + r;
            case '-':
                return l - r;
            case '*':
                return l * r;
            case '/':
                return l / r;
        }
        throw std::runtime_error ("unknown operator");
    }

private:
    std::ostream& _out;
    std::unordered_map<std::string, double> _vars;
};
