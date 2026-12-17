#include <string>
#include <variant>

#include <gtest/gtest.h>

#include "parser.hpp"

// Parser::parse runs the resolver, so these tests parse code and check the
// bindings it left on the syntax tree.

namespace {
    StringTable strings;

    Program parse (const char* code) {
        return Parser::parse (code, strings);
    }

    const VarAssign& var_at (const Block& block, std::size_t i) {
        return std::get<VarAssign> (block.at (i)->node);
    }

    // The Variable in `print (name)` at block[i]
    const Variable& printed_at (const Block& block, std::size_t i) {
        const auto& call = std::get<Call> (std::get<ExprStmt> (block.at (i)->node).expr->node);
        return std::get<Variable> (call.args.at (0)->node);
    }

    const Function& function_at (const Block& block, std::size_t i) {
        return std::get<Function> (var_at (block, i).init->node);
    }

    const Block& if_body (const Block& block, std::size_t i) {
        return std::get<If> (block.at (i)->node).branches.at (0).body;
    }

    bool is_global (const Binding& b) { return b.kind == Binding::global; }
    bool is_local (const Binding& b, uint32_t slot) { return b.kind == Binding::local && b.slot == slot; }
}

TEST (Resolver, TopLevelVarIsGlobal) {
    auto program = parse ("var x = 1 print (x)");
    EXPECT_TRUE (is_global (var_at (program, 0).binding));
    EXPECT_TRUE (is_global (printed_at (program, 1).binding));
}

TEST (Resolver, UndeclaredNamesAreGlobal) {
    auto program = parse ("print (later)");
    EXPECT_TRUE (is_global (printed_at (program, 0).binding));
    // the callee, `print`, is a global too
    const auto& call = std::get<Call> (std::get<ExprStmt> (program[0]->node).expr->node);
    EXPECT_TRUE (is_global (std::get<Variable> (call.callee->node).binding));
}

TEST (Resolver, VarInATopLevelBlockIsLocal) {
    auto program = parse ("if true then var a = 1 var b = 2 print (a) print (b) end");
    const auto& body = if_body (program, 0);
    EXPECT_TRUE (is_local (var_at (body, 0).binding, 0));
    EXPECT_TRUE (is_local (var_at (body, 1).binding, 1));
    EXPECT_TRUE (is_local (printed_at (body, 2).binding, 0));
    EXPECT_TRUE (is_local (printed_at (body, 3).binding, 1));
}

TEST (Resolver, LocalEndsWithItsBlock) {
    auto program = parse ("if true then var a = 1 end print (a)");
    EXPECT_TRUE (is_global (printed_at (program, 1).binding));
}

TEST (Resolver, LocalShadowsGlobal) {
    auto program = parse ("var x = 1 if true then var x = 2 print (x) end print (x)");
    EXPECT_TRUE (is_local (printed_at (if_body (program, 1), 1).binding, 0));
    EXPECT_TRUE (is_global (printed_at (program, 2).binding));
}

TEST (Resolver, InitializerSeesTheOuterVariable) {
    // in `var x = x + 1`, the right-hand x is declared outside
    auto program = parse ("function f (x) if true then var x = x + 1 end end");
    const auto& body  = if_body (function_at (program, 0).body, 0);
    const auto& init  = std::get<Binary> (var_at (body, 0).init->node);
    EXPECT_TRUE (is_local (std::get<Variable> (init.lhs->node).binding, 0));   // the parameter
    EXPECT_TRUE (is_local (var_at (body, 0).binding, 1));                     // the new x
}

TEST (Resolver, RedeclarationInTheSameScopeWins) {
    auto program = parse ("function f () var a = 1 var a = 2 print (a) end");
    const auto& body = function_at (program, 0).body;
    EXPECT_TRUE (is_local (var_at (body, 0).binding, 0));
    EXPECT_TRUE (is_local (var_at (body, 1).binding, 1));
    EXPECT_TRUE (is_local (printed_at (body, 2).binding, 1));
}

TEST (Resolver, ParametersTakeTheFirstSlots) {
    auto program = parse ("function f (a, b) var c = 1 print (b) print (c) end");
    const auto& f = function_at (program, 0);
    EXPECT_EQ (f.frame_size, 3u);
    EXPECT_TRUE (is_local (var_at (f.body, 0).binding, 2));
    EXPECT_TRUE (is_local (printed_at (f.body, 1).binding, 1));
    EXPECT_TRUE (is_local (printed_at (f.body, 2).binding, 2));
}

TEST (Resolver, FunctionNameAtTopLevelIsGlobal) {
    auto program = parse ("function f () end");
    EXPECT_TRUE (is_global (var_at (program, 0).binding));
}

TEST (Resolver, FunctionInsideAFunctionIsLocal) {
    auto program = parse ("function outer () function inner () end inner () end");
    const auto& outer = function_at (program, 0);
    EXPECT_TRUE (is_local (var_at (outer.body, 0).binding, 0));
    const auto& call = std::get<Call> (std::get<ExprStmt> (outer.body[1]->node).expr->node);
    EXPECT_TRUE (is_local (std::get<Variable> (call.callee->node).binding, 0));
}

TEST (Resolver, FunctionDoesntSeeTheEnclosingFunctionsLocals) {
    // Until closures: a nested function sees its own locals and the globals only
    auto program = parse ("function outer (x) var y = 1 var f = function () print (x) print (y) end end");
    const auto& outer = function_at (program, 0);
    const auto& inner = std::get<Function> (var_at (outer.body, 1).init->node);
    EXPECT_TRUE (is_global (printed_at (inner.body, 0).binding));
    EXPECT_TRUE (is_global (printed_at (inner.body, 1).binding));
}

TEST (Resolver, FunctionDoesntSeeTopLevelBlockLocals) {
    auto program = parse ("if true then var secret = 1 function show () print (secret) end end");
    const auto& body = if_body (program, 0);
    const auto& show = function_at (body, 1);
    EXPECT_TRUE (is_global (printed_at (show.body, 0).binding));
}

TEST (Resolver, SiblingBlocksReuseSlots) {
    auto program = parse ("function f () if a then var x = 1 var y = 2 end if b then var z = 3 end end");
    const auto& f = function_at (program, 0);
    EXPECT_TRUE (is_local (var_at (if_body (f.body, 0), 1).binding, 1));
    EXPECT_TRUE (is_local (var_at (if_body (f.body, 1), 0).binding, 0));   // z reuses x's slot
    EXPECT_EQ (f.frame_size, 2u);                                           // never more than 2 at once
}

TEST (Resolver, NestedBlocksStackSlots) {
    auto program = parse ("function f () var a = 1 while a do var b = 2 if b then var c = 3 end end end");
    EXPECT_EQ (function_at (program, 0).frame_size, 3u);
}

TEST (Resolver, FrameSizeCountsParametersWithNoLocals) {
    auto program = parse ("function f (a, b, c) return a end function g () end");
    EXPECT_EQ (function_at (program, 0).frame_size, 3u);
    EXPECT_EQ (function_at (program, 1).frame_size, 0u);
}

TEST (Resolver, AssignmentsAreResolved) {
    auto program = parse ("var g = 0 function f (p) var l = 1 p = 2 l = 3 g = 4 end");
    const auto& f = function_at (program, 1);
    EXPECT_TRUE (is_local (std::get<Assign> (f.body[1]->node).binding, 0));
    EXPECT_TRUE (is_local (std::get<Assign> (f.body[2]->node).binding, 1));
    EXPECT_TRUE (is_global (std::get<Assign> (f.body[3]->node).binding));
}

TEST (Resolver, VariablesInsideExpressionsAreResolved) {
    auto program = parse ("function f (t, k) return { t[k], x = t.y, [k] = -t } end");
    const auto& f    = function_at (program, 0);
    const auto& ctor = std::get<TableConstructor> (std::get<Return> (f.body[0]->node).value->node);
    const auto& idx  = std::get<Index> (ctor.entries[0].value->node);
    EXPECT_TRUE (is_local (std::get<Variable> (idx.object->node).binding, 0));
    EXPECT_TRUE (is_local (std::get<Variable> (idx.key->node).binding, 1));
    EXPECT_TRUE (is_local (std::get<Variable> (ctor.entries[2].key->node).binding, 1));
}

TEST (Resolver, ParseExpressionResolvesFunctions) {
    auto expr = Parser::parse_expression ("function (a, b) return b end", strings);
    const auto& f = std::get<Function> (expr->node);
    EXPECT_EQ (f.frame_size, 2u);
    const auto& r = std::get<Return> (f.body[0]->node);
    EXPECT_TRUE (is_local (std::get<Variable> (r.value->node).binding, 1));
}
