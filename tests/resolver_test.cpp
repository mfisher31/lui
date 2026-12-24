// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <string>
#include <variant>

#include <gtest/gtest.h>

#include "parser.hpp"
#include "resolver.hpp"

using namespace lui;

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
    auto program = parse ("function f() var a = 1 var a = 2 print (a) end");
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
    auto program = parse ("function f() end");
    EXPECT_TRUE (is_global (var_at (program, 0).binding));
}

TEST (Resolver, FunctionInsideAFunctionIsLocal) {
    auto program = parse ("function outer() function inner() end inner() end");
    const auto& outer = function_at (program, 0);
    EXPECT_TRUE (is_local (var_at (outer.body, 0).binding, 0));
    const auto& call = std::get<Call> (std::get<ExprStmt> (outer.body[1]->node).expr->node);
    EXPECT_TRUE (is_local (std::get<Variable> (call.callee->node).binding, 0));
}

TEST (Resolver, SiblingBlocksReuseSlots) {
    auto program = parse ("function f() if a then var x = 1 var y = 2 end if b then var z = 3 end end");
    const auto& f = function_at (program, 0);
    EXPECT_TRUE (is_local (var_at (if_body (f.body, 0), 1).binding, 1));
    EXPECT_TRUE (is_local (var_at (if_body (f.body, 1), 0).binding, 0));   // z reuses x's slot
    EXPECT_EQ (f.frame_size, 2u);                                           // never more than 2 at once
}

TEST (Resolver, NestedBlocksStackSlots) {
    auto program = parse ("function f() var a = 1 while a do var b = 2 if b then var c = 3 end end end");
    EXPECT_EQ (function_at (program, 0).frame_size, 3u);
}

TEST (Resolver, FrameSizeCountsParametersWithNoLocals) {
    auto program = parse ("function f (a, b, c) return a end function g() end");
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

// ---------------------------------------------------------------------------
// Captures

namespace {
    bool is_kind (const Binding& b, Binding::Kind kind, uint32_t slot) { return b.kind == kind && b.slot == slot; }
    bool is_from (const Capture& c, Capture::From from, uint32_t slot) { return c.from == from && c.slot == slot; }

    // Whether the variable `x`, declared first in the body of a function, gets a cell
    bool x_needs_cell (const std::string& body) {
        auto program = parse (("function f() var x = 0 " + body + " end").c_str());
        return var_at (function_at (program, 0).body, 0).binding.kind == Binding::local_cell;
    }
}

TEST (Resolver, FunctionCapturesTheLocalsAroundIt) {
    auto program = parse ("function outer (x) var y = 1 var f = function() print (y) print (x) print (y) end end");
    const auto& outer = function_at (program, 0);
    const auto& inner = function_at (outer.body, 1);
    ASSERT_EQ (inner.captures.size(), 2u);   // y once, although it's used twice
    EXPECT_TRUE (is_from (inner.captures[0], Capture::local, 1));
    EXPECT_TRUE (is_from (inner.captures[1], Capture::local, 0));
    EXPECT_TRUE (is_kind (printed_at (inner.body, 0).binding, Binding::capture, 0));
    EXPECT_TRUE (is_kind (printed_at (inner.body, 1).binding, Binding::capture, 1));
    EXPECT_TRUE (is_kind (printed_at (inner.body, 2).binding, Binding::capture, 0));
    EXPECT_TRUE (outer.captures.empty());
}

TEST (Resolver, FunctionCapturesTopLevelBlockLocals) {
    auto program = parse ("if true then var secret = 1 function show() print (secret) end end");
    const auto& show = function_at (if_body (program, 0), 1);
    EXPECT_TRUE (is_kind (printed_at (show.body, 0).binding, Binding::capture, 0));
}

TEST (Resolver, GlobalsAreNotCaptured) {
    auto program = parse ("var g = 1 function f() return function() g = g + 1 end end");
    const auto& f = function_at (program, 1);
    EXPECT_TRUE (std::get<Function> (std::get<Return> (f.body[0]->node).value->node).captures.empty());
}

TEST (Resolver, CapturesAreHandedDownThroughFunctionsBetween) {
    auto program = parse ("function a (x) var b = function() var c = function() print (x) end end end");
    const auto& b = function_at (function_at (program, 0).body, 0);
    const auto& c = function_at (b.body, 0);
    ASSERT_EQ (b.captures.size(), 1u);
    EXPECT_TRUE (is_from (b.captures[0], Capture::local, 0));
    ASSERT_EQ (c.captures.size(), 1u);
    EXPECT_TRUE (is_from (c.captures[0], Capture::capture, 0));
}

TEST (Resolver, ParameterOrLocalShadowsACapture) {
    auto program = parse ("function f (x, y) var g = function (x) var y = x print (y) end end");
    EXPECT_TRUE (function_at (function_at (program, 0).body, 0).captures.empty());
}

TEST (Resolver, UnchangingCaptureIsCopied) {
    EXPECT_FALSE (x_needs_cell ("var g = function() return x end"));
    EXPECT_FALSE (x_needs_cell ("var g = function() return x end g()"));
    EXPECT_FALSE (x_needs_cell ("while a do var g = function() return x end end"));
}

TEST (Resolver, ChangesBeforeTheCaptureDontNeedACell) {
    EXPECT_FALSE (x_needs_cell ("x = 1 var g = function() return x end"));
    EXPECT_FALSE (x_needs_cell ("while x < 5 do x = x + 1 end return function() return x end"));
}

TEST (Resolver, VariableThatIsNeverCapturedHasNoCell) {
    EXPECT_FALSE (x_needs_cell ("x = 1 while x < 5 do x = x + 1 end"));
}

TEST (Resolver, ChangesAfterTheCaptureNeedACell) {
    EXPECT_TRUE (x_needs_cell ("var g = function() return x end x = 1"));
    EXPECT_TRUE (x_needs_cell ("x = function() return x end"));
    EXPECT_TRUE (x_needs_cell ("var g = function() return x end if a then x = 1 end"));
}

TEST (Resolver, ChangesInsideAFunctionNeedACell) {
    EXPECT_TRUE (x_needs_cell ("var g = function() x = 1 end"));
    EXPECT_TRUE (x_needs_cell ("var g = function() return function() x = x + 1 end end"));
}

TEST (Resolver, ChangesInALoopThatCapturesNeedACell) {
    EXPECT_TRUE (x_needs_cell ("while a do x = x + 1 var g = function() return x end end"));
    EXPECT_TRUE (x_needs_cell ("while (function() return x end) () < 3 do x = x + 1 end"));
}

TEST (Resolver, LoopVariableIsNewOnEachPassSoItsCopied) {
    auto program = parse ("function f() while a do var x = 0 x = 1 var g = function() return x end end end");
    const auto& loop = std::get<While> (function_at (program, 0).body[0]->node);
    EXPECT_EQ (var_at (loop.body, 0).binding.kind, Binding::local);
}

TEST (Resolver, EveryUseOfACellKnowsIt) {
    auto program = parse ("function f (x) print (x) var g = function() x = 1 print (x) end print (x) end");
    const auto& f = function_at (program, 0);
    const auto& g = function_at (f.body, 1);
    EXPECT_EQ (f.cell_params, std::vector<uint32_t> { 0 });
    EXPECT_TRUE (is_kind (printed_at (f.body, 0).binding, Binding::local_cell, 0));
    EXPECT_TRUE (is_kind (std::get<Assign> (g.body[0]->node).binding, Binding::capture_cell, 0));
    EXPECT_TRUE (is_kind (printed_at (g.body, 1).binding, Binding::capture_cell, 0));
    EXPECT_TRUE (is_kind (printed_at (f.body, 2).binding, Binding::local_cell, 0));
}

TEST (Resolver, LocalFunctionCapturesItself) {
    auto program = parse ("function f() var a = 1 function g() g() end end");
    const auto& g = function_at (function_at (program, 0).body, 1);
    ASSERT_EQ (g.captures.size(), 1u);
    EXPECT_TRUE (is_from (g.captures[0], Capture::itself, 0));
}

TEST (Resolver, ReassignedLocalFunctionCapturesItsCell) {
    auto program = parse ("function f() function g() g() end g = nil end");
    const auto& body = function_at (program, 0).body;
    EXPECT_TRUE (is_from (function_at (body, 0).captures[0], Capture::local, 0));
    EXPECT_EQ (var_at (body, 0).binding.kind, Binding::local_cell);
}

TEST (Resolver, VarFunctionDoesntSeeItsOwnName) {
    auto program = parse ("function f() var g = function() g() end end");
    EXPECT_TRUE (function_at (function_at (program, 0).body, 0).captures.empty());
}

TEST (Resolver, ProgramFrameSizeCountsBlockLocals) {
    EXPECT_EQ (parse ("var g = 1").frame_size, 0u);
    EXPECT_EQ (parse ("if true then var a = 1 var b = 2 end if true then var c = 3 end").frame_size, 2u);
}

// ---------------------------------------------------------------------------
// Classes

namespace {
    const ClassDecl& class_at (const Block& block, std::size_t i) {
        return std::get<ClassDecl> (block.at (i)->node);
    }

    const Function& method (const ClassDecl& node, std::size_t i) {
        return std::get<Function> (node.methods.at (i).function->node);
    }

    // A module resolved on its own, and the modules and built-ins a script
    // that imports it resolves against
    struct Loaded {
        std::unordered_map<std::string, resolver::Module> modules;
        std::unordered_set<std::string> builtins;
        resolver::Context context { modules, builtins };

        void load (const std::string& name, Program& program) {
            modules.emplace (name, resolver::resolve_module (program, name, context));
        }
    };
}

TEST (Resolver, SelfIsAMethodsFirstParameter) {
    auto program    = parse ("class C x: int = 0 function f(): int return self.x end end");
    const auto& f   = method (class_at (program, 0), 0);
    const auto& ret = std::get<Return> (f.body.at (0)->node);
    EXPECT_TRUE (is_local (std::get<Variable> (std::get<Index> (ret.value->node).object->node).binding, 0));
    EXPECT_EQ (f.frame_size, 1u);
}

TEST (Resolver, AFunctionInAMethodCapturesSelf) {
    auto program  = parse ("class C x: int = 0 function f() var g = function(): int return self.x end end end");
    const auto& g = function_at (method (class_at (program, 0), 0).body, 0);
    ASSERT_EQ (g.captures.size(), 1u);
    EXPECT_EQ (g.captures[0].from, Capture::local);
    EXPECT_EQ (g.captures[0].slot, 0u);
}

TEST (Resolver, AStartingValueSeesOnlyGlobals) {
    auto program = parse ("if true then var local = 1 end class C x: int = local y: () -> int = function(): int return x end end");
    const auto& node = class_at (program, 1);
    EXPECT_TRUE (is_global (std::get<Variable> (node.fields[0].value->node).binding));
    EXPECT_TRUE (std::get<Function> (node.fields[1].value->node).captures.empty());
}

TEST (Resolver, AModulesClassHasTheModulesName) {
    Loaded loaded;
    auto trees = Parser::syntax ("export class Node children: [Node] = {} function add (child: Node) end end class Hidden end", strings);
    loaded.load ("trees", trees);
    const auto& node = class_at (trees, 0);
    EXPECT_EQ (node.name, "trees.Node");
    EXPECT_EQ (node.fields[0].type.items[0].name, "trees.Node");
    EXPECT_EQ (method (node, 0).arg_types[0]->name, "trees.Node"); // self
    EXPECT_EQ (method (node, 0).arg_types[1]->name, "trees.Node");
    EXPECT_EQ (class_at (trees, 1).name, "trees.Hidden");

    // An exported class is a type, and the value called to make one
    const auto& module = loaded.modules.at ("trees");
    EXPECT_EQ (module.types.at ("Node"), "trees.Node");
    EXPECT_EQ (module.values.at ("Node"), "trees.Node");
    EXPECT_FALSE (module.types.contains ("Hidden"));
    EXPECT_FALSE (module.values.contains ("Hidden"));
}

TEST (Resolver, AnImportedClassIsATypeAndAValue) {
    Loaded loaded;
    auto trees = Parser::syntax ("export class Node end", strings);
    loaded.load ("trees", trees);

    resolver::Imports imports;
    auto from = Parser::syntax ("from trees import Node var n: Node = Node()", strings);
    resolver::resolve (from, imports, loaded.context);
    const auto& var = var_at (from, 1);
    EXPECT_EQ (var.type->name, "trees.Node");
    EXPECT_EQ (std::get<Variable> (std::get<Call> (var.init->node).callee->node).name, "trees.Node");

    auto through = Parser::syntax ("import trees var n: trees.Node = trees.Node()", strings);
    resolver::resolve (through, imports, loaded.context);
    const auto& other = var_at (through, 1);
    EXPECT_EQ (other.type->name, "trees.Node");
    EXPECT_EQ (std::get<Variable> (std::get<Call> (other.init->node).callee->node).name, "trees.Node");
}

// super.f() calls a method on self, so its object is self's slot, and a
// function written in a method captures it
TEST (Resolver, SuperIsCalledOnSelf) {
    auto program    = parse ("class B function f(): int return 1 end end class C : B function g(): int return super.f() end function h() var k = function(): int return super.f() end end end");
    const auto& g   = method (class_at (program, 1), 0);
    const auto& ret = std::get<Return> (g.body.at (0)->node);
    const auto& callee = std::get<Index> (std::get<Call> (ret.value->node).callee->node);
    EXPECT_TRUE (is_local (std::get<Variable> (callee.object->node).binding, 0));
    const auto& k = function_at (method (class_at (program, 1), 1).body, 0);
    ASSERT_EQ (k.captures.size(), 1u);
    EXPECT_EQ (k.captures[0].slot, 0u);
}

// A base class's name is resolved as any type's: in a module it gets the
// module's name, and in a file that imports it, it's the module's class
TEST (Resolver, ABaseClassIsResolvedAsAType) {
    Loaded loaded;
    auto shapes = Parser::syntax ("export class Shape end class Circle : Shape end", strings);
    loaded.load ("shapes", shapes);
    ASSERT_NE (class_at (shapes, 1).base, nullptr);
    EXPECT_EQ (class_at (shapes, 1).base->name, "shapes.Shape");

    resolver::Imports imports;
    auto through = Parser::syntax ("import shapes class Square : shapes.Shape end", strings);
    resolver::resolve (through, imports, loaded.context);
    EXPECT_EQ (class_at (through, 1).base->name, "shapes.Shape");

    auto from = Parser::syntax ("from shapes import Shape class Square : Shape end", strings);
    resolver::resolve (from, imports, loaded.context);
    EXPECT_EQ (class_at (from, 1).base->name, "shapes.Shape");
}

// An interface's name is a type with its module's name, in its signatures
// too, and other files use it through import or from ... import
TEST (Resolver, AnInterfaceHasItsModulesName) {
    Loaded loaded;
    auto timing = Parser::syntax ("export type Tick = int export interface Clock function now(): Tick function sub(): Clock end interface Hidden end", strings);
    loaded.load ("timing", timing);
    const auto& clock = std::get<InterfaceDecl> (timing[1]->node);
    EXPECT_EQ (clock.name, "timing.Clock");
    EXPECT_EQ (clock.methods[0].type.items[0].name, "timing.Tick");
    EXPECT_EQ (clock.methods[1].type.items[0].name, "timing.Clock");

    resolver::Imports imports;
    auto through = Parser::syntax ("import timing class Fake : timing.Clock end function f (c: timing.Clock) end", strings);
    resolver::resolve (through, imports, loaded.context);
    EXPECT_EQ (class_at (through, 1).base->name, "timing.Clock");

    auto from = Parser::syntax ("from timing import Clock class Fake : Base, Clock end", strings);
    resolver::resolve (from, imports, loaded.context);
    ASSERT_EQ (class_at (from, 1).interfaces.size(), 1u);
    EXPECT_EQ (class_at (from, 1).interfaces[0].name, "timing.Clock");
}

TEST (Resolver, InterfaceErrors) {
    Loaded loaded;
    auto timing = Parser::syntax ("export interface Clock function now(): double end interface Hidden end", strings);
    loaded.load ("timing", timing);
    const auto error = [&] (const char* source) {
        resolver::Imports imports;
        auto program = Parser::syntax (source, strings);
        try {
            resolver::resolve (program, imports, loaded.context);
        } catch (const std::runtime_error& e) {
            return std::string (e.what());
        }
        return std::string();
    };
    EXPECT_EQ (error ("from timing import Clock interface Clock end"), "error:1:26 'Clock' is already imported");
    EXPECT_EQ (error ("from timing import Hidden"), "error:1:20 module timing doesn't export 'Hidden'");
    EXPECT_EQ (error ("import timing var c = timing.Clock"), "error:1:29 'Clock' is a type in module timing, not a value");
}

TEST (Resolver, AsResolvesItsClass) {
    Loaded loaded;
    auto shapes = Parser::syntax ("export class Shape end export class Circle : Shape end function f (s: Shape): bool return s as Circle != nil end", strings);
    loaded.load ("shapes", shapes);
    const auto conversion = [] (const Block& program, std::size_t at) -> const Conversion& {
        const auto& f = std::get<Function> (std::get<VarAssign> (program[at]->node).init->node);
        return std::get<Conversion> (std::get<Binary> (std::get<Return> (f.body[0]->node).value->node).lhs->node);
    };
    EXPECT_EQ (conversion (shapes, 2).type->name, "shapes.Circle");

    resolver::Imports imports;
    auto through = Parser::syntax ("import shapes function g (s: shapes.Shape): bool return s as shapes.Circle != nil end", strings);
    resolver::resolve (through, imports, loaded.context);
    EXPECT_EQ (conversion (through, 1).type->name, "shapes.Circle");

    auto from = Parser::syntax ("from shapes import Shape, Circle function g (s: Shape): bool return s as Circle != nil end", strings);
    resolver::resolve (from, imports, loaded.context);
    EXPECT_EQ (conversion (from, 1).type->name, "shapes.Circle");
}

TEST (Resolver, AClassCantHaveAnImportsName) {
    Loaded loaded;
    auto trees = Parser::syntax ("export class Node end", strings);
    loaded.load ("trees", trees);
    resolver::Imports imports;
    auto program = Parser::syntax ("from trees import Node class Node end", strings);
    try {
        resolver::resolve (program, imports, loaded.context);
        FAIL() << "a class with an import's name resolved";
    } catch (const std::runtime_error& e) {
        EXPECT_STREQ (e.what(), "error:1:24 'Node' is already imported");
    }
}
