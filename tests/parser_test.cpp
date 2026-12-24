// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "parser.hpp"

using namespace lui;

namespace {
    // Shared by every test here. Values returned by literal() point into it,
    // so it must outlive them.
    StringTable strings;

    ExprPtr parse (std::string_view code) {
        return Parser::parse_expression (code, strings);
    }

    // Parses `code` as a single literal and returns its value
    Value literal (std::string_view code) {
        auto expr = parse (code);
        return std::get<Literal> (expr->node).value;
    }

    // The message of the error parsing `code` throws, or "" if it doesn't throw
    std::string parse_error (std::string_view code) {
        try {
            parse (code);
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }
}

TEST (Parser, IntLiteral) {
    Value v = literal ("42");
    EXPECT_TRUE (v.is_int());
    EXPECT_EQ (v.as_int(), 42);
}

TEST (Parser, ZeroIsInt) {
    EXPECT_TRUE (literal ("0").is_int());
}

TEST (Parser, DoubleLiterals) {
    for (std::string_view code : { "5.0", "5.", ".5", "2.25" }) {
        SCOPED_TRACE (code);
        EXPECT_TRUE (literal (code).is_double());
    }
    EXPECT_EQ (literal ("5.0").as_double(), 5.0);
    EXPECT_EQ (literal ("5.").as_double(), 5.0);
    EXPECT_EQ (literal (".5").as_double(), 0.5);
    EXPECT_EQ (literal ("2.25").as_double(), 2.25);
}

TEST (Parser, LargestIntLiteral) {
    Value v = literal ("9223372036854775807");
    EXPECT_TRUE (v.is_int());
    EXPECT_EQ (v.as_int(), 9223372036854775807);
}

TEST (Parser, IntLiteralTooLargeIsAnError) {
    EXPECT_EQ (parse_error ("9223372036854775808"),
               "error:1:1 integer literal '9223372036854775808' is too large");
    EXPECT_EQ (parse_error ("1 + 99999999999999999999"),
               "error:1:5 integer literal '99999999999999999999' is too large");
}

TEST (Parser, LargeDoubleLiteralIsFine) {
    Value v = literal ("9223372036854775808.0");
    EXPECT_TRUE (v.is_double());
}

TEST (Parser, BoolLiterals) {
    Value t = literal ("true");
    Value f = literal ("false");
    ASSERT_TRUE (t.is_bool());
    ASSERT_TRUE (f.is_bool());
    EXPECT_TRUE (t.as_bool());
    EXPECT_FALSE (f.as_bool());
}

TEST (Parser, NilLiteral) {
    EXPECT_TRUE (literal ("nil").is_nil());
}

TEST (Parser, ModuloIsMultiplicative) {
    // % binds like * and /: 1 + 7 % 3 is 1 + (7 % 3)
    auto expr = parse ("1 + 7 % 3");
    const auto& add = std::get<Binary> (expr->node);
    EXPECT_EQ (add.op, Token::add);
    EXPECT_EQ (std::get<Binary> (add.rhs->node).op, Token::modulo);
}

TEST (Parser, UnaryMinus) {
    auto expr = parse ("-5");
    const auto& u = std::get<Unary> (expr->node);
    EXPECT_EQ (u.op, Token::subtract);
    EXPECT_EQ (std::get<Literal> (u.operand->node).value.as_int(), 5);
}

TEST (Parser, Not) {
    auto expr = parse ("not true");
    EXPECT_EQ (std::get<Unary> (expr->node).op, Token::kw_not);
}

TEST (Parser, UnaryBindsTighterThanBinary) {
    // -2 * 3 is (-2) * 3, and 1 - -2 is 1 - (-2)
    auto mul = parse ("-2 * 3");
    const auto& m = std::get<Binary> (mul->node);
    EXPECT_EQ (m.op, Token::multiply);
    EXPECT_EQ (std::get<Unary> (m.lhs->node).op, Token::subtract);

    auto sub = parse ("1 - -2");
    const auto& s = std::get<Binary> (sub->node);
    EXPECT_EQ (s.op, Token::subtract);
    EXPECT_EQ (std::get<Unary> (s.rhs->node).op, Token::subtract);
}

TEST (Parser, UnaryNests) {
    auto expr = parse ("not not x");
    const auto& outer = std::get<Unary> (expr->node);
    EXPECT_EQ (std::get<Unary> (outer.operand->node).op, Token::kw_not);
}

TEST (Parser, UnaryWithoutOperandIsAnError) {
    EXPECT_EQ (parse_error ("-"), "error:1:2 expected an expression, found end of input");
    EXPECT_EQ (parse_error ("not"), "error:1:4 expected an expression, found end of input");
}

// ---------------------------------------------------------------------------
// String literals

TEST (Parser, AConditionalsElseReachesAsFarRightAsItCan) {
    // if c then 1 else 2 + 3 is if c then 1 else (2 + 3)
    auto expr          = parse ("if c then 1 else 2 + 3");
    const auto& node   = std::get<Conditional> (expr->node);
    const auto& branch = std::get<Binary> (node.otherwise->node);
    EXPECT_EQ (branch.op, Token::add);

    // Brackets end it sooner
    auto grouped = parse ("(if c then 1 else 2) + 3");
    EXPECT_TRUE (std::holds_alternative<Conditional> (std::get<Binary> (grouped->node).lhs->node));
}

TEST (Parser, ElseifIsAConditionalInTheElse) {
    auto expr        = parse ("if a then 1 elseif b then 2 else 3");
    const auto& node = std::get<Conditional> (expr->node);
    const auto& rest = std::get<Conditional> (node.otherwise->node);
    EXPECT_EQ (std::get<Literal> (rest.then->node).value.as_int(), 2);
    EXPECT_EQ (std::get<Literal> (rest.otherwise->node).value.as_int(), 3);
}

TEST (Parser, AConditionalNeedsAnElse) {
    EXPECT_EQ (parse_error ("if c then 1"), "error:1:12 expected 'else': a conditional expression needs one, so it always has a value, found end of input");
    EXPECT_EQ (parse_error ("if c then 1 elseif d then 2"), "error:1:28 expected 'else': a conditional expression needs one, so it always has a value, found end of input");
}

TEST (Parser, StringLiteral) {
    Value v = literal ("\"hi\"");
    ASSERT_TRUE (v.is_string());
    EXPECT_EQ (v.as_string()->view(), "hi");
}

TEST (Parser, EmptyStringLiteral) {
    Value v = literal ("\"\"");
    ASSERT_TRUE (v.is_string());
    EXPECT_EQ (v.as_string()->length(), 0u);
}

TEST (Parser, StringLiteralsAreInterned) {
    EXPECT_EQ (literal ("\"freq\"").as_string(), literal ("\"freq\"").as_string());
}

TEST (Parser, StringEscapes) {
    EXPECT_EQ (literal (R"("a\nb")").as_string()->view(), "a\nb");
    EXPECT_EQ (literal (R"("a\tb")").as_string()->view(), "a\tb");
    EXPECT_EQ (literal (R"("a\\b")").as_string()->view(), "a\\b");
    EXPECT_EQ (literal (R"("say \"hi\"")").as_string()->view(), "say \"hi\"");
    EXPECT_EQ (literal (R"("\\")").as_string()->view(), "\\");
    EXPECT_EQ (literal (R"("\n\n")").as_string()->view(), "\n\n");
}

TEST (Parser, InvalidEscapeIsAnError) {
    // The column points at the backslash
    EXPECT_EQ (parse_error (R"("ab\qc")"), "error:1:4 invalid escape sequence '\\q' in string");
    EXPECT_EQ (parse_error (R"(1 + "\x41")"), "error:1:6 invalid escape sequence '\\x' in string");
}

TEST (Parser, UnterminatedStringIsAnError) {
    EXPECT_EQ (parse_error ("\"hi"), "error:1:1 unterminated string");
    EXPECT_EQ (parse_error ("1 + \"hi"), "error:1:5 unterminated string");
}

// ---------------------------------------------------------------------------
// Concatenation

TEST (Parser, ConcatBindsLooserThanAdditive) {
    // "n" .. 1 + 2 is "n" .. (1 + 2)
    auto expr = parse ("\"n\" .. 1 + 2");
    const auto& c = std::get<Binary> (expr->node);
    EXPECT_EQ (c.op, Token::concat);
    EXPECT_EQ (std::get<Binary> (c.rhs->node).op, Token::add);
}

TEST (Parser, ConcatIsRightAssociative) {
    // a .. b .. c is a .. (b .. c)
    auto expr = parse ("a .. b .. c");
    const auto& outer = std::get<Binary> (expr->node);
    EXPECT_EQ (outer.op, Token::concat);
    EXPECT_TRUE (std::holds_alternative<Variable> (outer.lhs->node));
    EXPECT_EQ (std::get<Binary> (outer.rhs->node).op, Token::concat);
}

TEST (Parser, ConcatWithoutRightOperandIsAnError) {
    EXPECT_EQ (parse_error ("\"a\" .."), "error:1:7 expected an expression, found end of input");
}

// ---------------------------------------------------------------------------
// Comparison

TEST (Parser, ComparisonOperators) {
    for (auto [code, op] : { std::pair { "1 == 2", Token::equal }, { "1 != 2", Token::not_equal },
                             { "1 < 2", Token::less }, { "1 <= 2", Token::less_equal },
                             { "1 > 2", Token::greater }, { "1 >= 2", Token::greater_equal } }) {
        SCOPED_TRACE (code);
        EXPECT_EQ (std::get<Binary> (parse (code)->node).op, op);
    }
}

TEST (Parser, ComparisonBindsLooserThanArithmeticAndConcat) {
    // 1 + 2 < 4 is (1 + 2) < 4, and "a" .. "b" < "c" is ("a" .. "b") < "c"
    auto arith = parse ("1 + 2 < 4");
    const auto& a = std::get<Binary> (arith->node);
    EXPECT_EQ (a.op, Token::less);
    EXPECT_EQ (std::get<Binary> (a.lhs->node).op, Token::add);

    auto cat = parse ("\"a\" .. \"b\" < \"c\"");
    const auto& c = std::get<Binary> (cat->node);
    EXPECT_EQ (c.op, Token::less);
    EXPECT_EQ (std::get<Binary> (c.lhs->node).op, Token::concat);
}

TEST (Parser, EqualityBindsLooserThanComparison) {
    // a < b == c < d is (a < b) == (c < d)
    auto expr = parse ("a < b == c < d");
    const auto& eq = std::get<Binary> (expr->node);
    EXPECT_EQ (eq.op, Token::equal);
    EXPECT_EQ (std::get<Binary> (eq.lhs->node).op, Token::less);
    EXPECT_EQ (std::get<Binary> (eq.rhs->node).op, Token::less);
}

TEST (Parser, ComparisonIsLeftAssociative) {
    // 1 < 2 < 3 is (1 < 2) < 3
    auto expr = parse ("1 < 2 < 3");
    const auto& outer = std::get<Binary> (expr->node);
    EXPECT_EQ (std::get<Binary> (outer.lhs->node).op, Token::less);
}

// ---------------------------------------------------------------------------
// and / or

TEST (Parser, AndOr) {
    EXPECT_EQ (std::get<Logical> (parse ("a and b")->node).op, Token::kw_and);
    EXPECT_EQ (std::get<Logical> (parse ("a or b")->node).op, Token::kw_or);
}

TEST (Parser, AndBindsTighterThanOr) {
    // a or b and c is a or (b and c)
    auto expr = parse ("a or b and c");
    const auto& o = std::get<Logical> (expr->node);
    EXPECT_EQ (o.op, Token::kw_or);
    EXPECT_EQ (std::get<Logical> (o.rhs->node).op, Token::kw_and);
}

TEST (Parser, AndOrBindLooserThanEquality) {
    // a == 1 and b < 2 is (a == 1) and (b < 2)
    auto expr = parse ("a == 1 and b < 2");
    const auto& a = std::get<Logical> (expr->node);
    EXPECT_EQ (std::get<Binary> (a.lhs->node).op, Token::equal);
    EXPECT_EQ (std::get<Binary> (a.rhs->node).op, Token::less);
}

TEST (Parser, AndOrAreLeftAssociative) {
    auto expr = parse ("a or b or c");
    const auto& outer = std::get<Logical> (expr->node);
    EXPECT_TRUE (std::holds_alternative<Logical> (outer.lhs->node));
    EXPECT_TRUE (std::holds_alternative<Variable> (outer.rhs->node));
}

// ---------------------------------------------------------------------------
// return

namespace {
    std::string program_error (std::string_view code) {
        try {
            Parser::parse (code, strings);
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }
}

// ---------------------------------------------------------------------------
// Modules

namespace {
    std::string syntax_error (std::string_view code) {
        try {
            Parser::syntax (code, strings);
        } catch (const std::runtime_error& e) {
            return e.what();
        }
        return "";
    }
}

TEST (Parser, ImportUsesTheLastPartOfTheName) {
    const auto program = Parser::syntax ("import filters.biquad import filters.biquad as bq", strings);
    const auto& plain  = std::get<Import> (program[0]->node);
    EXPECT_EQ (plain.module, "filters.biquad");
    EXPECT_EQ (plain.alias, "biquad");
    EXPECT_TRUE (plain.names.empty());
    EXPECT_EQ (std::get<Import> (program[1]->node).alias, "bq");
}

TEST (Parser, FromImportsNames) {
    const auto program = Parser::syntax ("from filters.biquad import lowpass, Coeffs as C", strings);
    const auto& node   = std::get<Import> (program[0]->node);
    EXPECT_EQ (node.module, "filters.biquad");
    EXPECT_TRUE (node.alias.empty());
    ASSERT_EQ (node.names.size(), 2u);
    EXPECT_EQ (node.names[0].name, "lowpass");
    EXPECT_EQ (node.names[0].alias, "lowpass");
    EXPECT_EQ (node.names[1].name, "Coeffs");
    EXPECT_EQ (node.names[1].alias, "C");
}

TEST (Parser, ExportMarksADeclaration) {
    const auto program = Parser::syntax ("export var x = 1 export function f() end export type T = int var y = 2", strings);
    EXPECT_TRUE (std::get<VarAssign> (program[0]->node).exported);
    EXPECT_TRUE (std::get<VarAssign> (program[1]->node).exported);
    EXPECT_TRUE (std::get<TypeDecl> (program[2]->node).exported);
    EXPECT_FALSE (std::get<VarAssign> (program[3]->node).exported);
}

TEST (Parser, ImportsAndExportsAreOnlyAtTheTopLevel) {
    EXPECT_EQ (syntax_error ("function f() import a end"), "error:1:14 'import' only at the top level of a file");
    EXPECT_EQ (syntax_error ("if true then from a import b end"), "error:1:14 'from' only at the top level of a file");
    EXPECT_EQ (syntax_error ("while true do export var x = 1 end"), "error:1:15 'export' only at the top level of a file");
    EXPECT_EQ (syntax_error ("export x = 1"), "error:1:8 expected 'var', 'function', 'type', 'class' or 'interface' after 'export', found 'x'");
    EXPECT_EQ (syntax_error ("from a b"), "error:1:8 expected 'import' after the module name, found 'b'");
}

TEST (Parser, AClassHasFieldsAndMethods) {
    const auto program = Parser::syntax (R"(
        export class Counter
            count: int = 0
            function bump (by: int)
                self.count += by
            end
            step: int = 1
            function value(): int return self.count end
        end
    )", strings);
    const auto& node = std::get<ClassDecl> (program[0]->node);
    EXPECT_EQ (node.name, "Counter");
    EXPECT_TRUE (node.exported);
    ASSERT_EQ (node.fields.size(), 2u);
    EXPECT_EQ (node.fields[0].name, "count");
    EXPECT_EQ (node.fields[0].type.name, "int");
    EXPECT_EQ (std::get<Literal> (node.fields[0].value->node).value.as_int(), 0);
    EXPECT_EQ (node.fields[1].name, "step");
    ASSERT_EQ (node.methods.size(), 2u);
    EXPECT_EQ (node.methods[0].name, "bump");
    EXPECT_EQ (node.methods[1].name, "value");
    EXPECT_FALSE (std::get<ClassDecl> (Parser::syntax ("class Empty end", strings)[0]->node).exported);
}

TEST (Parser, AMethodsFirstParameterIsSelf) {
    const auto program = Parser::syntax ("class C function add (n: int): int return n end end", strings);
    const auto& f      = std::get<Function> (std::get<ClassDecl> (program[0]->node).methods[0].function->node);
    EXPECT_EQ (f.args, (std::vector<std::string> { "self", "n" }));
    EXPECT_EQ (f.arg_types[0]->name, "C");
    EXPECT_EQ (f.arg_types[1]->name, "int");
    EXPECT_EQ (f.result->name, "int");
    // A return's value can start with self
    const auto returns = Parser::syntax ("class C x: int = 0 function f(): int return self.x end end", strings);
    const auto& body   = std::get<Function> (std::get<ClassDecl> (returns[0]->node).methods[0].function->node).body;
    EXPECT_NE (std::get<Return> (body[0]->node).value, nullptr);
}

TEST (Parser, SelfIsAnExpressionInAMethod) {
    const auto program = Parser::syntax ("class C x: int = 0 function f() self.x = 1 var g = function() self.f() end end end", strings);
    const auto& body   = std::get<Function> (std::get<ClassDecl> (program[0]->node).methods[0].function->node).body;
    const auto& assign = std::get<IndexAssign> (body[0]->node);
    EXPECT_EQ (std::get<Variable> (assign.object->node).name, "self");
}

TEST (Parser, ClassErrors) {
    EXPECT_EQ (syntax_error ("print (self)"), "error:1:8 'self' is only in a class's methods, where it's the object the method was called on");
    EXPECT_EQ (syntax_error ("class C x: int = self end"), "error:1:18 'self' is only in a class's methods, where it's the object the method was called on");
    EXPECT_EQ (syntax_error ("class C x = 1 end"), "error:1:11 expected ':' and a type after the field name, found '='");
    EXPECT_EQ (syntax_error ("class C var x = 1 end"), "error:1:9 expected a field, 'function' or 'end' in a class, found 'var'");
    EXPECT_EQ (syntax_error ("class C function() end end"), "error:1:17 expected a method name, found '('");
    EXPECT_EQ (syntax_error ("function f() class C end end"), "error:1:14 'class' only at the top level of a file");
    EXPECT_EQ (syntax_error ("var self = 1"), "error:1:5 expected a variable name, found 'self'");
}

TEST (Parser, InterfacesListMethods) {
    const auto program = Parser::syntax (R"(
        interface Player
            function play (note: int, gain: double): bool
            function stop()
            function voices(): [int]
        end
        export interface Clock function now(): double end
    )", strings);
    const auto& node = std::get<InterfaceDecl> (program[0]->node);
    EXPECT_EQ (node.name, "Player");
    EXPECT_FALSE (node.exported);
    ASSERT_EQ (node.methods.size(), 3u);
    EXPECT_EQ (node.methods[0].name, "play");
    EXPECT_EQ (node.methods[0].type.kind, TypeExpr::function);
    ASSERT_EQ (node.methods[0].type.items.size(), 3u);
    EXPECT_EQ (node.methods[0].type.items[1].name, "double");
    EXPECT_TRUE (node.methods[0].type.has_result);
    EXPECT_TRUE (node.methods[1].type.items.empty());
    EXPECT_FALSE (node.methods[1].type.has_result);
    EXPECT_EQ (node.methods[2].type.items[0].kind, TypeExpr::array);
    EXPECT_TRUE (std::get<InterfaceDecl> (program[1]->node).exported);
}

TEST (Parser, InterfaceErrors) {
    EXPECT_EQ (syntax_error ("interface Clock function now(): double return 1 end end"), "error:1:40 expected 'function' or 'end' in an interface: it lists methods without bodies, as in function now(): double, found 'return'");
    EXPECT_EQ (syntax_error ("interface Clock now: double end"), "error:1:17 expected 'function' or 'end' in an interface: it lists methods without bodies, as in function now(): double, found 'now'");
    EXPECT_EQ (syntax_error ("interface Clock function set (t) end"), "error:1:32 expected ':' and the parameter's type: an interface gives every parameter's type, found ')'");
    EXPECT_EQ (syntax_error ("function f() interface Clock end end"), "error:1:14 'interface' only at the top level of a file");
    EXPECT_EQ (syntax_error ("var interface = 1"), "error:1:5 expected a variable name, found 'interface'");
}

// A class names the class it extends and the interfaces it means to
// satisfy after ':'. Which of the first is which is up to the type checker.
// A field without a starting value is set by init.
TEST (Parser, AClassCanNameInterfaces) {
    const auto program = Parser::syntax ("class Metronome : Base, Clock, timing.Ticker clock: Clock last: double = 0 end", strings);
    const auto& node   = std::get<ClassDecl> (program[0]->node);
    EXPECT_EQ (node.base->name, "Base");
    ASSERT_EQ (node.interfaces.size(), 2u);
    EXPECT_EQ (node.interfaces[0].name, "Clock");
    EXPECT_EQ (node.interfaces[1].name, "timing.Ticker");
    ASSERT_EQ (node.fields.size(), 2u);
    EXPECT_EQ (node.fields[0].value, nullptr);
    EXPECT_NE (node.fields[1].value, nullptr);
}

TEST (Parser, AClassCanExtendAnother) {
    const auto program = Parser::syntax (R"(
        class Circle : shapes.Shape
            radius: double = 1
            override function area(): double return super.area() + self.radius end
            function grow() end
        end
    )", strings);
    const auto& node = std::get<ClassDecl> (program[0]->node);
    ASSERT_NE (node.base, nullptr);
    EXPECT_EQ (node.base->name, "shapes.Shape");
    ASSERT_EQ (node.methods.size(), 2u);
    EXPECT_TRUE (node.methods[0].overrides);
    EXPECT_FALSE (node.methods[1].overrides);
    EXPECT_EQ (std::get<ClassDecl> (Parser::syntax ("class Shape end", strings)[0]->node).base, nullptr);
}

// super.name (...) is a call of a method on self, marked as super's
TEST (Parser, SuperCallsAMethodOnSelf) {
    const auto program = Parser::syntax ("class C : B function init (x: int) super.init (x, 2) end function f(): int return super.g().h end end", strings);
    const auto& node   = std::get<ClassDecl> (program[0]->node);
    const auto& init   = std::get<Function> (node.methods[0].function->node);
    const auto& call   = std::get<Call> (std::get<ExprStmt> (init.body[0]->node).expr->node);
    EXPECT_TRUE (call.super_call);
    ASSERT_EQ (call.args.size(), 2u);
    const auto& callee = std::get<Index> (call.callee->node);
    EXPECT_EQ (std::get<Variable> (callee.object->node).name, "self");
    EXPECT_EQ (std::get<Literal> (callee.key->node).value.as_string()->view(), "init");

    // super.g() can be followed by more, as any call can
    const auto& f     = std::get<Function> (node.methods[1].function->node);
    const auto& value = std::get<Return> (f.body[0]->node).value;
    const auto& index = std::get<Index> (value->node);
    EXPECT_TRUE (std::get<Call> (index.object->node).super_call);
}

TEST (Parser, ExtendingErrors) {
    EXPECT_EQ (syntax_error ("class C function f() super.f() end end"), "error:1:22 'super' is only in the methods of a class that extends another, where super.name (...) calls the base class's version");
    EXPECT_EQ (syntax_error ("print (super.f())"), "error:1:8 'super' is only in the methods of a class that extends another, where super.name (...) calls the base class's version");
    EXPECT_EQ (syntax_error ("class C : B function f() var g = super.f end end"), "error:1:42 expected '(' after super.f: super only calls a method, found 'end'");
    EXPECT_EQ (syntax_error ("class C : B function f() super = 1 end end"), "error:1:32 expected '.' and a method's name after 'super', as in super.init (...), found '='");
    EXPECT_EQ (syntax_error ("class C : B override x: int = 0 end"), "error:1:22 expected 'function' after 'override': only a method can override one of its base class's, found 'x'");
    EXPECT_EQ (syntax_error ("override function f() end"), "error:1:1 expected a statement, found 'override'");
    EXPECT_EQ (syntax_error ("var super = 1"), "error:1:5 expected a variable name, found 'super'");
}

TEST (Parser, AsBindsTighterThanBinaryOperators) {
    const auto program = Parser::syntax ("var a = s as C != nil var b = t.items[0] as C var c = s as A as B var d = not s as C", strings);
    const auto init    = [&] (std::size_t i) -> const Expr& { return *std::get<VarAssign> (program[i]->node).init; };

    // s as C != nil compares the conversion with nil
    const auto& compare = std::get<Binary> (init (0).node);
    EXPECT_EQ (compare.op, Token::not_equal);
    const auto& converted = std::get<Conversion> (compare.lhs->node);
    EXPECT_EQ (std::get<Variable> (converted.value->node).name, "s");
    EXPECT_EQ (converted.type->name, "C");

    // Fields and indexes come first
    EXPECT_TRUE (std::holds_alternative<Index> (std::get<Conversion> (init (1).node).value->node));

    // Conversions apply left to right
    const auto& outer = std::get<Conversion> (init (2).node);
    EXPECT_EQ (outer.type->name, "B");
    EXPECT_EQ (std::get<Conversion> (outer.value->node).type->name, "A");

    // `not` binds looser
    EXPECT_TRUE (std::holds_alternative<Conversion> (std::get<Unary> (init (3).node).operand->node));
}

TEST (Parser, AsErrors) {
    EXPECT_EQ (syntax_error ("var a = s as"), "error:1:13 expected a type, found end of input");
    EXPECT_EQ (syntax_error ("var a = s as 1"), "error:1:14 expected a type, found '1'");
}

TEST (Parser, ExternDeclaresCFunctions) {
    const auto program = Parser::syntax ("extern function floor (x: double): double export function tick() end", strings);
    const auto& node   = std::get<Extern> (program[0]->node);
    ASSERT_EQ (node.functions.size(), 2u);
    EXPECT_EQ (node.functions[0].name, "floor");
    EXPECT_EQ (node.functions[0].symbol, "floor");
    EXPECT_EQ (node.functions[0].params, std::vector<std::string> { "x" });
    EXPECT_EQ (node.functions[0].param_types[0].name, "double");
    EXPECT_EQ (node.functions[0].result->name, "double");
    EXPECT_FALSE (node.functions[0].exported);
    EXPECT_TRUE (node.functions[1].params.empty());
    EXPECT_EQ (node.functions[1].result, nullptr);
    EXPECT_TRUE (node.functions[1].exported);
    EXPECT_TRUE (std::get<Extern> (Parser::syntax ("extern end", strings)[0]->node).functions.empty());
}

TEST (Parser, ExternNamesALibraryAndCNames) {
    const auto program = Parser::syntax ("extern \"lilv-0\" function world_new(): int = \"lilv_world_new\" function lilv_free (x: int) end", strings);
    const auto& node   = std::get<Extern> (program[0]->node);
    ASSERT_EQ (node.functions.size(), 2u);
    EXPECT_EQ (node.functions[0].name, "world_new");
    EXPECT_EQ (node.functions[0].symbol, "lilv_world_new");
    EXPECT_EQ (node.functions[0].library, "lilv-0");
    EXPECT_EQ (node.functions[1].symbol, "lilv_free");
    EXPECT_EQ (node.functions[1].library, "lilv-0");
    EXPECT_EQ (std::get<Extern> (Parser::syntax ("extern function floor (x: double): double end", strings)[0]->node).functions[0].library, "");
}

TEST (Parser, ExternErrors) {
    EXPECT_EQ (syntax_error ("extern function f (x) end"), "error:1:21 expected ':' and a type after the parameter name: a C function's parameters need types, found ')'");
    EXPECT_EQ (syntax_error ("extern function f (x: int y: int) end"), "error:1:27 expected ',' or ')' after a parameter, found 'y'");
    EXPECT_EQ (syntax_error ("extern var x = 1 end"), "error:1:8 expected 'type', 'struct', 'function' or 'end' in an extern block, found 'var'");
    EXPECT_EQ (syntax_error ("extern function f() return 1 end"), "error:1:21 expected 'type', 'struct', 'function' or 'end' in an extern block, found 'return'");
    EXPECT_EQ (syntax_error ("extern function f()"), "error:1:20 expected 'type', 'struct', 'function' or 'end' in an extern block, found end of input");
    EXPECT_EQ (syntax_error ("function g() extern end end"), "error:1:14 'extern' only at the top level of a file");
    EXPECT_EQ (syntax_error ("extern \"\" end"), "error:1:8 expected a library's name, such as \"lilv-0\", or no name for C functions already in the program, found '\"\"'");
    EXPECT_EQ (syntax_error ("extern function f() = g end"), "error:1:23 expected the C function's name, in quotes, after '=', found 'g'");
    EXPECT_EQ (syntax_error ("extern function f() = \"\" end"), "error:1:23 expected the C function's name, in quotes, after '=', found '\"\"'");
}

TEST (Parser, ATypeNameCanBeAModulesType) {
    const auto program = Parser::syntax ("var c: biquad.Coeffs? = nil", strings);
    EXPECT_EQ (std::get<VarAssign> (program[0]->node).type->items[0].name, "biquad.Coeffs");
}

TEST (Parser, ReturnWithValue) {
    auto program = Parser::parse ("return 1 + 2", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& r = std::get<Return> (program[0]->node);
    ASSERT_NE (r.value, nullptr);
    EXPECT_EQ (std::get<Binary> (r.value->node).op, Token::add);
}

TEST (Parser, BareReturn) {
    auto program = Parser::parse ("print (1) return", strings);
    ASSERT_EQ (program.size(), 2u);
    EXPECT_EQ (std::get<Return> (program[1]->node).value, nullptr);
}

TEST (Parser, ReturnValueOnNextLine) {
    // Newlines don't end statements, so the next line is the returned value
    auto program = Parser::parse ("return\n1 + 2", strings);
    ASSERT_EQ (program.size(), 1u);
    EXPECT_NE (std::get<Return> (program[0]->node).value, nullptr);
}

TEST (Parser, StatementAfterReturnIsAnError) {
    EXPECT_EQ (program_error ("return 1 print (2)"), "error:1:10 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return 1\nx = 2"), "error:2:1 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return\nvar x = 2"), "error:2:1 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return return"), "error:1:8 'return' must be the last statement in its block");
}

TEST (Parser, TrailingInputAfterReturnIsAnError) {
    EXPECT_EQ (program_error ("return 1 2"), "error:1:10 'return' must be the last statement in its block");
}

TEST (Parser, AnyStatementAfterReturnIsAnError) {
    EXPECT_EQ (program_error ("return 1 while true do end"), "error:1:10 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return 1 if x then end"), "error:1:10 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return 1 function f() end"), "error:1:10 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return while true do end"), "error:1:8 'return' must be the last statement in its block");
    // `if` after `return` begins a conditional expression: the value
    EXPECT_EQ (program_error ("return if x then end"), "error:1:18 expected an expression, found 'end'");
    EXPECT_EQ (program_error ("while x do return 1 x = 2 end"), "error:1:21 'return' must be the last statement in its block");
}

TEST (Parser, ReturnAFunction) {
    auto program = Parser::parse ("return function (x) return x end", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& r = std::get<Return> (program[0]->node);
    ASSERT_NE (r.value, nullptr);
    EXPECT_TRUE (std::holds_alternative<Function> (r.value->node));
}

TEST (Parser, ReturnValueCanStartWithAnyExpressionToken) {
    for (const char* code : { "return 1", "return \"s\"", "return x", "return true", "return false", "return nil",
                              "return (1)", "return -1", "return not x", "return f (1)" }) {
        auto program = Parser::parse (code, strings);
        ASSERT_EQ (program.size(), 1u) << code;
        EXPECT_NE (std::get<Return> (program[0]->node).value, nullptr) << code;
    }
}

// ---------------------------------------------------------------------------
// Semicolons

TEST (Parser, SemicolonsAreOptional) {
    EXPECT_EQ (Parser::parse ("var x = 1 print (x)", strings).size(), 2u);
    EXPECT_EQ (Parser::parse ("var x = 1; print (x)", strings).size(), 2u);
    EXPECT_EQ (Parser::parse ("var x = 1; print (x);", strings).size(), 2u);
}

TEST (Parser, ExtraSemicolonsAreIgnored) {
    EXPECT_EQ (Parser::parse (";;var x = 1;;; print (x);;", strings).size(), 2u);
    EXPECT_EQ (Parser::parse (";", strings).size(), 0u);
    EXPECT_EQ (Parser::parse (";;;", strings).size(), 0u);
}

TEST (Parser, SemicolonAfterReturn) {
    auto program = Parser::parse ("return 1;", strings);
    ASSERT_EQ (program.size(), 1u);
    EXPECT_NE (std::get<Return> (program[0]->node).value, nullptr);

    auto bare = Parser::parse ("print (1) return;;", strings);
    ASSERT_EQ (bare.size(), 2u);
    EXPECT_EQ (std::get<Return> (bare[1]->node).value, nullptr);
}

TEST (Parser, SemicolonDoesNotAllowStatementsAfterReturn) {
    EXPECT_EQ (program_error ("return 1; print (2)"), "error:1:11 'return' must be the last statement in its block");
    EXPECT_EQ (program_error ("return; x = 1"), "error:1:9 'return' must be the last statement in its block");
}

TEST (Parser, SemicolonInsideExpressionIsAnError) {
    EXPECT_EQ (program_error ("print (1 +; 2)"), "error:1:11 expected an expression, found ';'");
    EXPECT_EQ (program_error ("var x = ;"), "error:1:9 expected an expression, found ';'");
}

// ---------------------------------------------------------------------------
// if statements

TEST (Parser, IfThen) {
    auto program = Parser::parse ("if x then print (1) end", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& node = std::get<If> (program[0]->node);
    ASSERT_EQ (node.branches.size(), 1u);
    EXPECT_TRUE (std::holds_alternative<Variable> (node.branches[0].condition->node));
    EXPECT_EQ (node.branches[0].body.size(), 1u);
    EXPECT_TRUE (node.otherwise.empty());
}

TEST (Parser, IfElseifElse) {
    auto program = Parser::parse ("if a then print (1) elseif b then print (2) print (3) elseif c then else print (4) end", strings);
    const auto& node = std::get<If> (program[0]->node);
    ASSERT_EQ (node.branches.size(), 3u);
    EXPECT_EQ (node.branches[0].body.size(), 1u);
    EXPECT_EQ (node.branches[1].body.size(), 2u);
    EXPECT_EQ (node.branches[2].body.size(), 0u);   // empty blocks are allowed
    EXPECT_EQ (node.otherwise.size(), 1u);
}

TEST (Parser, NestedIf) {
    auto program = Parser::parse ("if a then if b then print (1) end print (2) end", strings);
    const auto& outer = std::get<If> (program[0]->node);
    ASSERT_EQ (outer.branches[0].body.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<If> (outer.branches[0].body[0]->node));
}

TEST (Parser, IfAcrossLinesWithSemicolons) {
    auto program = Parser::parse ("if a then\n  print (1);\n  print (2);\nend;\nprint (3)", strings);
    ASSERT_EQ (program.size(), 2u);
    EXPECT_EQ (std::get<If> (program[0]->node).branches[0].body.size(), 2u);
}

TEST (Parser, IfMissingThenIsAnError) {
    EXPECT_EQ (program_error ("if x print (1) end"), "error:1:6 expected 'then' after the condition, found 'print'");
}

TEST (Parser, IfMissingEndIsAnError) {
    EXPECT_EQ (program_error ("print (0)\nif x then\n  print (1)"),
               "error:3:12 expected 'end' to close the 'if' on line 2, found end of input");
}

TEST (Parser, StrayEndIsAnError) {
    EXPECT_EQ (program_error ("print (1) end"), "error:1:11 expected a statement, found 'end'");
    EXPECT_EQ (program_error ("else"), "error:1:1 expected a statement, found 'else'");
}

TEST (Parser, ReturnAsLastStatementInIfBlock) {
    auto program = Parser::parse ("if x then return 1 elseif y then return else return 3 end print (4)", strings);
    ASSERT_EQ (program.size(), 2u);
    const auto& node = std::get<If> (program[0]->node);
    EXPECT_TRUE (std::holds_alternative<Return> (node.branches[0].body[0]->node));
    EXPECT_EQ (std::get<Return> (node.branches[1].body[0]->node).value, nullptr);
    EXPECT_TRUE (std::holds_alternative<Return> (node.otherwise[0]->node));
}

TEST (Parser, StatementAfterReturnInIfBlockIsAnError) {
    EXPECT_EQ (program_error ("if x then return 1 print (2) end"),
               "error:1:20 'return' must be the last statement in its block");
}

// ---------------------------------------------------------------------------
// Calls

TEST (Parser, Call) {
    auto expr = parse ("f (1, 2 + 3)");
    const auto& call = std::get<Call> (expr->node);
    EXPECT_EQ (std::get<Variable> (call.callee->node).name, "f");
    ASSERT_EQ (call.args.size(), 2u);
    EXPECT_EQ (std::get<Literal> (call.args[0]->node).value, Value (1));
    EXPECT_EQ (std::get<Binary> (call.args[1]->node).op, Token::add);
}

TEST (Parser, CallWithoutArguments) {
    auto expr = parse ("f()");
    EXPECT_TRUE (std::get<Call> (expr->node).args.empty());
}

TEST (Parser, CallArgumentsCanBeCalls) {
    auto expr = parse ("f (g (x))");
    const auto& outer = std::get<Call> (expr->node);
    ASSERT_EQ (outer.args.size(), 1u);
    EXPECT_TRUE (std::holds_alternative<Call> (outer.args[0]->node));
}

TEST (Parser, ChainedCalls) {
    // make() (1): calls whatever make() returns
    auto expr = parse ("make() (1)");
    const auto& outer = std::get<Call> (expr->node);
    ASSERT_EQ (outer.args.size(), 1u);
    const auto& inner = std::get<Call> (outer.callee->node);
    EXPECT_EQ (std::get<Variable> (inner.callee->node).name, "make");
    EXPECT_TRUE (inner.args.empty());
}

TEST (Parser, CallBindsTighterThanUnary) {
    // -f (x) is -(f (x))
    auto expr = parse ("-f (x)");
    const auto& u = std::get<Unary> (expr->node);
    EXPECT_TRUE (std::holds_alternative<Call> (u.operand->node));
}

TEST (Parser, CallBindsTighterThanBinary) {
    auto expr = parse ("f (1) + g (2)");
    const auto& b = std::get<Binary> (expr->node);
    EXPECT_TRUE (std::holds_alternative<Call> (b.lhs->node));
    EXPECT_TRUE (std::holds_alternative<Call> (b.rhs->node));
}

TEST (Parser, AnyExpressionCanBeCalled) {
    // Whether the callee is a function is checked when the program runs
    EXPECT_TRUE (std::holds_alternative<Call> (parse ("(f) (1)")->node));
    EXPECT_TRUE (std::holds_alternative<Call> (parse ("1 (2)")->node));
}

TEST (Parser, UnclosedCallIsAnError) {
    EXPECT_NE (parse_error ("f (1, 2"), "");
    EXPECT_NE (parse_error ("f (1,)"), "");
    EXPECT_NE (parse_error ("f (1 2)"), "");
}

TEST (Parser, CallStatement) {
    auto program = Parser::parse ("f (1) g()", strings);
    ASSERT_EQ (program.size(), 2u);
    const auto& stmt = std::get<ExprStmt> (program[0]->node);
    EXPECT_TRUE (std::holds_alternative<Call> (stmt.expr->node));
}

TEST (Parser, AssignmentIsStillAStatement) {
    auto program = Parser::parse ("x = f (1)", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& assign = std::get<Assign> (program[0]->node);
    EXPECT_EQ (assign.name, "x");
    EXPECT_TRUE (std::holds_alternative<Call> (assign.expr->node));
}

TEST (Parser, CannotAssignToACall) {
    EXPECT_NE (program_error ("f (1) = 2"), "");
}

// ---------------------------------------------------------------------------
// Functions

TEST (Parser, FunctionExpression) {
    auto expr = parse ("function (a, b) return a + b end");
    const auto& f = std::get<Function> (expr->node);
    ASSERT_EQ (f.args.size(), 2u);
    EXPECT_EQ (f.args[0], "a");
    EXPECT_EQ (f.args[1], "b");
    ASSERT_EQ (f.body.size(), 1u);
    EXPECT_TRUE (std::holds_alternative<Return> (f.body[0]->node));
}

TEST (Parser, FunctionWithoutParametersOrBody) {
    auto expr = parse ("function() end");
    const auto& f = std::get<Function> (expr->node);
    EXPECT_TRUE (f.args.empty());
    EXPECT_TRUE (f.body.empty());
}

TEST (Parser, FunctionStatementDeclaresAVariable) {
    // function add (a, b) ... end is var add = function (a, b) ... end
    auto program = Parser::parse ("function add (a, b) return a + b end", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& var = std::get<VarAssign> (program[0]->node);
    EXPECT_EQ (var.name, "add");
    const auto& f = std::get<Function> (var.init->node);
    EXPECT_EQ (f.args.size(), 2u);
    EXPECT_EQ (f.body.size(), 1u);
}

TEST (Parser, FunctionAsArgument) {
    auto expr = parse ("apply (function (x) return x end, 1)");
    const auto& call = std::get<Call> (expr->node);
    ASSERT_EQ (call.args.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<Function> (call.args[0]->node));
}

TEST (Parser, FunctionMissingEndIsAnError) {
    EXPECT_EQ (program_error ("var f = function (a) print (a)"),
               "error:1:31 expected 'end' after function body, found end of input");
}

TEST (Parser, FunctionParametersMustBeNames) {
    EXPECT_EQ (program_error ("var f = function (1) end"), "error:1:19 expected a parameter name, found '1'");
    EXPECT_NE (program_error ("var f = function (a, ) end"), "");
    EXPECT_NE (program_error ("var f = function (a b) end"), "");
}

TEST (Parser, FunctionStatementNeedsAName) {
    EXPECT_EQ (program_error ("function 1 () end"), "error:1:10 expected a function name, found '1'");
    EXPECT_EQ (program_error ("function() end"), "error:1:9 expected a function name, found '('");
}

TEST (Parser, ReturnMustBeLastInFunctionBody) {
    EXPECT_NE (program_error ("function f() return 1 print (2) end"), "");
}

// ---------------------------------------------------------------------------
// while loops

TEST (Parser, While) {
    auto program = Parser::parse ("while x < 3 do x = x + 1 print (x) end", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& loop = std::get<While> (program[0]->node);
    EXPECT_EQ (std::get<Binary> (loop.condition->node).op, Token::less);
    ASSERT_EQ (loop.body.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<Assign> (loop.body[0]->node));
    EXPECT_TRUE (std::holds_alternative<ExprStmt> (loop.body[1]->node));
}

TEST (Parser, WhileWithEmptyBody) {
    auto program = Parser::parse ("while false do end", strings);
    EXPECT_TRUE (std::get<While> (program[0]->node).body.empty());
}

TEST (Parser, WhileAcrossLines) {
    auto program = Parser::parse ("while x do\n  print (x);\n  x = false\nend\nprint (1)", strings);
    ASSERT_EQ (program.size(), 2u);
    EXPECT_EQ (std::get<While> (program[0]->node).body.size(), 2u);
}

TEST (Parser, NestedWhile) {
    auto program = Parser::parse ("while a do while b do end if c then end end", strings);
    const auto& outer = std::get<While> (program[0]->node);
    ASSERT_EQ (outer.body.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<While> (outer.body[0]->node));
    EXPECT_TRUE (std::holds_alternative<If> (outer.body[1]->node));
}

TEST (Parser, ReturnAsLastStatementInWhile) {
    auto program = Parser::parse ("function f() while true do return 1 end end", strings);
    const auto& f = std::get<Function> (std::get<VarAssign> (program[0]->node).init->node);
    const auto& loop = std::get<While> (f.body[0]->node);
    EXPECT_TRUE (std::holds_alternative<Return> (loop.body[0]->node));
}

TEST (Parser, WhileMissingDoIsAnError) {
    EXPECT_EQ (program_error ("while x print (1) end"), "error:1:9 expected 'do' after while condition, found 'print'");
}

TEST (Parser, WhileMissingEndIsAnError) {
    EXPECT_EQ (program_error ("print (0)\nwhile x do\n  print (1)"),
               "error:3:12 expected 'end' to close the 'while' on line 2, found end of input");
}

TEST (Parser, WhileMissingConditionIsAnError) {
    EXPECT_EQ (program_error ("while do end"), "error:1:7 expected an expression, found 'do'");
}

// ---------------------------------------------------------------------------
// Tables

TEST (Parser, EmptyTableConstructor) {
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (parse ("{}")->node));
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (parse ("{ }")->node));
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (parse ("{\n}")->node));
}

TEST (Parser, TableConstructorInExpressions) {
    auto program = Parser::parse ("var t = {} f ({}, {}) return {}", strings);
    ASSERT_EQ (program.size(), 3u);
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (std::get<VarAssign> (program[0]->node).init->node));
    const auto& call = std::get<Call> (std::get<ExprStmt> (program[1]->node).expr->node);
    ASSERT_EQ (call.args.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (call.args[0]->node));
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (std::get<Return> (program[2]->node).value->node));
}

TEST (Parser, UnclosedTableConstructorIsAnError) {
    EXPECT_EQ (parse_error ("{"), "error:1:2 expected '}' to close the table, found end of input");
    EXPECT_EQ (parse_error ("{ 1, 2"), "error:1:7 expected '}' to close the table, found end of input");
    EXPECT_EQ (parse_error ("{ 1 2 }"), "error:1:5 expected '}' to close the table, found '2'");   // entries need a separator
}

TEST (Parser, PositionalEntries) {
    auto expr = parse ("{ 10, 20 + 1, f (x) }");
    const auto& t = std::get<TableConstructor> (expr->node);
    ASSERT_EQ (t.entries.size(), 3u);
    EXPECT_EQ (t.positional, 3u);
    for (const auto& e : t.entries)
        EXPECT_EQ (e.key, nullptr);
    EXPECT_EQ (std::get<Literal> (t.entries[0].value->node).value, Value (10));
    EXPECT_TRUE (std::holds_alternative<Binary> (t.entries[1].value->node));
    EXPECT_TRUE (std::holds_alternative<Call> (t.entries[2].value->node));
}

TEST (Parser, NamedEntries) {
    auto expr = parse ("{ freq = 440, gain = 0.5 }");
    const auto& t = std::get<TableConstructor> (expr->node);
    ASSERT_EQ (t.entries.size(), 2u);
    EXPECT_EQ (t.positional, 0u);
    const auto& key = std::get<Literal> (t.entries[0].key->node).value;
    ASSERT_TRUE (key.is_string());
    EXPECT_EQ (key.as_string()->view(), "freq");
}

TEST (Parser, BracketedKeyEntries) {
    auto expr = parse ("{ [1 + 1] = \"two\", [\"x\"] = 1 }");
    const auto& t = std::get<TableConstructor> (expr->node);
    ASSERT_EQ (t.entries.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<Binary> (t.entries[0].key->node));
    EXPECT_EQ (t.positional, 0u);
}

TEST (Parser, MixedEntriesAndSeparators) {
    auto expr = parse ("{ 1; x = 2, [3] = 4; 5, }");
    const auto& t = std::get<TableConstructor> (expr->node);
    EXPECT_EQ (t.entries.size(), 4u);
    EXPECT_EQ (t.positional, 2u);
}

TEST (Parser, NameFollowedByEqualityIsAPositionalEntry) {
    // `x == 1` is a comparison, not the entry `x = ...`
    auto expr = parse ("{ x == 1 }");
    const auto& t = std::get<TableConstructor> (expr->node);
    ASSERT_EQ (t.entries.size(), 1u);
    EXPECT_EQ (t.entries[0].key, nullptr);
    EXPECT_EQ (std::get<Binary> (t.entries[0].value->node).op, Token::equal);
}

TEST (Parser, NestedTables) {
    auto expr = parse ("{ { 1, 2 }, inner = {} }");
    const auto& t = std::get<TableConstructor> (expr->node);
    ASSERT_EQ (t.entries.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (t.entries[0].value->node));
    EXPECT_TRUE (std::holds_alternative<TableConstructor> (t.entries[1].value->node));
}

TEST (Parser, TableConstructorAcrossLines) {
    auto expr = parse ("{\n  freq = 440,\n  gain = 0.5,\n}");
    EXPECT_EQ (std::get<TableConstructor> (expr->node).entries.size(), 2u);
}

TEST (Parser, BadTableEntriesAreErrors) {
    EXPECT_EQ (parse_error ("{ [1 = 2 }"), "error:1:6 expected ']' after the key, found '='");
    EXPECT_EQ (parse_error ("{ [1] 2 }"), "error:1:7 expected '=' after the key, found '2'");
    EXPECT_EQ (parse_error ("{ x = }"), "error:1:7 expected an expression, found '}'");
    EXPECT_EQ (parse_error ("{ , }"), "error:1:3 expected an expression, found ','");
}

// ---------------------------------------------------------------------------
// Indexing

TEST (Parser, Index) {
    auto expr = parse ("t[i + 1]");
    const auto& index = std::get<Index> (expr->node);
    EXPECT_EQ (std::get<Variable> (index.object->node).name, "t");
    EXPECT_EQ (std::get<Binary> (index.key->node).op, Token::add);
}

TEST (Parser, FieldIsAStringIndex) {
    auto expr = parse ("t.freq");
    const auto& index = std::get<Index> (expr->node);
    const auto& key   = std::get<Literal> (index.key->node).value;
    ASSERT_TRUE (key.is_string());
    EXPECT_EQ (key.as_string()->view(), "freq");
}

TEST (Parser, KeywordsAreNotFieldNames) {
    EXPECT_EQ (parse_error ("t.end"), "error:1:3 expected a field name after '.', found 'end'");
    EXPECT_NE (parse_error ("t."), "");
    EXPECT_NE (parse_error ("t.1"), "");
}

TEST (Parser, ChainedIndexesFieldsAndCalls) {
    // t.items[0] (x) is ((t.items)[0]) (x)
    auto expr = parse ("t.items[0] (x)");
    const auto& call  = std::get<Call> (expr->node);
    const auto& outer = std::get<Index> (call.callee->node);
    EXPECT_EQ (std::get<Literal> (outer.key->node).value, Value (0));
    const auto& inner = std::get<Index> (outer.object->node);
    EXPECT_EQ (std::get<Variable> (inner.object->node).name, "t");
}

TEST (Parser, IndexTheResultOfACall) {
    auto expr = parse ("f()[1].x");
    const auto& field = std::get<Index> (expr->node);
    const auto& index = std::get<Index> (field.object->node);
    EXPECT_TRUE (std::holds_alternative<Call> (index.object->node));
}

TEST (Parser, IndexBindsTighterThanUnaryAndBinary) {
    auto expr = parse ("-t[0] + t.x");
    const auto& b = std::get<Binary> (expr->node);
    EXPECT_TRUE (std::holds_alternative<Index> (std::get<Unary> (b.lhs->node).operand->node));
    EXPECT_TRUE (std::holds_alternative<Index> (b.rhs->node));
}

TEST (Parser, IndexATableConstructor) {
    EXPECT_TRUE (std::holds_alternative<Index> (parse ("{ 1, 2 }[0]")->node));
    EXPECT_TRUE (std::holds_alternative<Index> (parse ("{ x = 1 }.x")->node));
}

TEST (Parser, UnclosedIndexIsAnError) {
    EXPECT_EQ (parse_error ("t[0"), "error:1:4 expected ']' after the index, found end of input");
    EXPECT_NE (parse_error ("t[]"), "");
}

TEST (Parser, IndexAssignment) {
    auto program = Parser::parse ("t[0] = 1 t.x = 2 t.a.b[c] = 3", strings);
    ASSERT_EQ (program.size(), 3u);
    const auto& a = std::get<IndexAssign> (program[0]->node);
    EXPECT_EQ (std::get<Variable> (a.object->node).name, "t");
    EXPECT_EQ (std::get<Literal> (a.key->node).value, Value (0));
    EXPECT_EQ (std::get<Literal> (a.value->node).value, Value (1));
    const auto& b = std::get<IndexAssign> (program[1]->node);
    EXPECT_EQ (std::get<Literal> (b.key->node).value.as_string()->view(), "x");
    const auto& c = std::get<IndexAssign> (program[2]->node);
    EXPECT_TRUE (std::holds_alternative<Index> (c.object->node));   // t.a.b
    EXPECT_TRUE (std::holds_alternative<Variable> (c.key->node));   // c
}

TEST (Parser, IndexIsStillAnExpressionStatement) {
    auto program = Parser::parse ("t.handler (1)", strings);
    ASSERT_EQ (program.size(), 1u);
    EXPECT_TRUE (std::holds_alternative<Call> (std::get<ExprStmt> (program[0]->node).expr->node));
}

TEST (Parser, CantAssignToOtherExpressions) {
    const std::string message = "can't assign to this expression: only a variable, t[key] or t.name can be assigned";
    EXPECT_EQ (program_error ("f() = 1"), "error:1:5 " + message);
    EXPECT_EQ (program_error ("a + b = 1"), "error:1:7 " + message);
}

// ---------------------------------------------------------------------------
// Updating assignments

TEST (Parser, UpdatingAVariableIsAnAssignmentOfABinary) {
    auto program = Parser::parse ("x *= 2 + 3", strings);
    ASSERT_EQ (program.size(), 1u);
    const auto& assign = std::get<Assign> (program[0]->node);
    EXPECT_EQ (assign.name, "x");
    const auto& binary = std::get<Binary> (assign.expr->node);
    EXPECT_EQ (binary.op, Token::multiply);
    EXPECT_EQ (std::get<Variable> (binary.lhs->node).name, "x");
    EXPECT_EQ (std::get<Binary> (binary.rhs->node).op, Token::add);   // the whole right side: x * (2 + 3)
}

TEST (Parser, UpdatingAnIndex) {
    auto program = Parser::parse ("t.x ..= \"!\" t[0]--", strings);
    ASSERT_EQ (program.size(), 2u);
    EXPECT_EQ (std::get<IndexUpdate> (program[0]->node).op, Token::concat);
    EXPECT_EQ (std::get<IndexUpdate> (program[1]->node).op, Token::subtract);
}

TEST (Parser, IncrementsNeedNoSeparator) {
    EXPECT_EQ (Parser::parse ("i++ j-- k++ print (i)", strings).size(), 4u);
    EXPECT_EQ (Parser::parse ("x = y i++", strings).size(), 2u);
}

TEST (Parser, IncrementIsNotAnExpression) {
    EXPECT_EQ (program_error ("x = i++"), "error:1:6 expected a statement, found '++'");
    EXPECT_EQ (program_error ("print (i++)"), "error:1:9 expected ')' after the arguments, found '++'");
    EXPECT_EQ (program_error ("++i"), "error:1:1 expected a statement, found '++'");
    EXPECT_EQ (program_error ("x = --i"), "error:1:5 expected an expression, found '--'");
}

TEST (Parser, OnlyVariablesAndIndexesCanBeUpdated) {
    const std::string message = "can't assign to this expression: only a variable, t[key] or t.name can be assigned";
    EXPECT_EQ (program_error ("f()++"), "error:1:4 " + message);
    EXPECT_EQ (program_error ("a + b += 1"), "error:1:7 " + message);
}

TEST (Parser, VarNeedsAPlainAssignment) {
    EXPECT_THROW (Parser::parse ("var x += 1", strings), std::runtime_error);
}

TEST (Parser, CommentsDontMoveErrorPositions) {
    EXPECT_EQ (program_error ("# first\nx = # second\n  )"), "error:3:3 expected an expression, found ')'");
}

// ---------------------------------------------------------------------------
// Bitwise operators

TEST (Parser, HexLiteralErrors) {
    EXPECT_EQ (program_error ("x = 0x10000000000000000"), "error:1:5 integer literal '0x10000000000000000' is too large");
    EXPECT_EQ (program_error ("x = 0x"), "error:1:5 expected an expression, found '0x'");
}

TEST (Parser, BitwiseNotCanStartAReturnValue) {
    auto program = Parser::parse ("return ~1", strings);
    EXPECT_NE (std::get<Return> (program[0]->node).value, nullptr);
}

// ---------------------------------------------------------------------------
// break and continue

TEST (Parser, BreakAndContinueInALoop) {
    auto program  = Parser::parse ("while true do break continue end", strings);
    const auto& w = std::get<While> (program[0]->node);
    ASSERT_EQ (w.body.size(), 2u);
    EXPECT_TRUE (std::holds_alternative<Break> (w.body[0]->node));
    EXPECT_TRUE (std::holds_alternative<Continue> (w.body[1]->node));
}

TEST (Parser, BreakInsideBlocksInsideALoop) {
    EXPECT_NO_THROW (Parser::parse ("while a do if b then break elseif c then continue else while d do break end end end", strings));
}

TEST (Parser, BreakOutsideALoopIsAnError) {
    EXPECT_EQ (program_error ("break"), "error:1:1 'break' outside a loop");
    EXPECT_EQ (program_error ("if a then continue end"), "error:1:11 'continue' outside a loop");
    EXPECT_EQ (program_error ("while a do end break"), "error:1:16 'break' outside a loop");
    EXPECT_EQ (program_error ("function f() break end"), "error:1:14 'break' outside a loop");
}

TEST (Parser, FunctionInsideALoopCantLeaveIt) {
    EXPECT_EQ (program_error ("while a do var f = function() continue end end"), "error:1:31 'continue' outside a loop");
    // and the loop is still a loop after the function
    EXPECT_NO_THROW (Parser::parse ("while a do function f() end break end", strings));
}

TEST (Parser, LoopInsideAFunctionInsideALoop) {
    EXPECT_NO_THROW (Parser::parse ("while a do function f() while b do break end end end", strings));
}

TEST (Parser, StatementsMayFollowBreak) {
    EXPECT_NO_THROW (Parser::parse ("while a do break print (1) end", strings));
}

// ---------------------------------------------------------------------------
// Nesting limit

namespace {
    std::string repeat (std::string_view text, int times) {
        std::string out;
        for (int i = 0; i < times; ++i)
            out += text;
        return out;
    }

    bool too_deep (std::string_view code) {
        return program_error (code).ends_with (" nesting too deep");
    }
}

TEST (Parser, HeightCountsTheLongestPathDown) {
    auto program = Parser::parse ("print (1 + 2 * 3)", strings);
    // ExprStmt, Call, Binary +, Binary *, Literal 3
    EXPECT_EQ (program[0]->height, 5u);
    program = Parser::parse ("if a then while b do x = 1 end end", strings);
    // If, While, Assign, Literal
    EXPECT_EQ (program[0]->height, 4u);
}

TEST (Parser, NestingUpToTheLimitIsAllowed) {
    // 200 nodes on the longest path: ExprStmt, Call, then the rest
    EXPECT_FALSE (too_deep ("print (" + repeat ("- ", 197) + "1)"));
    EXPECT_FALSE (too_deep ("print (a" + repeat (" + a", 197) + ")"));
    // If, then Assign and Literal
    EXPECT_FALSE (too_deep (repeat ("if a then ", 198) + "x = 1" + repeat (" end", 198)));
    // Parentheses make no nodes, but each one is a level of the parser's
    // recursion, as are the whole script and the argument list
    EXPECT_FALSE (too_deep ("print " + repeat ("(", 198) + "1" + repeat (")", 198)));
}

TEST (Parser, NestingPastTheLimitIsAnError) {
    EXPECT_TRUE (too_deep ("print (" + repeat ("- ", 198) + "1)"));
    EXPECT_TRUE (too_deep ("print (a" + repeat (" + a", 198) + ")"));
    EXPECT_TRUE (too_deep (repeat ("if a then ", 199) + "x = 1" + repeat (" end", 199)));
    EXPECT_TRUE (too_deep ("print " + repeat ("(", 199) + "1" + repeat (")", 199)));
    EXPECT_EQ (program_error ("print (" + repeat ("- ", 198) + "1)"), "error:1:404 nesting too deep");
}

TEST (Parser, EveryKindOfNestingIsLimited) {
    // Far past the limit, for each kind of nesting
    constexpr int deep = 100000;
    EXPECT_TRUE (too_deep ("print " + repeat ("(", deep) + "1" + repeat (")", deep)));
    EXPECT_TRUE (too_deep ("print (" + repeat ("- ", deep) + "1)"));
    EXPECT_TRUE (too_deep ("print (" + repeat ("not ", deep) + "1)"));
    EXPECT_TRUE (too_deep ("print (a" + repeat (" + a", deep) + ")"));
    EXPECT_TRUE (too_deep ("print (a" + repeat (" or a", deep) + ")"));
    EXPECT_TRUE (too_deep ("print (a" + repeat (" .. a", deep) + ")"));
    EXPECT_TRUE (too_deep ("print (t" + repeat (".a", deep) + ")"));
    EXPECT_TRUE (too_deep ("print (f" + repeat (" ()", deep) + ")"));
    EXPECT_TRUE (too_deep ("x = " + repeat ("{ ", deep) + repeat ("}", deep)));
    EXPECT_TRUE (too_deep ("x = " + repeat ("function() return ", deep) + "1" + repeat (" end", deep)));
    EXPECT_TRUE (too_deep (repeat ("while a do ", deep) + repeat ("end ", deep)));
    // Chains in parentheses add up along the path down
    EXPECT_TRUE (too_deep ("print ((a" + repeat (" + a", 120) + ")" + repeat (" + a", 120) + ")"));
}
