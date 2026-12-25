// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "checker.hpp"
#include "parser.hpp"
#include "stateimpl.hpp"
#include "types.hpp"

using namespace lui;

namespace {
    // Runs each program in turn on one state, and returns what they printed,
    // with each error's message on its own line
    std::string run (std::initializer_list<std::string_view> codes) {
        std::ostringstream out;
        State state;
        state.set_output (out);
        for (const auto code : codes) {
            try {
                impl (state).run (code);
            } catch (const std::runtime_error& e) {
                out << e.what() << "\n";
            }
        }
        return out.str();
    }

    std::string run (std::string_view code) { return run ({ code }); }

    // The type of an expression, as error messages write it
    std::string type_of (std::string_view expression, std::string_view setup = "") {
        State state;
        auto& s = impl (state);
        s.run (setup);
        const auto expr = Parser::parse_expression (expression, s.strings());
        return TypeTable::describe (checker::check (*expr, s.types, s.type_globals));
    }
}

// ---------------------------------------------------------------------------
// Types

TEST (Checker, SameTypesAreTheSameObject) {
    TypeTable types;
    EXPECT_EQ (types.array (types.integer()), types.array (types.integer()));
    EXPECT_EQ (types.function ({ types.real() }, types.none()), types.function ({ types.real() }, types.none()));
    EXPECT_NE (types.array (types.integer()), types.array (types.real()));
}

TEST (Checker, AnOptionalOfAnOptionalIsTheOptional) {
    TypeTable types;
    EXPECT_EQ (types.optional (types.optional (types.string())), types.optional (types.string()));
}

TEST (Checker, TypesAreWrittenAsInCode) {
    TypeTable types;
    EXPECT_EQ (TypeTable::describe (types.optional (types.integer())), "int?");
    EXPECT_EQ (TypeTable::describe (types.array (types.real())), "[double]");
    EXPECT_EQ (TypeTable::describe (types.map (types.string(), types.integer())), "[string: int]");
    EXPECT_EQ (TypeTable::describe (types.function ({ types.integer(), types.boolean() }, types.string())), "(int, bool) -> string");
    EXPECT_EQ (TypeTable::describe (types.function ({}, types.none())), "() -> ()");
}

TEST (Checker, RecordFieldsAreKeptInOrderOfName) {
    TypeTable types;
    const auto a = types.record ({ { "on", types.boolean() }, { "freq", types.real() } });
    const auto b = types.record ({ { "freq", types.real() }, { "on", types.boolean() } });
    EXPECT_EQ (a, b);
    EXPECT_EQ (TypeTable::describe (a), "{ freq: double, on: bool }");
}

TEST (Checker, ANamedRecordCanHoldItself) {
    TypeTable types;
    const auto node     = types.declare_record ("Node");
    const auto children = types.array (node);
    types.define_record (node, { { "value", types.integer() }, { "children", children } });
    EXPECT_TRUE (node->complete);
    EXPECT_EQ (node->fields, (std::vector<std::string> { "children", "value" }));
    EXPECT_EQ (node->items[0], children);
    EXPECT_EQ (TypeTable::describe (node), "Node");
    EXPECT_EQ (TypeTable::describe (children), "[Node]");
    EXPECT_EQ (types.declare_record ("Node"), node);
}

TEST (Checker, ANamedRecordMatchesOnlyItself) {
    TypeTable types;
    const auto named = types.declare_record ("Point");
    types.define_record (named, { { "x", types.integer() } });
    EXPECT_NE (named, types.record ({ { "x", types.integer() } }));
}

TEST (Checker, OnlyADeclaredTypesFieldsAreFilledIn) {
    TypeTable types;
    const auto node = types.declare_record ("Node");
    types.define_record (node, { { "a", types.integer() } });
    types.define_record (node, { { "b", types.integer() } });
    EXPECT_EQ (node->fields, (std::vector<std::string> { "b" }));
    EXPECT_THROW (types.define_record (types.record ({}), {}), std::logic_error);
}

TEST (Checker, AStructCanPointToItself) {
    TypeTable types;
    const auto node = types.declare_c_struct ("Node");
    EXPECT_FALSE (node->complete);
    Type laid_out { Type::c_struct };
    laid_out.fields   = { "next" };
    laid_out.items    = { types.optional (types.pointer_to (node)) };
    laid_out.c_fields = { CType::same };
    laid_out.offsets  = { 0 };
    laid_out.length   = 8;
    laid_out.align    = 8;
    types.define_c_struct (node, std::move (laid_out));
    EXPECT_TRUE (node->complete);
    EXPECT_EQ (node->items[0]->items[0]->items[0], node);
    EXPECT_EQ (types.find_c_struct ("Node"), node);
}

// ---------------------------------------------------------------------------
// Inference and annotations

TEST (Checker, LiteralsHaveTheirTypes) {
    EXPECT_EQ (type_of ("1"), "int");
    EXPECT_EQ (type_of ("1.5"), "double");
    EXPECT_EQ (type_of ("true"), "bool");
    EXPECT_EQ (type_of ("\"a\""), "string");
    EXPECT_EQ (type_of ("1 / 2"), "double");
    EXPECT_EQ (type_of ("1 + 2.0"), "double");
    EXPECT_EQ (type_of ("\"a\" .. 1"), "string");
}

TEST (Checker, AVariableTakesItsInitializersType) {
    EXPECT_EQ (type_of ("x", "var x = 1"), "int");
    EXPECT_EQ (type_of ("f", "function f (a: int, b: double): bool return a < b end"), "(int, double) -> bool");
}

TEST (Checker, AnnotationsAreParsed) {
    EXPECT_EQ (type_of ("m", "var m: [string: int]? = nil"), "[string: int]?");
    EXPECT_EQ (type_of ("r", "var r: { on: bool, freq: double }? = nil"), "{ freq: double, on: bool }?");
    EXPECT_EQ (type_of ("a", "var a: [[int]]? = nil"), "[[int]]?");
    // The arrow groups to the right: a function that returns a function
    EXPECT_EQ (type_of ("f", "var f: ((int) -> (int) -> int)? = nil"), "((int) -> (int) -> int)?");
    // A function that returns no value has() as its result
    EXPECT_EQ (type_of ("f", "function f (x: int) end"), "(int) -> ()");
    EXPECT_EQ (type_of ("f", "var f: (() -> ())? = nil"), "(() -> ())?");
    // Brackets alone group a type
    EXPECT_EQ (type_of ("x", "var x: (int) = 1"), "int");
}

TEST (Checker, StringFunctionsTakeStringsAndInts) {
    EXPECT_EQ (type_of ("s", "var s = substr (\"abc\", 0, 1)"), "string");
    EXPECT_EQ (type_of ("c", "var c = char (97)"), "string");
    EXPECT_EQ (type_of ("i", "var i = find (\"abc\", \"b\", 0) + byte (\"a\", 0) + next_char (\"a\", 0) + prev_char (\"a\", 1)"), "int");
    EXPECT_EQ (run ("print (substr (\"abc\", 0))"), "error:1:15 'substr' takes 3 arguments, not 2\n");
    EXPECT_EQ (run ("print (byte (1, 0))"), "error:1:14 argument 1 of 'byte' must be a string, not an int\n");
    EXPECT_EQ (run ("print (substr (\"abc\", 0.5, 1))"), "error:1:23 argument 2 of 'substr' must be an int, not a double\n");
    EXPECT_EQ (run ("var s: string? = nil print (find (s, \"a\", 0))"), "error:1:35 argument 1 of 'find' must be a string, not a string?: it might be nil, so check that it isn't first\n");

    // They're only called, and a top-level name can't be declared again with
    // theirs, though a local can have one
    EXPECT_EQ (run ("var f = substr"), "error:1:9 'substr' is a built-in function, so it can only be called\n");
    EXPECT_EQ (run ("function find (x: int): int return x end"), "error:1:1 'find' is already a built-in function, so it can't be declared again as a function (int) -> int\n");
    EXPECT_EQ (run ("function f() var find = 1 print (find) end f()"), "1\n");
}

TEST (Checker, NilNeedsAWrittenType) {
    EXPECT_EQ (run ("var x = nil"), "error:1:9 the type of 'x' can't be worked out from nil: write it, as in var x: string? = nil\n");
    EXPECT_EQ (run ("var x: string? = nil print (x)"), "nil\n");
}

TEST (Checker, OnlyAnOptionalHoldsNil) {
    EXPECT_EQ (run ("var a: [int] = nil"), "error:1:16 'a' is a value of type [int], so it can't hold nil\n");
}

TEST (Checker, NoValueIsOnlyAFunctionsResult) {
    EXPECT_EQ (run ("var x: () = 1"), "error:1:8 () means no value, and is only written as the result of a function type, as in (int) -> ()\n");
    EXPECT_EQ (run ("var f: (int, int) = 1"), "error:1:19 expected '->' and a result type after a function type's parameters, found '='\n");
}

TEST (Checker, UnknownTypeNames) {
    EXPECT_EQ (run ("var x: Unknown = 1"), "error:1:8 unknown type 'Unknown'\n");
}

// ---------------------------------------------------------------------------
// Ints and doubles

TEST (Checker, AnIntBecomesADoubleWhereOneIsExpected) {
    EXPECT_EQ (run ("var g: double = 1 print (g)"), "1.0\n");
    EXPECT_EQ (run ("var g: double = 0.5 g = 2 print (g)"), "2.0\n");
    EXPECT_EQ (run ("function half (x: double): double return x / 2 end print (half (3))"), "1.5\n");
    EXPECT_EQ (run ("function one(): double return 1 end print (one())"), "1.0\n");
    EXPECT_EQ (run ("var n: int? = 3 var d: double? = n print (d)"), "3.0\n");
}

TEST (Checker, AConditionalsBranchesGiveOneType) {
    EXPECT_EQ (type_of ("if true then 1 else 2"), "int");
    EXPECT_EQ (type_of ("if true then \"a\" elseif false then \"b\" else \"c\""), "string");
    EXPECT_EQ (run ("print (if true then 1 else \"a\")"), "error:1:8 both branches have to give the same type, not an int and a string\n");
    EXPECT_EQ (run ("print (if true then 1 else 0.5)"), "error:1:8 both branches have to give the same type, not an int and a double\n");
    EXPECT_EQ (run ("var n: int? = 3 print (if n then 1 else 2)"), "error:1:27 a condition must be a bool, not an int?: compare it with nil, as in x != nil\n");
}

TEST (Checker, AConditionalsBranchesFitTheTypeItsStoredAs) {
    EXPECT_EQ (run ("var g: double = if true then 0 else 0.5 print (g)"), "0.0\n");
    EXPECT_EQ (run ("function f (c: bool): double return if c then 1 else 0.5 end print (f (true), f (false))"), "1.0\t0.5\n");
    EXPECT_EQ (run ("var s: string? = if false then \"a\" else nil print (s)"), "nil\n");
    EXPECT_EQ (run ("var t: [int] = if true then {} else { 1, 2 } print (len (t))"), "0\n");
}

TEST (Checker, AConditionNarrowsEachBranch) {
    EXPECT_EQ (run ("function f (x: int?): int return if x != nil then x + 1 else 0 end print (f (4), f (nil))"), "5\t0\n");
    EXPECT_EQ (run ("function f (x: int?): int return if x == nil then 0 else x * 2 end print (f (4), f (nil))"), "8\t0\n");
}

TEST (Checker, ADoubleNeverBecomesAnInt) {
    EXPECT_EQ (run ("var steps: int = 2.5"), "error:1:18 'steps' is an int, so it can't hold a double\n");
    EXPECT_EQ (run ("function f(): int return 1.0 end"), "error:1:26 'f' returns an int, not a double\n");
}

// ---------------------------------------------------------------------------
// Functions and returns

TEST (Checker, EveryPathOfAFunctionWithAResultReturns) {
    EXPECT_EQ (run ("function f(): int if true then return 1 end end"),
               "error:1:15 'f' returns an int, but can reach its end without a return\n");
    EXPECT_EQ (run ("function f (x: int): int if x > 0 then return 1 else return 2 end end print (f (1))"), "1\n");
}

TEST (Checker, AnEndlessLoopNeedsNoReturnAfterIt) {
    EXPECT_EQ (run ("function f(): int var i = 0 while true do i++ if i == 3 then return i end end end print (f())"), "3\n");
    // A break can leave the loop, so a return is needed after it
    EXPECT_EQ (run ("function f(): int while true do break end end"),
               "error:1:15 'f' returns an int, but can reach its end without a return\n");
}

TEST (Checker, ReturnMatchesTheResultType) {
    EXPECT_EQ (run ("function f() return 1 end"), "error:1:21 'f' has no result type, so its return can't give a value\n");
    EXPECT_EQ (run ("function f(): int return end"), "error:1:19 return needs a value: 'f' returns an int\n");
    EXPECT_EQ (run ("function f(): int return \"a\" end"), "error:1:26 'f' returns an int, not a string\n");
}

TEST (Checker, ParametersNeedTypes) {
    EXPECT_EQ (run ("function f (a) end"), "error:1:1 parameter 'a' needs a type, as in a: int\n");
}

TEST (Checker, FunctionValuesMatchExactly) {
    EXPECT_EQ (run ("var f: (int) -> int = function (x: int): double return 1.5 end"),
               "error:1:23 'f' is a function (int) -> int, so it can't hold a function (int) -> double\n");
}

TEST (Checker, BreakOnlyInALoop) {
    EXPECT_EQ (run ("break"), "error:1:1 'break' outside a loop\n");
    // A function's body is outside the loop it's written in
    EXPECT_EQ (run ("while true do function f() break end end"), "error:1:28 'break' outside a loop\n");
}

// ---------------------------------------------------------------------------
// Narrowing optionals

TEST (Checker, AnOptionalIsKnownAfterATestForNil) {
    EXPECT_EQ (run ("function f (x: int?) if x != nil then print (x + 1) end end f (4) f (nil)"), "5\n");
    EXPECT_EQ (run ("function f (x: int?) if x == nil then print (\"none\") else print (x + 1) end end f (nil) f (1)"), "none\n2\n");
}

TEST (Checker, NarrowingFollowsAndAndOr) {
    EXPECT_EQ (run ("function f (x: int?): bool return x != nil and x > 3 end print (f (5), f (nil))"), "true\tfalse\n");
    EXPECT_EQ (run ("function f (x: int?): bool return x == nil or x > 3 end print (f (1), f (nil))"), "false\ttrue\n");
    EXPECT_EQ (run ("function f (x: int?) if not (x == nil) then print (x * 2) end end f (4)"), "8\n");
}

TEST (Checker, AnEarlyReturnNarrowsTheRest) {
    EXPECT_EQ (run ("function f (x: int?): int if x == nil then return 0 end return x * 2 end print (f (4), f (nil))"), "8\t0\n");
}

TEST (Checker, AssigningTheVariableStopsNarrowing) {
    EXPECT_EQ (run ("function f (x: int?) if x != nil then x = nil print (x + 1) end end"),
               "error:1:56 '+' needs two numbers, not an int? and an int\n");
}

TEST (Checker, GlobalsAndCapturedLocalsAreNarrowed) {
    EXPECT_EQ (run ("var x: int? = 5 if x != nil then print (x + 1) end"), "6\n");
    EXPECT_EQ (run ("var x: int? = 5 if x == nil then x = 0 end print (x)"), "5\n");
    EXPECT_EQ (run ("function f (x: int?) var clear = function() x = nil end if x != nil then print (x + 1) end end f (1)"), "2\n");
}

TEST (Checker, ACallEndsTheNarrowingOfWhatAFunctionCanChange) {
    // reset could set x to nil, so after the call x is optional again
    EXPECT_EQ (run ("var x: int? = 5 function reset() x = nil end if x != nil then reset() print (x + 1) end"),
               "error:1:80 '+' needs two numbers, not an int? and an int\n");
    EXPECT_EQ (run ("function f (x: int?) var clear = function() x = nil end if x != nil then clear() print (x + 1) end end"),
               "error:1:91 '+' needs two numbers, not an int? and an int\n");
    // Arguments are evaluated before the call, so they're still narrowed
    EXPECT_EQ (run ("var x: int? = 5 function show (n: int) print (n) end if x != nil then show (x + 1) end"), "6\n");
    // print can't change a variable
    EXPECT_EQ (run ("var x: int? = 5 if x != nil then print (x) print (x + 1) end"), "5\n6\n");
    // A local outside a cell can't be changed by a call
    EXPECT_EQ (run ("function g() end function f (x: int?) if x != nil then g() print (x + 1) end end f (1)"), "2\n");
}

TEST (Checker, ALoopWithACallDoesntKeepNarrowingFromBeforeIt) {
    // On the second pass, tick has already run
    EXPECT_EQ (run ("var x: int? = 5 function tick() end if x != nil then var i = 0 while i < 2 do print (x + 1) tick() i++ end end"),
               "error:1:88 '+' needs two numbers, not an int? and an int\n");
    // Without a call, it does
    EXPECT_EQ (run ("var x: int? = 5 if x != nil then var i = 0 while i < 2 do print (x + i) i++ end end"), "5\n6\n");
    // The loop's own condition is tested again before every pass
    EXPECT_EQ (run ("var x: int? = 2 function down() x = if_zero() end function if_zero(): int? return nil end "
                    "while x != nil do print (x) down() end"),
               "2\n");
}

TEST (Checker, NarrowingDoesntReachIntoAFunctionsBody) {
    // The function can run later, after x has been set to nil
    EXPECT_EQ (run ("var x: int? = 5 if x != nil then var f = function(): int return x + 1 end end"),
               "error:1:67 '+' needs two numbers, not an int? and an int\n");
    // Making a function calls nothing, so narrowing goes on after it
    EXPECT_EQ (run ("var x: int? = 5 if x != nil then var f = function() end print (x + 1) end"), "6\n");
}

TEST (Checker, NilOnlyComparesWithAnOptional) {
    EXPECT_EQ (run ("print (1 != nil)"), "error:1:10 an int is never nil\n");
}

// ---------------------------------------------------------------------------
// Type names

TEST (Checker, ATypeNameIsAnotherWayToWriteTheType) {
    EXPECT_EQ (run ("type Freq = double var f: Freq = 440 print (f)"), "440.0\n");
    EXPECT_EQ (run ("type Op = (double) -> double var half: Op = function (x: double): double return x / 2 end print (half (1))"), "0.5\n");
}

TEST (Checker, ATypeNameKeepsItsType) {
    EXPECT_EQ (run ("type Freq = double type Freq = int"),
               "error:1:20 the type 'Freq' is already double, so it can't be declared again as int\n");
    EXPECT_EQ (run ("if true then type T = int end"), "error:1:14 a type can only be declared at the top level of a program\n");
}

TEST (Checker, ARecordTypeCanNameItself) {
    const std::string node = "type Node = { value: int, children: [Node] } ";
    EXPECT_EQ (type_of ("first", node + "function first (n: Node): int return n.children[0].value end"), "(Node) -> int");
    EXPECT_EQ (type_of ("kids", node + "function kids (n: Node): [Node] return n.children end"), "(Node) -> [Node]");
    EXPECT_EQ (run ("type T = { m: [string: T], o: T?, f: (T) -> T, a: [T?] }"), "");
}

TEST (Checker, ARecordIsMadeAsTheTypeThatNamesItself) {
    const std::string node = "type Node = { value: int, children: [Node] } ";
    EXPECT_EQ (run (node + R"(
        var leaf: Node = { value = 2, children = {} }
        var root: Node = { children = { leaf, { value = 3, children = {} } }, value = 1 }
        function sum (n: Node): int
            var total = n.value
            var i = 0
            while i < len (n.children) do
                total += sum (n.children[i])
                i += 1
            end
            return total
        end
        print (sum (root), sum ({ value = 10, children = { root } }))
    )"), "6\t16\n");
    EXPECT_EQ (run ("type Link = { value: double, next: Link? } var a: Link = { value = 1, next = { value = 2, next = nil } } var next = a.next if next != nil then print (a.value, next.value) end"), "1.0\t2.0\n");
}

TEST (Checker, ARecordMadeAsATypeThatNamesItselfGivesItsFields) {
    const std::string node = "type Node = { value: int, children: [Node] } ";
    EXPECT_EQ (run (node + "var n: Node = { value = 1 }"), "error:1:60 a Node has the field 'children', so this record has to give it too\n");
    EXPECT_EQ (run (node + "var n: Node = {}"), "error:1:60 a Node has the field 'children', so this record has to give it too\n");
    EXPECT_EQ (run (node + "var n: Node = { value = 1, children = {}, extra = 2 }"), "error:1:88 Node has no field 'extra'\n");
    EXPECT_EQ (run (node + "var n: Node = { value = \"one\", children = {} }"), "error:1:70 the field 'value' is an int, so it can't hold a string\n");
    EXPECT_EQ (run (node + "var n: Node = { value = 1, value = 1, children = {} }"), "error:1:73 the field 'value' is written twice\n");
    EXPECT_EQ (run (node + "var n: Node = { value = 1, children = {}, 3 }"),
               "error:1:88 a table's entries must all be one kind: values on their own make an array, [key] = value a map, and name = value a record\n");
    // A record made where its type isn't known is matched by its shape
    EXPECT_EQ (run (node + "var r: { value: int, children: [Node] } = { value = 1, children = {} } var n: Node = r"),
               "error:1:131 'n' is a Node, so it can't hold a value of type { children: [Node], value: int }: a record is a Node only if it's made where a Node is expected, as in var x: Node = { ... }\n");
}

TEST (Checker, TypesCanBeDeclaredInAnyOrder) {
    EXPECT_EQ (run ("function f (x: Later): int return x end type Later = int print (f (3))"), "3\n");
    EXPECT_EQ (run ("type Pair = { a: Freq, b: Freq } type Freq = double function f (p: Pair): double return p.a end print (\"ok\")"), "ok\n");
    const std::string forest = "type Tree = { root: Branch? } type Branch = { trees: [Tree] } ";
    EXPECT_EQ (type_of ("f", forest + "function f (b: Branch): Branch? return b.trees[0].root end"), "(Branch) -> Branch?");
    EXPECT_EQ (type_of ("f", "type Node = { kids: Kids } type Kids = [Node] function f (n: Node): Kids return n.kids end"), "(Node) -> [Node]");
}

TEST (Checker, ARecordThatNamesItselfMatchesOnlyItself) {
    EXPECT_EQ (run ("type Node = { next: Node? } function f (n: { next: Node? }) end function g (n: Node) f (n) end"),
               "error:1:89 argument 1 of 'f' must be a value of type { next: Node? }, not a Node\n");
}

TEST (Checker, ATypeCantHoldItselfDirectly) {
    EXPECT_EQ (run ("type Node = { next: Node }"),
               "error:1:21 'Node' can't hold itself directly, or no value of it could be made: hold it in an array, a map or an optional, such as [Node] or Node?\n");
    EXPECT_EQ (run ("type A = { b: B } type B = { a: A }"),
               "error:1:33 'A' can't hold itself directly, or no value of it could be made: hold it in an array, a map or an optional, such as [A] or A?\n");
    EXPECT_EQ (run ("type A = { b: B } type B = A"),
               "error:1:28 'A' can't hold itself directly, or no value of it could be made: hold it in an array, a map or an optional, such as [A] or A?\n");
    // Only a record type can name itself: a name for another type can't
    EXPECT_EQ (run ("type L = [L]"), "error:1:1 'L' names itself, which only a record type, a struct or a class can do, as in type L = { items: [L] }\n");
    EXPECT_EQ (run ("type A = [B] type B = { a: A } type C = [C?]"), "error:1:32 'C' names itself, which only a record type, a struct or a class can do, as in type C = { items: [C] }\n");
}

TEST (Checker, ARecordThatNamesItselfKeepsItsFields) {
    EXPECT_EQ (run ({ "type Node = { next: Node? }", "type Node = { next: Node? } print (\"same\")", "type Node = { other: Node? }" }),
               "same\nerror:1:1 the type 'Node' is already declared with other fields, so it can't be declared again with these\n");
    // A program that stops at an error keeps none of its types
    EXPECT_EQ (run ({ "type Node = { a: int, next: Node? } var x: int = \"s\"", "type Node = { b: int, next: Node? } function f (n: Node): int return n.b end print (\"ok\")" }),
               "error:1:50 'x' is an int, so it can't hold a string\nok\n");
}

// ---------------------------------------------------------------------------
// Classes

TEST (Checker, AClassIsAType) {
    EXPECT_EQ (type_of ("reset", "class Counter count: int = 0 step: int = 1 end function reset (c: Counter): Counter? return nil end"), "(Counter) -> Counter?");
}

TEST (Checker, ClassesCanNameThemselvesAndEachOther) {
    EXPECT_EQ (run ("class Node children: [Node] = {} parent: Node? = nil end"), "");
    EXPECT_EQ (run ("class A b: B? = nil end class B a: [A] = {} end"), "");
    EXPECT_EQ (run ("class Node next: Node = Node() end"),
               "error:1:18 'Node' can't hold itself directly, or no value of it could be made: hold it in an array, a map or an optional, such as [Node] or Node?\n");
    EXPECT_EQ (run ("class A b: B = B() end class B a: A = A() end"),
               "error:1:35 'A' can't hold itself directly, or no value of it could be made: hold it in an array, a map or an optional, such as [A] or A?\n");
}

TEST (Checker, StartingValuesFitTheirFields) {
    EXPECT_EQ (run ("class Voice freq: double = 440 gain: double = 0.5 on: bool = true end"), "");
    EXPECT_EQ (run ("class Voice freq: double = \"a4\" end"), "error:1:28 the field 'freq' is a double, so it can't hold a string\n");
    EXPECT_EQ (run ("class C x: int = later() end function later(): int return 1 end"), "");
    EXPECT_EQ (run ("class C x: int = missing end"), "error:1:18 undefined variable 'missing'\n");
    EXPECT_EQ (run ("class C f: (int) -> int = function (x: int): int return x * 2 end end"), "");
    // What's known where the class is written doesn't hold when an object is made
    EXPECT_EQ (run ("var g: int? = 1 class C x: int = g end"), "error:1:34 the field 'x' is an int, so it can't hold an int?: it might be nil, so check that it isn't first\n");
}

TEST (Checker, ClassErrors) {
    EXPECT_EQ (run ("class C x: int = 0 x: int = 1 end"), "error:1:20 the field 'x' is written twice\n");
    EXPECT_EQ (run ("class C a: [float, 4] = {} end"),
               "error:1:12 [float, 4] is a fixed-size array, stored in its variable, so it can only be a variable's or a parameter's type, not part of another type\n");
    EXPECT_EQ (run ("type C = int class C end"), "error:1:14 the type 'C' is already int, so it can't be declared again as a class\n");
    EXPECT_EQ (run ("class int end"), "error:1:1 'int' is a built-in type, and can't be declared again\n");
    EXPECT_EQ (run ({ "class C end", "class C end" }), "error:1:1 the class 'C' is declared already, and a class can only be declared once\n");
    EXPECT_EQ (run ("class C x: int = 0 end var c: C = { x = 1 }"),
               "error:1:35 'c' is a C, so it can't hold a value of type { x: int }: a C is made by calling C (...), not written as a record\n");
}

namespace {
    const std::string shapes = R"(
        class Circle : Shape
            radius: double = 1
        end
        class Shape
            x: double = 0
            y: double = 0
        end
        class Ring : Circle
            inner: double = 0.5
        end
        class Square : Shape
            side: double = 1
        end
    )";
}

// A class's fields start with those of the class it extends, which can be
// declared anywhere in the program
TEST (Checker, AClassHasItsBasesFieldsFirst) {
    State state;
    auto& s = impl (state);
    s.run (shapes);
    EXPECT_EQ (TypeTable::describe (checker::check (*Parser::parse_expression ("function (r: Ring): double return r.x + r.radius + r.inner end", s.strings()), s.types, s.type_globals)), "(Ring) -> double");
    const auto* ring = s.type_globals.names.at ("Ring");
    ASSERT_NE (ring, nullptr);
    EXPECT_EQ (ring->fields, (std::vector<std::string> { "x", "y", "radius", "inner" }));
    EXPECT_EQ (TypeTable::describe (ring->extends), "Circle");
    EXPECT_EQ (TypeTable::describe (ring->extends->extends), "Shape");
    EXPECT_EQ (ring->extends->extends->extends, nullptr);
    EXPECT_EQ (run (shapes + "function f (c: Circle) c.x = 2 c.radius += 1 end"), "");
}

// An object of a class can be used where an object of a class it extends is
// expected, but not the other way, and an array of them isn't an array of
// the base, since another class's objects could then be stored in it
TEST (Checker, AClassIsItsBase) {
    EXPECT_EQ (run (shapes + "function f (r: Ring): Shape return r end"), "");
    EXPECT_EQ (run (shapes + "function f (c: Circle?): Shape? return c end"), "");
    EXPECT_EQ (run (shapes + "function f (r: Ring) var s: Shape = r var all: [Shape] = { r } end"), "");
    EXPECT_EQ (run (shapes + "function f (s: Shape): Circle return s end"), "error:15:42 'f' returns a Circle, not a Shape\n");
    EXPECT_EQ (run (shapes + "function f (c: Circle): Square return c end"), "error:15:43 'f' returns a Square, not a Circle\n");
    EXPECT_EQ (run (shapes + "function f (cs: [Circle]): [Shape] return cs end"), "error:15:47 'f' returns a value of type [Shape], not a value of type [Circle]\n");
}

TEST (Checker, RelatedObjectsAreCompared) {
    EXPECT_EQ (run (shapes + "function f (s: Shape, r: Ring): bool return s == r or r != s end"), "");
    EXPECT_EQ (run (shapes + "function f (s: Square, c: Circle): bool return s == c end"), "error:15:54 '==' compares values of the same type, not a Square and a Circle\n");
}

// `as` gives the subclass as an optional, nil when the object isn't one,
// and checking it against nil narrows it
TEST (Checker, AsConvertsToASubclass) {
    State state;
    auto& s = impl (state);
    s.run (shapes);
    const auto type = [&] (const char* source) { return TypeTable::describe (checker::check (*Parser::parse_expression (source, s.strings()), s.types, s.type_globals)); };
    EXPECT_EQ (type ("function (s: Shape) var c = s as Circle var r: Ring? = c as Ring end"), "(Shape) -> ()");
    EXPECT_EQ (type ("function (s: Shape?): Ring? return s as Ring end"), "(Shape?) -> Ring?");
    EXPECT_EQ (type ("function (c: Circle): Ring? return c as Ring end"), "(Circle) -> Ring?");
    EXPECT_EQ (type ("function (s: Shape): bool return s as Square != nil end"), "(Shape) -> bool");
    EXPECT_EQ (run (shapes + "function f (s: Shape): double var c = s as Circle if c != nil then return c.radius end return 0 end"), "");
    EXPECT_EQ (run ({ shapes, "function f (s: Shape): Ring? return s as Ring end" }), "");
}

TEST (Checker, AsErrors) {
    EXPECT_EQ (run (shapes + "function f (x: int) var c = x as Circle end"), "error:15:35 'as' converts an object, or an interface's value, to a class, not an int\n");
    EXPECT_EQ (run (shapes + "function f (x: { x: double }) var c = x as Circle end"), "error:15:45 'as' converts an object, or an interface's value, to a class, not a value of type { x: double }\n");
    EXPECT_EQ (run (shapes + "function f (s: Shape) var c = s as int end"), "error:15:40 'as' converts to a class, not an int\n");
    EXPECT_EQ (run (shapes + "function f (s: Shape) var c = s as Circle? end"), "error:15:40 'as' converts to a class, not a Circle?\n");
    EXPECT_EQ (run (shapes + "function f (c: Circle) var s = c as Shape end"), "error:15:38 a Circle is always a Shape, so 'as' isn't needed: a Circle can be used wherever a Shape is expected\n");
    EXPECT_EQ (run (shapes + "function f (c: Circle?) var s = c as Circle end"), "error:15:39 a Circle is always a Circle, so 'as' isn't needed\n");
    EXPECT_EQ (run (shapes + "function f (c: Circle) var s = c as Square end"), "error:15:38 a Circle is never a Square, since Square doesn't extend Circle, so 'as' would always give nil\n");
    EXPECT_EQ (run (shapes + "function f (s: Shape) var c: Circle = s as Circle end"), "error:15:45 'c' is a Circle, so it can't hold a Circle?: it might be nil, so check that it isn't first\n");
    EXPECT_EQ (run (shapes + "function f (s: Shape) var c = s as Missing end"), "error:15:40 unknown type 'Missing'\n");
}

namespace {
    const std::string clocks = R"(
        interface Clock
            function now(): double
            function at (beats: int): double
        end
        class Steady
            function now(): double return 1 end
            function at (beats: int): double return beats * 0.5 end
            function reset() end
        end
        class Faster : Steady
            override function at (beats: int): double return beats * 0.25 end
        end
        class Wall
            function now(): int return 0 end
            function at (beats: int): double return 0 end
        end
    )";
}

// A class satisfies an interface when it has each of its methods, its own
// or inherited, with the same name and type, without naming the interface
TEST (Checker, AClassSatisfiesAnInterfaceByItsMethods) {
    EXPECT_EQ (run (clocks + "function f (c: Clock): double return c.now() + c.at (2) end function g() var a = f (Steady()) var b = f (Faster()) end"), "");
    EXPECT_EQ (run (clocks + "var c: Clock? = nil c = Faster() var all: [Clock] = { Steady(), Faster() }"), "");
    EXPECT_EQ (run (clocks + "var c: Clock = Wall()"), "error:18:24 'c' is a Clock, so it can't hold a Wall: Wall's method now is () -> int, and Clock's is () -> double\n");
    EXPECT_EQ (run (clocks + "var c: Clock = { now = function(): double return 1 end }"), "error:18:20 'c' is a Clock, so it can't hold a value of type { now: () -> double }: only an object of a class can be used as an interface\n");
    EXPECT_EQ (run (clocks + "var c: Steady = Faster() var d: Clock = c"), "");
    EXPECT_EQ (run (clocks + "function f (c: Clock, s: Steady, w: Wall?): bool return c == s and s != c end"), "");
    EXPECT_EQ (run (clocks + "function f (c: Clock, w: Wall): bool return c == w end"), "error:18:51 '==' compares values of the same type, not a Clock and a Wall\n");
}

TEST (Checker, CallsThroughAnInterface) {
    State state;
    auto& s = impl (state);
    s.run (clocks);
    const auto type = [&] (const char* source) { return TypeTable::describe (checker::check (*Parser::parse_expression (source, s.strings()), s.types, s.type_globals)); };
    EXPECT_EQ (type ("function (c: Clock): double return c.at (4) end"), "(Clock) -> double");
    EXPECT_EQ (run (clocks + "function f (c: Clock) c.at (1.5) end"), "error:18:33 argument 1 of 'at' must be an int, not a double\n");
    EXPECT_EQ (run (clocks + "function f (c: Clock) c.reset() end"), "error:18:29 Clock has no method 'reset'\n");
    EXPECT_EQ (run (clocks + "function f (c: Clock) var g = c.now end"), "error:18:37 'now' is a method of Clock: it can only be called, not used as a value\n");
    EXPECT_EQ (run (clocks + "function f (c: Clock): double return c.speed end"), "error:18:44 Clock has no method 'speed': an interface has methods, and no fields\n");
    EXPECT_EQ (run (clocks + "function f (c: Clock) c.speed = 1 end"), "error:18:29 Clock has no method 'speed': an interface has methods, and no fields\n");
    EXPECT_EQ (run (clocks + "function f (c: Clock?): double return c.now() end"), "error:18:43 a Clock? can't be indexed: it might be nil, so check that it isn't first\n");
}

// Two interfaces with the same methods can each be used as the other; one
// with more methods can't be used as one with fewer. An interface can name
// itself.
TEST (Checker, InterfacesMatchByTheirMethods) {
    EXPECT_EQ (run (clocks + "interface Timer function at (beats: int): double function now(): double end function f (c: Clock): Timer return c end"), "");
    EXPECT_EQ (run (clocks + "interface Now function now(): double end function f (c: Clock): Now return c end"), "error:18:80 'f' returns a Now, not a Clock: an interface can only be used as another with exactly the same methods\n");
    EXPECT_EQ (run ("interface Node function next(): Node? end class Leaf function next(): Node? return nil end end var n: Node = Leaf()"), "");
    EXPECT_EQ (run ({ clocks, "function f (c: Clock): double return c.now() end var a: Clock = Faster() var b = f" }), "");
}

// A class can name the interfaces it means to satisfy after its base
TEST (Checker, AClassCanNameItsInterfaces) {
    EXPECT_EQ (run (clocks + "class Tick : Clock function now(): double return 0 end function at (beats: int): double return 0 end end"), "");
    EXPECT_EQ (run (clocks + "class Tick : Steady, Clock end var c: Clock = Tick()"), "");
    EXPECT_EQ (run (clocks + "class Tick : Clock function now(): double return 0 end end"), "error:18:18 Tick names Clock, so it has to have its method at, which is (int) -> double\n");
    EXPECT_EQ (run (clocks + "class Tick : Clock function now(): int return 0 end function at (beats: int): double return 0 end end"), "error:18:18 Tick names Clock, so its method now has to be () -> double, not () -> int\n");
    EXPECT_EQ (run (clocks + "class Tick : Clock, Steady end"), "error:18:18 Tick names Clock, so it has to have its method at, which is (int) -> double\n");
    EXPECT_EQ (run (clocks + "class Tick : Steady, int end"), "error:18:26 a class names the class it extends and interfaces after ':', not an int\n");
    EXPECT_EQ (run (clocks + "class Tick : Clock function now(): double return super.now() end function at (beats: int): double return 0 end end"), "error:18:63 Tick doesn't extend a class, so there's no super to call: the names after its ':' are interfaces\n");
}

// A field without a starting value is set at the top of its class's own
// init, after super.init (...), by self.name = value with a value that
// doesn't use self
TEST (Checker, InitSetsFieldsWithoutStartingValues) {
    EXPECT_EQ (run (clocks + R"(
        class Metronome
            clock: Clock
            name: string
            last: double = 0
            function init (clock: Clock, name: string)
                self.clock = clock
                self.name = name .. "!"
                self.last = self.clock.now()
            end
        end
        class Base
            x: int
            function init (x: int) self.x = x end
        end
        class Sub : Base
            y: int
            function init() super.init (1) self.y = 2 end
        end
        class Same : Base
            z: int = 0
        end
        function g() var a = Same (3) var b = Sub() var m = Metronome (Steady(), "m") end
    )"),
               "");
}

TEST (Checker, FieldsWithoutStartingValuesErrors) {
    EXPECT_EQ (run ("class C x: int end"), "error:1:9 the field 'x' has no starting value, so C needs an init that sets it first, as in self.x = x\n");
    EXPECT_EQ (run ("class B function init() end end class C : B x: int end"), "error:1:45 the field 'x' has no starting value, so C needs an init that sets it first, as in self.x = x\n");
    EXPECT_EQ (run ("class C x: int y: int function init() self.x = 1 end end"), "error:1:23 C's init has to set the field 'y' before it uses self any other way, since it has no starting value: start init with self.y = ...\n");
    EXPECT_EQ (run ("class C x: int function init() print (self) self.x = 1 end end"), "error:1:32 C's init has to set the field 'x' before it uses self any other way, since it has no starting value: start init with self.x = ...\n");
    EXPECT_EQ (run ("class C x: int y: int = 0 function init() self.x = self.y end end"), "error:1:43 C's init has to set the field 'x' before it uses self any other way, since it has no starting value: start init with self.x = ...\n");
    EXPECT_EQ (run ("class C x: int function init (b: bool) if b then self.x = 1 end end end"), "error:1:40 C's init has to set the field 'x' before it uses self any other way, since it has no starting value: start init with self.x = ...\n");
    EXPECT_EQ (run ("class C x: () -> () function init() self.x = function() print (self) end end end"), "error:1:37 C's init has to set the field 'x' before it uses self any other way, since it has no starting value: start init with self.x = ...\n");
    EXPECT_EQ (run ("class C x: int function init() self.x += 1 end end"), "error:1:32 C's init has to set the field 'x' before it uses self any other way, since it has no starting value: start init with self.x = ...\n");
    EXPECT_EQ (run ("class B x: int function init() self.x = 1 end end class C : B y: int function init() self.y = 1 super.init() end end"), "error:1:70 C's init has to call super.init (...) first, so B's fields are set up before it uses them\n");
}

TEST (Checker, InterfaceErrors) {
    EXPECT_EQ (run ("interface I function init() end"), "error:1:13 an interface doesn't list init: an object is made by calling its class, and only then used as the interface\n");
    EXPECT_EQ (run ("interface I function f() function f() end"), "error:1:26 the method 'f' is listed twice\n");
    EXPECT_EQ (run ("class C end interface C end"), "error:1:1 'C' is an interface already, so it can't be declared again as a class\n");
    EXPECT_EQ (run ("interface C end class C end"), "error:1:17 'C' is an interface already, so it can't be declared again as a class\n");
    EXPECT_EQ (run ("interface I function f (x: Missing) end"), "error:1:28 unknown type 'Missing'\n");
    EXPECT_EQ (run ({ "interface C end", "interface C end" }), "error:1:1 the interface 'C' is declared already, and an interface can only be declared once\n");
    EXPECT_EQ (run ({ "class C end", "interface C end" }), "error:1:1 'C' is a class already, so it can't be declared again as an interface\n");
    EXPECT_EQ (run (clocks + "function f (a: Clock, b: Clock): bool return a == b end"), "");
    EXPECT_EQ (run (clocks + "function f (a: Clock): Steady? return a as Steady end"), "");
    EXPECT_EQ (run (clocks + "function f (a: Clock?): Wall? return a as Wall end"), "");
    EXPECT_EQ (run (clocks + "interface Now function now(): double end function f (a: Clock) var n = a as Now end"), "error:18:81 'as' converts to a class, not a Now\n");
}

// A class can extend one an earlier program declared
TEST (Checker, AClassCanExtendAnEarlierProgramsClass) {
    EXPECT_EQ (run ({ "class Shape x: double = 0 end", "class Circle : Shape r: double = 1 end function f (c: Circle): Shape c.x = c.r return c end" }), "");
}

TEST (Checker, ExtendingErrors) {
    EXPECT_EQ (run ("class C : int end"), "error:1:11 a class can only extend another class, not an int\n");
    EXPECT_EQ (run ("type P = { x: int } class C : P end"), "error:1:31 a class can only extend another class, not a value of type { x: int }\n");
    EXPECT_EQ (run ("class C : Missing end"), "error:1:11 unknown type 'Missing'\n");
    EXPECT_EQ (run ("class C : C end"), "error:1:1 'C' extends itself: a class can't be its own base\n");
    EXPECT_EQ (run ("class A : B end class B : C end class C : A end"), "error:1:1 'A' extends itself, through B, C: a class can't be its own base\n");
    EXPECT_EQ (run ("class Shape x: double = 0 end class Circle : Shape x: double = 1 end"),
               "error:1:52 'x' is a field of Shape already, so Circle can't declare it again: set it in init instead\n");
    EXPECT_EQ (run ("class C : B f: int = 0 end class B x: int = 0 end"), "");
    EXPECT_EQ (run ("class C : B override function f() end end class B end"), "error:1:13 'f' is marked override, but B has no method 'f' for it to replace\n");
}

namespace {
    const std::string painted = R"(
        class Shape
            x: double = 0
            function area(): double return 0 end
            function moved (dx: double): Shape
                self.x += dx
                return self
            end
        end
        class Circle : Shape
            radius: double = 1
            override function area(): double return 3 * self.radius * self.radius end
            function grow (by: double) self.radius += by end
        end
        class Ring : Circle
            inner: double = 0.5
            override function area(): double return super.area() - 3 * self.inner * self.inner end
        end
    )";

    // The method table of a class the program declares
    std::vector<std::string> table_of (State& state, const std::string& name) {
        std::vector<std::string> names;
        const auto& declared = impl (state).type_globals.classes.at (name);
        for (const auto& slot : declared.table)
            names.push_back (slot.owner->name + "." + slot.owner->methods[slot.method].name);
        return names;
    }
}

// A class's method table starts with the one of the class it extends, with
// each override in its base's method's place, then the class's new methods
TEST (Checker, AClassInheritsItsBasesMethods) {
    State state;
    impl (state).run (painted);
    EXPECT_EQ (table_of (state, "Shape"), (std::vector<std::string> { "Shape.area", "Shape.moved" }));
    EXPECT_EQ (table_of (state, "Circle"), (std::vector<std::string> { "Circle.area", "Shape.moved", "Circle.grow" }));
    EXPECT_EQ (table_of (state, "Ring"), (std::vector<std::string> { "Ring.area", "Shape.moved", "Circle.grow" }));
    EXPECT_EQ (run (painted + "function f (r: Ring): double r.grow (1) return r.moved (2).area() + r.area() end"), "");
}

// A call that a subclass's override can answer keeps the method's place in
// the table; super's call is of exactly the base's method
TEST (Checker, MethodCallsKnowTheirPlaceInTheTable) {
    State state;
    auto& s = impl (state);
    s.run (painted);
    const auto& ring = s.type_globals.classes.at ("Ring");
    const auto& area = std::get<Function> (ring.node->methods[0].function->node);
    const auto& ret  = std::get<Return> (area.body[0]->node);
    const auto& sum  = std::get<Binary> (ret.value->node);
    const auto& call = std::get<Call> (sum.lhs->node);
    EXPECT_TRUE (call.super_call);
    EXPECT_EQ (call.slot, -1);
    EXPECT_EQ (call.method, &std::get<Function> (s.type_globals.classes.at ("Circle").node->methods[0].function->node));
    EXPECT_EQ (ring.node->table.size(), 3u);
    EXPECT_EQ (ring.node->extends, s.type_globals.classes.at ("Circle").node);

    const auto expr = Parser::parse_expression ("function (s: Shape): double return s.area() end", s.strings());
    checker::check (*expr, s.types, s.type_globals);
    const auto& f        = std::get<Function> (expr->node);
    const auto& through  = std::get<Call> (std::get<Return> (f.body[0]->node).value->node);
    EXPECT_EQ (through.slot, 0);
}

TEST (Checker, OverrideErrors) {
    const std::string shape = "class Shape function area(): double return 0 end end ";
    EXPECT_EQ (run (shape + "class Circle : Shape function area(): double return 1 end end"),
               "error:1:75 'area' is a method of Shape already: mark it override to replace it, as in override function area\n");
    EXPECT_EQ (run (shape + "class Circle : Shape override function aera(): double return 1 end end"),
               "error:1:75 'aera' is marked override, but Shape has no method 'aera' for it to replace\n");
    EXPECT_EQ (run ("class C override function f() end end"), "error:1:9 'f' is marked override, but C doesn't extend a class, so there's no method for it to replace\n");
    EXPECT_EQ (run (shape + "class Circle : Shape override function area(): int return 1 end end"),
               "error:1:75 'area' overrides Shape's, so it takes and gives the same types, () -> double, not () -> int\n");
    EXPECT_EQ (run (shape + "class Circle : Shape override function area (scale: double): double return 1 end end"),
               "error:1:75 'area' overrides Shape's, so it takes and gives the same types, () -> double, not (double) -> double\n");
    EXPECT_EQ (run (shape + "class Circle : Shape area: double = 0 end"), "error:1:75 'area' is a method of Shape already, so it can't be a field's name too\n");
    EXPECT_EQ (run ("class Shape x: double = 0 end class Circle : Shape function x() end end"), "error:1:52 'x' is a field of Circle already, so it can't be a method's name too\n");
    EXPECT_EQ (run (shape + "class Circle : Shape override function init() end end"),
               "error:1:75 init is never marked override: each class has its own, which calls super.init (...) first when the class it extends has one\n");
}

TEST (Checker, SuperCallsTheBasesMethod) {
    const std::string shape = "class Shape function area(): double return 0 end end ";
    EXPECT_EQ (run (shape + "class Circle : Shape override function area(): double return super.area() + 1 end end"), "");
    EXPECT_EQ (run (shape + "class Circle : Shape function f(): double var g = function(): double return super.area() end return g() end end"), "");
    EXPECT_EQ (run (shape + "class Circle : Shape function f() super.paint() end end"), "error:1:99 Shape has no method 'paint' for super to call\n");
    EXPECT_EQ (run (shape + "class Circle : Shape function f(): int return super.area() end end"), "error:1:110 'f' returns an int, not a double\n");
}

// A subclass's init calls super.init (...) first when its base has an
// init, and a subclass without one is made with its base's arguments
TEST (Checker, InitAndSuperInit) {
    const std::string voice = "class Voice freq: double = 440 function init (freq: double) self.freq = freq end end ";
    EXPECT_EQ (run (voice + "class Lead : Voice gain: double = 1 function init (freq: double, gain: double) super.init (freq) self.gain = gain end end function f(): Lead return Lead (220, 0.5) end"), "");
    EXPECT_EQ (run (voice + "class Lead : Voice end function f(): Lead return Lead (220) end"), "");
    EXPECT_EQ (run (voice + "class Lead : Voice end function f(): Lead return Lead() end"), "error:1:139 'Lead' takes 1 argument, not 0\n");
    EXPECT_EQ (run (voice + "class Lead : Voice function init() end end"),
               "error:1:105 Lead's init has to call super.init (...) first, so Voice's fields are set up before it uses them\n");
    EXPECT_EQ (run (voice + "class Lead : Voice function init() self.freq = 1 super.init (2) end end"),
               "error:1:105 Lead's init has to call super.init (...) first, so Voice's fields are set up before it uses them\n");
    EXPECT_EQ (run (voice + "class Lead : Voice function init() super.init (2) end function f() super.init (3) end end"),
               "error:1:164 super.init (...) is only the first statement of init\n");
    EXPECT_EQ (run ("class Shape end class Circle : Shape function init() super.init() end end"), "error:1:64 Shape has no init for super.init to call\n");
    EXPECT_EQ (run ("class Shape end class Circle : Shape function init() end end function f(): Circle return Circle() end"), "");
    EXPECT_EQ (run (voice + "class Lead : Voice end function f (l: Lead) l.init (1) end"), "error:1:137 init only runs when an object is made, by calling Lead (...)\n");
}

namespace {
    const std::string counter = R"(
        class Counter
            count: int = 0
            step: int = 1
            function bump()
                self.count = self.count + self.step
            end
            function value(): int
                return self.count
            end
        end
    )";

    const std::string voice = R"(
        class Voice
            freq: double = 440
            gain: double = 1
            function init (freq: double)
                self.freq = freq
            end
        end
    )";
}

TEST (Checker, CallingAClassMakesAnObject) {
    EXPECT_EQ (type_of ("make", counter + "function make(): Counter return Counter() end"), "() -> Counter");
    EXPECT_EQ (type_of ("make", voice + "function make(): Voice return Voice (220) end"), "() -> Voice");
}

TEST (Checker, MethodsAreCalledOnAnObject) {
    EXPECT_EQ (type_of ("twice", counter + "function twice (c: Counter): int c.bump() c.bump() return c.value() end"), "(Counter) -> int");
    // A method can call the class's others, and name classes declared after it
    EXPECT_EQ (type_of ("f", R"(
        class A
            n: int = 0
            function more(): B return B (self.n + 1) end
            function again(): int return self.more().n end
        end
        class B
            n: int = 0
            function init (n: int) self.n = n end
        end
        function f (a: A): int return a.again() end
    )"), "(A) -> int");
}

TEST (Checker, FieldsAreReadAndWritten) {
    EXPECT_EQ (type_of ("f", counter + "function f (c: Counter): int c.count = 5 c.count += c.step return c.count end"), "(Counter) -> int");
    // A field holding a function is called as one
    EXPECT_EQ (type_of ("g", "class C f: (int) -> int = function (x: int): int return x end end function g (c: C): int return c.f (2) end"), "(C) -> int");
}

TEST (Checker, AFunctionInAMethodSeesSelf) {
    EXPECT_EQ (type_of ("f", counter + R"(
        class Clicker
            clicks: int = 0
            function handler(): () -> ()
                return function() self.clicks += 1 end
            end
        end
        function f (c: Clicker): () -> () return c.handler() end
    )"), "(Clicker) -> () -> ()");
}

TEST (Checker, MakingAnObjectErrors) {
    EXPECT_EQ (run (counter + "var c = Counter (1)"), "error:12:21 'Counter' has no init, so it's made with no arguments, as in Counter()\n");
    EXPECT_EQ (run (voice + "var v = Voice()"), "error:9:18 'Voice' takes 1 argument, not 0\n");
    EXPECT_EQ (run (voice + "var v = Voice (\"a\")"), "error:9:20 argument 1 of 'Voice' must be a double, not a string\n");
    EXPECT_EQ (run (counter + "print (Counter)"), "error:12:12 'Counter' is a class: call it to make an object, as in Counter()\n");
    EXPECT_EQ (run (counter + "var Counter = 1"), "error:12:5 'Counter' is a class, so it can't be declared again as a variable\n");
    EXPECT_EQ (run ("function C() end class C end"), "error:1:1 'C' is a class, so it can't be declared again as a variable\n");
    EXPECT_EQ (run ("class C function init(): int return 1 end end"), "error:1:26 init returns no value: it sets up the object that calling the class's name gives\n");
}

TEST (Checker, MethodErrors) {
    EXPECT_EQ (run (voice + "function f (v: Voice) v.init (110) end"), "error:9:34 init only runs when an object is made, by calling Voice (...)\n");
    EXPECT_EQ (run (counter + "function f (c: Counter) var b = c.bump end"), "error:12:39 'bump' is a method of Counter: it can only be called, not used as a value\n");
    EXPECT_EQ (run (counter + "function f (c: Counter) c.reset() end"), "error:12:31 Counter has no field or method 'reset'\n");
    EXPECT_EQ (run (counter + "function f (c: Counter) c.bump (1) end"), "error:12:36 'bump' takes 0 arguments, not 1\n");
    EXPECT_EQ (run (counter + "function f (c: Counter) c.count = \"s\" end"), "error:12:39 this element is an int, so it can't hold a string\n");
    EXPECT_EQ (run (counter + "function f (c: Counter?) c.bump() end"), "error:12:30 a Counter? can't be indexed: it might be nil, so check that it isn't first\n");
    EXPECT_EQ (run ("class C function f(): int return \"s\" end end"), "error:1:34 'f' returns an int, not a string\n");
    EXPECT_EQ (run ("class C function f() end function f() end end"), "error:1:26 the method 'f' is written twice\n");
    EXPECT_EQ (run ("class C f: int = 0 function f() end end"), "error:1:20 'f' is a field of C already, so it can't be a method's name too\n");
    EXPECT_EQ (run ("class C function f() self.g() end end"), "error:1:27 C has no field or method 'g'\n");
}

// ---------------------------------------------------------------------------
// Between programs

TEST (Checker, AGlobalKeepsItsTypeInLaterPrograms) {
    EXPECT_EQ (run ({ "var x = 1", "x = \"s\"", "print (x)" }), "error:1:5 'x' is an int, so it can't hold a string\n1\n");
    EXPECT_EQ (run ({ "type Freq = double", "var f: Freq = 2 print (f)" }), "2.0\n");
}

TEST (Checker, AProgramWithATypeErrorDeclaresNothing) {
    // Nothing in a program runs unless all of it checks, so `a` keeps no type
    EXPECT_EQ (run ({ "var a = 1 print (nil + 1)", "var a = \"s\" print (a)" }),
               "error:1:22 '+' needs two numbers, not nil and an int\ns\n");
}

TEST (Checker, AnExpressionThatGivesNoValueGivesNothingToPrint) {
    std::ostringstream out;
    State state;
    state.set_output (out);
    auto& s = impl (state);
    EXPECT_FALSE (s.evaluate ("print (1)").has_value());
    EXPECT_EQ (*s.evaluate ("1 + 1"), Value (2));
    EXPECT_EQ (out.str(), "1\n");
}

TEST (Checker, AConstructorsEntriesSayWhatKindOfTableItMakes) {
    EXPECT_EQ (type_of ("{ 1, 2 }"), "[int]");
    EXPECT_EQ (type_of ("{ 1, 2.5 }"), "[double]");
    EXPECT_EQ (type_of ("{ 1, nil }"), "[int?]");
    EXPECT_EQ (type_of ("{ { 1 }, { 2, 3 } }"), "[[int]]");
    EXPECT_EQ (type_of ("{ [\"a\"] = 1, [\"b\"] = 2.0 }"), "[string: double]");
    EXPECT_EQ (type_of ("{ [true] = \"y\" }"), "[bool: string]");
    EXPECT_EQ (type_of ("{ gain = 1.0, on = true }"), "{ gain: double, on: bool }");
    EXPECT_EQ (type_of ("{ on = true, gain = 1.0 }"), "{ gain: double, on: bool }");
}

TEST (Checker, AConstructorsEntriesMustAgree) {
    EXPECT_EQ (run ("var t = { 1, \"a\" }"), "error:1:14 an array's elements must all have one type, not ints and strings\n");
    EXPECT_EQ (run ("var t = { 1, x = 2 }"), "error:1:14 a table's entries must all be one kind: values on their own make an array, [key] = value a map, and name = value a record\n");
    EXPECT_EQ (run ("var t = { [\"a\"] = 1, b = 2 }"), "error:1:22 a table's entries must all be one kind: values on their own make an array, [key] = value a map, and name = value a record\n");
    EXPECT_EQ (run ("var t = { [1.5] = 1 }"), "error:1:12 a map's keys must be ints, strings or bools, not doubles\n");
    EXPECT_EQ (run ("var t = { a = 1, a = 2 }"), "error:1:18 the field 'a' is written twice\n");
    EXPECT_EQ (run ("var t = { nil }"), "error:1:11 the type of an array's elements can't be worked out from nil alone\n");
    EXPECT_EQ (run ("var t = { a = nil }"), "error:1:15 the type of the field 'a' can't be worked out from nil\n");
}

TEST (Checker, AnEmptyConstructorTakesTheTypeItsStoredAs) {
    EXPECT_EQ (run ("var t = {}"), "error:1:9 the type of {} can't be worked out here: write it, as in var notes: [int] = {}\n");
    EXPECT_EQ (run ("var t: [int] = {} print (len (t))"), "0\n");
    EXPECT_EQ (run ("var t: [string: int] = {} print (t[\"a\"])"), "nil\n");
    EXPECT_EQ (run ("function f(): [double] return {} end print (len (f()))"), "0\n");
    EXPECT_EQ (run ("function f (a: [int]): int return len (a) end print (f ({}))"), "0\n");
    EXPECT_EQ (run ("var t = { items = {} }"), "error:1:19 the type of {} can't be worked out here: write it, as in var notes: [int] = {}\n");
    EXPECT_EQ (run ("type R = { items: [int] } var t: R = { items = {} } print (len (t.items))"), "0\n");
}

TEST (Checker, AConstructorTakesTheTypeItsStoredAs) {
    EXPECT_EQ (run ("var t: [double] = { 1, 2 } print (t[0])"), "1.0\n");
    EXPECT_EQ (run ("var t: [int?] = { 1 } t[0] = nil print (t[0])"), "nil\n");
    EXPECT_EQ (run ("type V = { f: double } var v: V = { f = 1 } print (v.f)"), "1.0\n");
    EXPECT_EQ (run ("var t: [int] = { 1.5 }"), "error:1:18 an array's elements are ints, not doubles\n");
    EXPECT_EQ (run ("var t: [int] = { [1] = 1 }"), "error:1:16 't' is a value of type [int], so it can't hold a value of type [int: int]\n");
    EXPECT_EQ (run ("type V = { f: double } var v: V = { f = 1, g = 2 }"), "error:1:35 'v' is a value of type { f: double }, so it can't hold a value of type { f: double, g: int }\n");
    EXPECT_EQ (run ("type V = { f: double, g: int } var v: V = { f = 1 }"), "error:1:43 'v' is a value of type { f: double, g: int }, so it can't hold a value of type { f: double }\n");
}

TEST (Checker, ReadingATable) {
    EXPECT_EQ (type_of ("a[0]", "var a = { 1.5 }"), "double");
    EXPECT_EQ (type_of ("m[\"k\"]", "var m = { [\"k\"] = 1 }"), "int?");
    EXPECT_EQ (type_of ("m[\"k\"]", "var m = { [\"k\"] = nil, [\"j\"] = 1 }"), "int?");
    EXPECT_EQ (type_of ("r.f", "var r = { f = \"x\" }"), "string");
    EXPECT_EQ (type_of ("r[\"f\"]", "var r = { f = \"x\" }"), "string");
    EXPECT_EQ (run ("var a = { 1 } print (a[\"x\"])"), "error:1:24 an array's index must be an int, not a string\n");
    EXPECT_EQ (run ("var a = { 1 } print (a[0.0])"), "error:1:24 an array's index must be an int, not a double\n");
    EXPECT_EQ (run ("var m = { [\"k\"] = 1 } print (m[1])"), "error:1:32 this map's keys are strings, not ints\n");
    EXPECT_EQ (run ("var m = { [\"k\"] = 1 } print (m[\"k\"] + 1)"), "error:1:37 '+' needs two numbers, not an int? and an int\n");
    EXPECT_EQ (run ("var r = { f = 1 } print (r.g)"), "error:1:28 { f: int } has no field 'g'\n");
    EXPECT_EQ (run ("var r = { f = 1 } var k = \"f\" print (r[k])"), "error:1:40 a record's fields are written by name, as in voice.freq\n");
    EXPECT_EQ (run ("var n = 3 print (n[0])"), "error:1:18 an int can't be indexed\n");
    EXPECT_EQ (run ("var a: [int]? = nil print (a[0])"), "error:1:28 a value of type [int]? can't be indexed: it might be nil, so check that it isn't first\n");
}

TEST (Checker, StoringIntoATable) {
    EXPECT_EQ (run ("var a = { 1 } a[0] = \"x\""), "error:1:22 this element is an int, so it can't hold a string\n");
    EXPECT_EQ (run ("var m = { [\"k\"] = 1 } m[\"k\"] = nil"), "error:1:32 this element is an int, so it can't hold nil\n");
    EXPECT_EQ (run ("var r = { f = 1 } r.g = 2"), "error:1:21 { f: int } has no field 'g'\n");
    EXPECT_EQ (run ("var a = { 1 } a[0] += 0.5"), "error:1:15 this element is an int, so it can't hold the double that '+' gives\n");
    EXPECT_EQ (run ("var a = { 1.0 } a[0] += 1 print (a[0])"), "2.0\n");
    EXPECT_EQ (run ("var m = { [\"k\"] = 1 } m[\"k\"] += 1 print (m[\"k\"])"), "2\n");
}

TEST (Checker, TablesCompareByType) {
    EXPECT_EQ (run ("var a = { 1 } var b = { 2 } print (a == b, a == a)"), "false\ttrue\n");
    EXPECT_EQ (run ("var a = { 1 } var b = { 2.0 } print (a == b)"), "error:1:40 '==' compares values of the same type, not a value of type [int] and a value of type [double]\n");
}

TEST (Checker, ATypeNameCanBeUsedByAFunctionBelowIt) {
    EXPECT_EQ (run ("type V = { f: double } function g (v: V): double return v.f end print (g ({ f = 2 }))"), "2.0\n");
}
