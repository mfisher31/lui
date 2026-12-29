// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "ffi.hpp"
#include "stateimpl.hpp"
#include "testlib.hpp"

using namespace lui;

namespace {
    // The modules every test here can import, by name
    const std::map<std::string, std::string> sources {
        { "filters.biquad", R"(
            export type Coeffs = { b0: double, a1: double }
            var made = 0
            export function lowpass (cutoff: double): Coeffs
                made++
                return { b0 = cutoff, a1 = 0.5 }
            end
            export function count(): int return made end
            export var name = "biquad"
            print ("biquad runs")
        )" },
        { "gain", R"(
            from filters.biquad import lowpass
            export function scaled (x: double): double return lowpass (x).b0 * 2 end
        )" },
        { "loop.a", "import loop.b export var x = 1" },
        { "loop.b", "import loop.a export var y = 2" },
        { "loop.start", "import loop.a" },
        { "broken", "export var x: int = \"no\"" },
        { "lonely", "export function f(): int return secret end" },
        { "same", "export var name = \"same\"" },
        { "cmath", R"(
            extern
                export function floor (x: double): double
                function pow (x: double, y: double): double
            end
            export function cube (x: double): double return pow (x, 3.0) end
        )" },
        { "trees", R"(
            export type Node = { value: int, children: [Node] }
            export function leaf (value: int): Node return { value = value, children = {} } end
            export function add (parent: Node, child: Node) parent.children[len (parent.children)] = child end
            export function sum (n: Node): int
                var total = n.value
                var i = 0
                while i < len (n.children) do
                    total += sum (n.children[i])
                    i += 1
                end
                return total
            end
        )" },
        { "geometry", R"(
            export class Shape
                x: double = 1
                function area(): double return 0 end
            end
            export function doubled (s: Shape): double return s.area() * 2 end
        )" },
        { "timing", R"(
            export interface Clock
                function now(): double
            end
            export function twice (c: Clock): double return c.now() * 2 end
            class System
                function now(): double return 10 end
            end
            export function system(): Clock return System() end
        )" },
        { "counters", R"(
            var made = 0
            export class Counter
                count: int = 0
                id: int = 0
                function init (start: int)
                    made += 1
                    self.id = made
                    self.count = start
                end
                function bump(): Counter
                    self.count += 1
                    return self
                end
            end
            export function made_so_far(): int return made end
        )" },
        { "testlib", "print (\"the file runs\")" }, // the built-in module of this name is imported instead
    };

    // Runs each program in turn on one state, and returns what they printed,
    // with each error's message on its own line
    std::string run (std::initializer_list<std::string_view> codes) {
        std::ostringstream out;
        State state;
        state.set_output (out);
        impl (state).add_builtin_module (test_builtin_module());
        impl (state).find_module = [] (const std::string& name) -> std::optional<std::string> {
            const auto it = sources.find (name);
            if (it == sources.end())
                return std::nullopt;
            return it->second;
        };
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
}

// ---------------------------------------------------------------------------
// Importing

TEST (Module, ImportGivesItsExportsThroughItsName) {
    EXPECT_EQ (run ("import filters.biquad print (biquad.lowpass (0.25).b0, biquad.name)"), "biquad runs\n0.25\tbiquad\n");
    EXPECT_EQ (run ("import filters.biquad as bq print (bq.name)"), "biquad runs\nbiquad\n");
}

TEST (Module, FromBringsInNames) {
    EXPECT_EQ (run ("from filters.biquad import lowpass, name as n print (lowpass (0.5).a1, n)"), "biquad runs\n0.5\tbiquad\n");
}

TEST (Module, ExportedTypesAreUsedThroughTheModule) {
    EXPECT_EQ (run ("import filters.biquad var c: biquad.Coeffs = { b0 = 1.0, a1 = 2.0 } print (c.b0)"), "biquad runs\n1.0\n");
    EXPECT_EQ (run ("from filters.biquad import Coeffs as C var c: C = { b0 = 1.0, a1 = 2.0 } print (c.a1)"), "biquad runs\n2.0\n");
}

TEST (Module, ARecordTypeThatNamesItselfIsExported) {
    EXPECT_EQ (run ("import trees var root = trees.leaf (1) trees.add (root, trees.leaf (2)) "
                    "var kid: trees.Node = { value = 3, children = {} } trees.add (root, kid) print (trees.sum (root), len (root.children))"),
               "6\t2\n");
    EXPECT_EQ (run ("from trees import Node, sum var n: Node = { value = 4, children = { { value = 5, children = {} } } } print (sum (n))"), "9\n");
    // A file's own Node isn't the module's, though it has the same fields
    EXPECT_EQ (run ("import trees type Node = { value: int, children: [Node] } var n: Node = trees.leaf (1)"), "error:1:84 'n' is a Node, so it can't hold a trees.Node\n");
}

TEST (Module, AnExportedClassIsMadeAndUsedElsewhere) {
    EXPECT_EQ (run ("import counters var c = counters.Counter (5) c.bump().bump() var n: counters.Counter = c print (n.count, n.id)"), "7\t1\n");
    EXPECT_EQ (run ("from counters import Counter, made_so_far var a = Counter (0) var b = Counter (0) print (b.bump().count, made_so_far())"), "1\t2\n");
    EXPECT_EQ (run ("import counters print (counters.Counter)"), "error:1:32 'Counter' is a class: call it to make an object, as in Counter()\n");
}

// A class can extend one a module exports, and the module's code runs
// the subclass's override
TEST (Module, AClassCanExtendAModulesClass) {
    EXPECT_EQ (run ("import geometry class Square : geometry.Shape side: double = 3 override function area(): double return self.side * self.x end end print (geometry.doubled (Square()), geometry.doubled (geometry.Shape()))"),
               "6.0\t0.0\n");
    EXPECT_EQ (run ("from geometry import Shape, doubled class Square : Shape override function area(): double return super.area() + 5 end end var s: Shape = Square() print (doubled (s))"), "10.0\n");
}

// A module's interface can be satisfied by a class in the file that
// imports it, and the module's own code calls that class's methods
TEST (Module, AModulesInterface) {
    EXPECT_EQ (run ("import timing class Fake function now(): double return 0.5 end end var c: timing.Clock = Fake() print (timing.twice (c), timing.twice (timing.system()), c.now())"),
               "1.0\t20.0\t0.5\n");
    EXPECT_EQ (run ("from timing import Clock, twice class Fake : Clock function now(): double return 3 end end print (twice (Fake()))"), "6.0\n");
}

TEST (Module, AModuleRunsOnceAndIsShared) {
    // gain imports filters.biquad too: both see the same `made`
    EXPECT_EQ (run ({ "import filters.biquad import gain print (gain.scaled (1.0), biquad.count())",
                      "import filters.biquad as again print (again.lowpass (1.0).b0, again.count())" }),
               "biquad runs\n2.0\t1\n1.0\t2\n");
}

TEST (Module, ImportsLastBetweenRuns) {
    EXPECT_EQ (run ({ "import filters.biquad", "print (biquad.name)", "from filters.biquad import count", "print (count())" }),
               "biquad runs\nbiquad\n0\n");
}

TEST (Module, AnImportAppliesToTheWholeFile) {
    EXPECT_EQ (run ("function f(): string return biquad.name end import filters.biquad print (f())"), "biquad runs\nbiquad\n");
}

TEST (Module, ALocalHidesAModulesName) {
    EXPECT_EQ (run ("import filters.biquad function f() var biquad = { name = \"local\" } print (biquad.name) end f()"),
               "biquad runs\nlocal\n");
}

// ---------------------------------------------------------------------------
// What a module keeps to itself

TEST (Module, OnlyExportedNamesCanBeImported) {
    EXPECT_EQ (run ("from filters.biquad import made"), "error:1:28 module filters.biquad doesn't export 'made'\n");
    EXPECT_EQ (run ("import filters.biquad print (biquad.made)"), "error:1:36 module filters.biquad doesn't export 'made'\n");
    EXPECT_EQ (run ("import filters.biquad var x: biquad.Nope = nil"), "error:1:30 module filters.biquad doesn't export a type 'Nope'\n");
}

TEST (Module, AModulesNamesDontClashWithTheScripts) {
    EXPECT_EQ (run ("var name = \"script\" import same print (name, same.name)"), "script\tsame\n");
}

TEST (Module, AModuleSeesOnlyItsOwnNames) {
    EXPECT_EQ (run ("var secret = 5 import lonely"), "error:1:16 in module lonely: error:1:33 undefined variable 'secret'\n");
}

TEST (Module, OnlyAModulesOwnCodeAssignsItsVariables) {
    EXPECT_EQ (run ("import filters.biquad biquad.name = \"x\""), "error:1:23 only module filters.biquad's own code can assign its variables\n");
    EXPECT_EQ (run ("from filters.biquad import name name = \"x\""), "error:1:33 'name' belongs to module filters.biquad, so only its own code can assign it\n");
}

TEST (Module, AModuleIsntAValue) {
    EXPECT_EQ (run ("import filters.biquad print (biquad)"), "error:1:30 'biquad' is a module, not a value: use its names, as in biquad.name\n");
}

TEST (Module, ImportedNamesCantBeTakenAgain) {
    EXPECT_EQ (run ("import filters.biquad var biquad = 1"), "error:1:23 'biquad' is already imported\n");
    EXPECT_EQ (run ("import filters.biquad import gain as biquad"), "error:1:23 'biquad' is already imported\n");
    // Types and values have separate names
    EXPECT_EQ (run ("from filters.biquad import lowpass type lowpass = int"), "biquad runs\n");
    EXPECT_EQ (run ("from filters.biquad import Coeffs type Coeffs = int"), "error:1:35 'Coeffs' is already imported\n");
}

// ---------------------------------------------------------------------------
// Errors

TEST (Module, AMissingModule) {
    EXPECT_EQ (run ("import nothing.here"), "error:1:1 no module named nothing.here\n");
}

TEST (Module, AnErrorInAModuleSaysWhichModule) {
    EXPECT_EQ (run ("import broken"), "error:1:1 in module broken: error:1:21 'x' is an int, so it can't hold a string\n");
}

TEST (Module, ModulesCantImportEachOtherInACircle) {
    EXPECT_EQ (run ("import loop.a"), "error:1:1 in module loop.a: error:1:1 in module loop.b: error:1:1 modules can't import each other in a circle: loop.a imports loop.b imports loop.a\n");
}

TEST (Module, AFailedModuleCanBeImportedAgainLater) {
    // Nothing of a module that failed to load is kept, so the next import tries again
    EXPECT_EQ (run ({ "import broken", "import broken" }),
               "error:1:1 in module broken: error:1:21 'x' is an int, so it can't hold a string\n"
               "error:1:1 in module broken: error:1:21 'x' is an int, so it can't hold a string\n");
}

// ---------------------------------------------------------------------------
// Built-in modules

TEST (Module, AModuleCanExportCFunctions) {
    EXPECT_EQ (run ("import cmath print (cmath.floor (2.5), cmath.cube (2.0))"), "2.0\t8.0\n");
    EXPECT_EQ (run ("from cmath import floor print (floor (2.5))"), "2.0\n");
    EXPECT_EQ (run ("import cmath print (cmath.pow (2.0, 2.0))"), "error:1:26 module cmath doesn't export 'pow'\n");
    // The script's own floor and the module's are the same C function under two names
    EXPECT_EQ (run ("extern function floor (x: double): double end import cmath print (floor (1.5), cmath.floor (2.5))"), "1.0\t2.0\n");
}

TEST (Module, ABuiltInModuleIsImportedLikeAnyOther) {
    EXPECT_EQ (run ("import testlib print (testlib.twice (3), testlib.half (3.0))"), "6\t1.5\n");
    EXPECT_EQ (run ("import testlib as t print (t.twice (3))"), "6\n");
    EXPECT_EQ (run ("from testlib import twice, size print (twice (size))"), "128\n");
    EXPECT_EQ (run ("from testlib import half as h print (h (1.0))"), "0.5\n");
}

TEST (Module, ABuiltInModuleIsntInScopeWithoutAnImport) {
    EXPECT_EQ (run ("print (twice (3))"), "error:1:8 undefined variable 'twice'\n");
    EXPECT_EQ (run ("print (testlib.twice (3))"), "error:1:8 undefined variable 'testlib'\n");
}

TEST (Module, NoFileCanHaveABuiltInModulesName) {
    EXPECT_EQ (run ("import testlib print (testlib.size)"), "64\n");
}

TEST (Module, TheOverloadTheArgumentsFitExactlyIsCalled) {
    EXPECT_EQ (run ("from testlib import twice print (twice (3), twice (3.0))"), "6\t6.0\n");
    EXPECT_EQ (run ("from testlib import twice var x: int = twice (3)"), "");
    EXPECT_EQ (run ("from testlib import twice var x: int = twice (3.0)"), "error:1:46 'x' is an int, so it can't hold a double\n");
}

TEST (Module, AnIntIsGivenAsADoubleWhereThatsTheOnlyFit) {
    EXPECT_EQ (run ("from testlib import half print (half (3))"), "1.5\n");
    EXPECT_EQ (run ("from testlib import floor print (floor (7))"), "7.0\n");
}

TEST (Module, AnOverloadedCallThatFitsTwoWaysIsAnError) {
    EXPECT_EQ (run ("from testlib import pick print (pick (1, 2.0), pick (1.0, 2))"), "1\t2\n");
    EXPECT_EQ (run ("from testlib import pick print (pick (1, 2))"),
               "error:1:38 'pick' could be called as (int, double) -> int or as (double, int) -> int with (int, int), so convert an argument to say which\n");
}

TEST (Module, ACallNoOverloadFitsListsThem) {
    EXPECT_EQ (run ("from testlib import twice twice (\"a\")"),
               "error:1:33 'twice' can't be called with (string). It can be called as:\n    (int) -> int\n    (double) -> double\n");
    EXPECT_EQ (run ("from testlib import half half (\"a\")"), "error:1:32 argument 1 of 'half' must be a double, not a string\n");
    EXPECT_EQ (run ("from testlib import half half (1.0, 2.0)"), "error:1:31 'half' takes 1 argument, not 2\n");
}

TEST (Module, ABuiltInModulesFunctionCanOnlyBeCalled) {
    EXPECT_EQ (run ("from testlib import half var f = half"), "error:1:34 'half' is a built-in module's function, so it can only be called, as in half (x)\n");
    EXPECT_EQ (run ("import testlib print (testlib.twice)"), "error:1:30 'twice' is a built-in module's function, so it can only be called, as in twice (x)\n");
}

TEST (Module, AFunctionWithNoResultIsAStatement) {
    EXPECT_EQ (run ("from testlib import note note (5)"), "5\n");
    EXPECT_EQ (run ("from testlib import note var x = note (5)"), "error:1:39 this call doesn't give a value\n");
}

TEST (Module, ABuiltInModulesConstants) {
    EXPECT_EQ (run ("import testlib print (testlib.size, testlib.rate, testlib.on)"), "64\t48000.0\ttrue\n");
    EXPECT_EQ (run ("from testlib import rate var r: double = rate / 2 print (r)"), "24000.0\n");
    EXPECT_EQ (run ("from testlib import size size = 1"), "error:1:26 'size' belongs to module testlib, so only its own code can assign it\n");
}

TEST (Module, AMalformedBuiltInModuleIsRefused) {
    const auto refused = [] (BuiltinModule module) -> std::string {
        State state;
        try {
            impl (state).add_builtin_module (std::move (module));
        } catch (const std::logic_error& e) {
            return e.what();
        }
        return "";
    };
    const auto none = +[] (State::Impl&, std::span<const Value>) -> Value { return Value(); };
    EXPECT_EQ (refused ({ "m", { { "f", "(int ->", none } }, {} }).substr (0, 34), "built-in module m: the type of 'f'");
    EXPECT_EQ (refused ({ "m", { { "f", "int", none } }, {} }), "built-in module m: the type of 'f' has to be a function type, not int");
    EXPECT_EQ (refused ({ "m", { { "f", "(int) -> ()", none }, { "f", "(int) -> ()", none } }, {} }), "built-in module m: 'f' is listed twice as (int) -> ()");
    EXPECT_EQ (refused ({ "m", {}, { { "s", Value() } } }), "built-in module m: the constant 's' has to be a bool, an int or a double");
    EXPECT_EQ (refused ({ "m", { { "c", "() -> ()", none } }, { { "c", Value (true) } } }), "built-in module m: 'c' is a function and a constant");
    EXPECT_EQ (refused (test_builtin_module()), "");
    State state;
    impl (state).add_builtin_module (test_builtin_module());
    EXPECT_THROW (impl (state).add_builtin_module (test_builtin_module()), std::logic_error);
}

// ---------------------------------------------------------------------------
// Where modules are found

namespace {
    // A folder of its own for one test, removed when it ends
    struct TemporaryFolder {
        std::filesystem::path path;
        explicit TemporaryFolder (std::string_view name)
            : path (std::filesystem::temp_directory_path() / ("lui-module-test-" + std::string (name))) {
            std::filesystem::remove_all (path);
            std::filesystem::create_directories (path);
        }
        ~TemporaryFolder() { std::filesystem::remove_all (path); }

        void write (const std::filesystem::path& file, std::string_view code) const {
            std::filesystem::create_directories ((path / file).parent_path());
            std::ofstream (path / file) << code;
        }
    };
}

TEST (Module, FoundInTheScriptsFolderThenEachModulePath) {
    const TemporaryFolder script ("script"), first ("first"), second ("second");
    script.write ("near.lui", "export var where = \"script\"");
    first.write ("near.lui", "export var where = \"first\"");
    first.write ("shared/one.lui", "export var where = \"first\"");
    second.write ("shared/one.lui", "export var where = \"second\"");
    second.write ("far.lui", "export var where = \"second\"");

    std::ostringstream out;
    State state;
    state.set_output (out);
    impl (state).module_directory = script.path;
    impl (state).module_paths     = { first.path, second.path };
    impl (state).run ("import near import shared.one import far print (near.where, one.where, far.where)");
    EXPECT_EQ (out.str(), "script\tfirst\tsecond\n");
    EXPECT_THROW (impl (state).run ("import nowhere"), std::runtime_error);
}

// ---------------------------------------------------------------------------
// The modules that come with Lui

namespace {
    // A script that calls every function in math, and what it prints
    const char* const math_script = R"(import math
print (math.sin (math.pi / 2), math.cos (0.0), math.atan2 (1.0, 1.0) * 4)
print (math.pow (2, 10), math.sqrt (2.0), math.cbrt (27.0), math.hypot (3.0, 4.0))
print (math.exp (0.0), math.exp2 (10.0), math.log (math.e), math.log2 (8.0), math.log10 (1000.0))
print (math.floor (-2.5), math.ceil (-2.5), math.round (-2.5), math.trunc (-2.5))
print (math.round_int (2.5), math.round_int (-2.5), math.floor_int (-2.5), math.ceil_int (-2.5), math.trunc_int (-2.7))
print (math.abs (-3.5), math.abs_int (-7), math.min (1.5, 2.0), math.max (1.5, 2.0), math.min_int (3, -4), math.max_int (3, -4))
print (math.clamp (5.0, 0.0, 1.0), math.clamp (-1.0, 0.0, 1.0), math.lerp (10.0, 20.0, 0.25), math.tau / math.pi)
print (math.asin (1.0) * 2, math.acos (-1.0), math.atan (1.0) * 4, math.tan (0.0), math.sinh (0.0), math.cosh (0.0), math.tanh (0.0))
)";
    const char* const math_printed = "1.0\t1.0\t3.141592653589793\n1024.0\t1.4142135623730951\t3.0\t5.0\n1.0\t1024.0\t1.0\t3.0\t3.0\n-3.0\t-2.0\t-3.0\t-2.0\n3\t-3\t-3\t-2\t-2\n3.5\t7\t1.5\t2.0\t-4\t3\n1.0\t0.0\t12.5\t2.0\n3.141592653589793\t3.141592653589793\t3.141592653589793\t0.0\t0.0\t1.0\t0.0\n";
}

TEST (Module, Math) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    impl (state).module_paths = { LUI_MODULES_DIR };
    impl (state).run (math_script);
    EXPECT_EQ (out.str(), math_printed);
}

#ifdef LUI_WIDGETS_C_LIBRARY
#    include <lui/graphics/graphics.h>

#    include "widgets/recording.hpp"

namespace {

lui::test::Recording recording;
lui::graphics::Graphics recorded (recording);

} // namespace

// Graphics for a script to draw on, which write down what's drawn in
// recording.calls
extern "C" LuiGraphics* lui_test_graphics() { return reinterpret_cast<LuiGraphics*> (&recorded); }

namespace {

// A module from modules/, with the library its extern block names replaced
// by the one built here
std::string module_loading (std::string_view module, std::string_view library, std::string_view path) {
    std::ifstream file { std::filesystem::path (LUI_MODULES_DIR) / (std::string (module) + ".lui") };
    std::stringstream read;
    read << file.rdbuf();
    std::string source     = read.str();
    const std::string name = "extern \"" + std::string (library) + "\"";
    const auto at          = source.find (name);
    EXPECT_NE (at, std::string::npos);
    if (at != std::string::npos)
        source.replace (at, name.size(), "extern \"" + std::string (path) + "\"");
    return source;
}

// Finds the graphics and widgets modules, loading the libraries built here,
// and the math module graphics uses
void find_toolkit (State& state) {
    impl (state).find_module = [] (const std::string& module) -> std::optional<std::string> {
        if (module == "math") {
            std::ifstream file { std::filesystem::path (LUI_MODULES_DIR) / "math.lui" };
            std::stringstream read;
            read << file.rdbuf();
            return read.str();
        }
        if (module == "graphics")
            return module_loading ("graphics", "lui-graphics-c", LUI_GRAPHICS_C_LIBRARY);
        if (module == "widgets")
            return module_loading ("widgets", "lui-widgets-c", LUI_WIDGETS_C_LIBRARY);
        return std::nullopt;
    };
}

} // namespace

// The graphics module on its own: paths and colors need no window
TEST (Module, Graphics) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    impl (state).run (R"(
        import graphics

        var p = graphics.Path()
        p.move_to (0, 0)
        p.line_to (10, 10)
        p.add_ellipse (0, 0, 20, 10)
        print (p.size() > 0)
        p.clear()
        print (p.size())
        print (graphics.rgb (255, 128, 0) == 0xffff8000, graphics.rgba (0, 0, 0, 0))
        print (graphics.top | graphics.left)
    )");
    state.collect();
    EXPECT_EQ (out.str(), "true\n0\ntrue\t0\n9\n");
}

TEST (Module, GraphicsMeasuresText) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    recording.ascent          = 9;
    recording.descent         = 3;
    recording.character_width = 7;
    impl (state).run (R"(
        import graphics
        extern
            function lui_test_graphics(): graphics.Context
        end
        function canvas(): graphics.Graphics
            var g = graphics.Graphics()
            g.context = lui_test_graphics()
            return g
        end
        var g = canvas()
        print (g.text_width ("abc "), g.text_height())
    )");
    recording.ascent = recording.descent = recording.character_width = 0;
    EXPECT_EQ (out.str(), "28.0\t12.0\n");
}

// A widget's Graphics draws while paint runs, and does nothing afterwards
TEST (Module, GraphicsOnlyDrawDuringPaint) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    recording.calls.clear();
    impl (state).run (R"(
        import graphics
        import widgets
        extern
            function lui_test_graphics(): graphics.Context
        end
        class Keeper : widgets.Widget
            kept: graphics.Graphics? = nil
            override function paint (g: graphics.Graphics)
                self.kept = g
                g.fill_rect (1, 2, 3, 4)
            end
        end
        var keeper = Keeper()
        keeper.native()
        function draw()
            var hooks = keeper.hooks
            if hooks != nil then
                hooks.paint (lui_test_graphics())
            end
            var g = keeper.kept
            if g != nil then
                g.fill_rect (5, 6, 7, 8)
                print (g.context == nil, g.text_width ("abc"), g.text_height())
            end
        end
        draw()
    )");
    EXPECT_EQ (recording.calls, "fill_rect 1 2 3 4\n");
    EXPECT_EQ (out.str(), "true\t0.0\t0.0\n");
}

TEST (Module, GraphicsImages) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    const std::string path = testing::TempDir() + "lui-module-test.pgm";
    std::ofstream (path, std::ios::binary) << "P5 20 10 255\n" << std::string (200, '@');
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    recording.calls.clear();
    impl (state).run (R"(
        import graphics
        extern
            function lui_test_graphics(): graphics.Context
        end
        function canvas(): graphics.Graphics
            var g = graphics.Graphics()
            g.context = lui_test_graphics()
            return g
        end
        function show (path: string)
            var image = graphics.load_image (path)
            if image == nil then
                print ("no image")
                return
            end
            print (image.width(), image.height())
            canvas().draw_image (image, 0, 0, 100, 100, graphics.no_grow | graphics.right)
        end
        show ("no such file.png")
        show (")" + path + R"("))");
    state.collect();
    std::remove (path.c_str());
    EXPECT_EQ (out.str(), "no image\n20\t10\n");
    EXPECT_EQ (recording.calls, "save\nimage 20 10 80 45 20 10\nrestore\n");
}

TEST (Module, GraphicsColors) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    impl (state).run (R"(
        import graphics

        var c = 0x80112233
        print (graphics.alpha (c), graphics.red (c), graphics.green (c), graphics.blue (c))

        # darker and brighter keep the alpha, and round as lui::graphics::Color does
        print (graphics.darker (0xffffa400, 0.52) == 0xffa76b00)
        print (graphics.brighter (0xff464646, 0.05) == 0xff4e4e4e)
        print (graphics.brighter (0x40000000, 0) == 0x40000000)
        print (graphics.darker (graphics.with_alpha (0xffffa400, 0.5), 0.1) == 0x80e79500)

        # An opacity outside 0 to 1 is kept inside it
        print (graphics.alpha (graphics.with_alpha (c, 2)), graphics.alpha (graphics.with_alpha (c, -1)))
    )");
    EXPECT_EQ (out.str(), "128\t17\t34\t51\ntrue\ntrue\ntrue\ntrue\n255\t0\n");
}

// The widgets module, used without a window
TEST (Module, WidgetStyles) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    impl (state).run (R"(
        import widgets

        class Dark : widgets.Style end

        var panel = widgets.Widget()
        var inner = widgets.Widget()
        var leaf = widgets.Widget()
        panel.add (inner)
        inner.add (leaf)

        # With no style of its own anywhere above it, a widget uses the global one
        print (leaf.find_style() == widgets.style())

        # A widget's style is used by the widgets in it
        var dark = Dark()
        panel.set_style (dark)
        print (leaf.find_style() == dark, inner.find_style() == dark)

        # The nearest style above a widget wins, and nil goes back to the parent's
        var light = widgets.Style()
        inner.set_style (light)
        print (leaf.find_style() == light, panel.find_style() == dark)
        inner.set_style (nil)
        print (leaf.find_style() == dark)

        # Adding a widget to another parent moves it out of the first
        var other = widgets.Widget()
        other.add (leaf)
        print (len (inner.children), len (other.children), leaf.parent == other)
        print (leaf.find_style() == widgets.style())

        # The global style changes for every widget without one above it
        widgets.set_style (light)
        print (leaf.find_style() == light, panel.find_style() == dark)

        # Removing a widget from a parent it isn't in does nothing
        inner.remove (leaf)
        print (len (other.children))
        other.remove (leaf)
        print (len (other.children), leaf.parent == nil)
    )");
    EXPECT_EQ (out.str(), "true\ntrue\ttrue\ntrue\ttrue\ntrue\n0\t1\ttrue\ntrue\ntrue\ttrue\n1\n0\ttrue\n");
}

// A mouse event for the built-in widgets' methods, which a script makes with
// calloc, and widgets that write down what they do with it
const char* const widget_events = R"(
    import graphics
    import widgets

    extern
        function calloc (count: int, size: int): widgets.Event* = "calloc"
        function free_event (event: widgets.Event*) = "free"
        function lui_test_graphics(): graphics.Context
    end
    function canvas(): graphics.Graphics
        var g = graphics.Graphics()
        g.context = lui_test_graphics()
        return g
    end

    var event = gc (calloc (1, 64), free_event)
    function at (x: double, y: double): widgets.Event*
        event.x = x
        event.y = y
        return event
    end

    class Counter : widgets.TextButton
        clicks: int = 0
        override function clicked() self.clicks += 1 end
    end

    class Watched : widgets.Slider
        changes: int = 0
        override function value_changed() self.changes += 1 end
    end
)";

TEST (Module, BuiltInWidgets) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    impl (state).run (widget_events);
    impl (state).run (R"(
        # A click is a press, and a release over the button
        var button = Counter ("OK")
        button.set_size (80, 30)
        button.enter (at (10, 10))
        button.pressed (at (10, 10))
        print (button.over, button.down, button.clicks)
        button.released (at (10, 10))
        print (button.down, button.clicks)
        button.pressed (at (10, 10))
        button.released (at (200, 10))
        button.exit (at (200, 10))
        print (button.over, button.clicks)
        button.toggle (true)
        print (button.toggled, button.obstructed (0, 0))

        # A vertical slider has its maximum at the top
        var slider = Watched()
        slider.set_size (20, 100)
        slider.set_range (0, 10)
        slider.pressed (at (5, 25))
        print (slider.value(), slider.position(), slider.changes)

        # Dragging past either end stops at it, and set_value is kept in the range
        # without calling value_changed
        slider.drag (at (5, -40))
        print (slider.value(), slider.changes)
        slider.drag (at (5, -50))
        print (slider.changes)
        slider.set_value (-3)
        print (slider.value(), slider.ratio(), slider.changes)

        slider.set_vertical (false)
        slider.set_size (200, 20)
        slider.drag (at (50, 0))
        print (slider.value(), slider.position())

        # A range whose minimum isn't below its maximum is ignored, and a new
        # range keeps the value inside it
        slider.set_range (5, 5)
        print (slider.min, slider.max)
        slider.set_range (3, 4)
        print (slider.value())

        # Dragging a dial right raises it, by half its range across its width
        var dial = widgets.Dial()
        dial.set_size (60, 60)
        dial.set_range (0, 10)
        dial.pressed (at (0, 0))
        dial.drag (at (30, 0))
        print (dial.value())
        dial.drag (at (600, 0))
        print (dial.value(), dial.ratio())
    )");
    EXPECT_EQ (out.str(),
               "true\ttrue\t0\nfalse\t1\nfalse\t1\ntrue\ttrue\n"
               "7.5\t25.0\t1\n10.0\t2\n2\n0.0\t0.0\t2\n"
               "2.5\t50.0\n0.0\t10.0\n3.0\n"
               "2.5\n10.0\t1.0\n");
}

TEST (Module, WidgetKeyboard) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    impl (state).run (R"(
        import widgets

        class Box : widgets.Widget
            log: string = ""
            override function key_down (key: int, mods: int): bool
                self.log = self.log .. "down " .. key .. " " .. mods .. "\n"
                return key == widgets.key_left
            end
            override function key_up (key: int, mods: int): bool
                self.log = self.log .. "up " .. key .. "\n"
                return false
            end
            override function text_entry (text: string, mods: int): bool
                self.log = self.log .. "text " .. text .. "\n"
                return true
            end
            override function focus_changed (focused: bool)
                self.log = self.log .. (if focused then "focus in\n" else "focus out\n")
            end
        end

        # What the widget C made calls goes to the object's methods
        var box = Box()
        box.native()
        function press_keys()
            var hooks = box.hooks
            if hooks != nil then
                print (hooks.key_down (widgets.key_left, widgets.shift_key), hooks.key_up (97, 0), hooks.text_entry ("hé", 0))
                hooks.focus_changed (true)
                hooks.focus_changed (false)
            end
        end
        press_keys()
        print (box.log)

        # A plain widget uses no keys, and outside a window has no focus to take
        var plain = widgets.Widget()
        plain.grab_focus()
        print (plain.key_down (97, 0), plain.text_entry ("a", 0), plain.focused())
        plain.release_focus()
    )");
    EXPECT_EQ (out.str(), "true\tfalse\ttrue\ndown 57397 1\nup 97\ntext h\xc3\xa9\nfocus in\nfocus out\n\nfalse\tfalse\tfalse\n");
}

TEST (Module, Entry) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    recording.ascent          = 9;
    recording.descent         = 3;
    recording.character_width = 10;
    impl (state).run (widget_events);
    impl (state).run (R"(
        # An entry that writes down its text and caret, and thinks it has the
        # focus
        class Watching : widgets.Entry
            changes: int = 0
            override function text_changed() self.changes += 1 end
            override function focused(): bool return true end
        end
        var entry = Watching()
        entry.set_size (100, 30)
        function show() print ("[" .. entry.text .. "] " .. entry.caret .. " " .. entry.changes) end
        function key (key: int): bool return entry.key_down (key, 0) end

        # Typing goes in at the caret, a character of any size at a time
        entry.text_entry ("n", 0)
        entry.text_entry ("é", 0)
        entry.text_entry ("!", 0)
        show()
        key (widgets.key_left)
        key (widgets.key_left)
        show()
        entry.text_entry ("o", widgets.shift_key)
        show()

        # The caret stops at both ends
        key (widgets.key_home)
        print (key (widgets.key_left), entry.caret)
        key (widgets.key_end)
        print (key (widgets.key_right), entry.caret)

        # Backspace removes what's before the caret, and Delete what's after
        key (widgets.key_left)
        key (widgets.key_backspace)
        show()
        key (widgets.key_home)
        key (widgets.key_backspace)
        key (widgets.key_delete)
        show()
        key (widgets.key_end)
        key (widgets.key_delete)
        show()

        # Control characters and commands aren't text, and Enter isn't used
        print (entry.text_entry ("\n", 0), entry.text_entry ("a", widgets.control_key), entry.text_entry ("c", widgets.super_key))
        print (key (widgets.key_enter), entry.text_entry ("@", widgets.control_key | widgets.alt_key))
        show()

        # set_text doesn't count as someone changing it
        entry.set_text ("héllo")
        show()

        # A click puts the caret between the nearest characters: they're 10
        # wide, starting 4 in
        var g = canvas()
        entry.pressed (at (4, 10))
        print (entry.caret)          # not drawn yet, so at the end
        entry.paint (g)
        entry.pressed (at (17, 10))
        print (entry.caret)
        entry.pressed (at (22, 10))
        print (entry.caret)
        entry.pressed (at (-5, 10))
        print (entry.caret)
        entry.pressed (at (90, 10))
        print (entry.caret)
    )");
    EXPECT_EQ (out.str(),
               "[n\xc3\xa9!] 4 3\n[n\xc3\xa9!] 1 3\n[no\xc3\xa9!] 2 4\n"
               "true\t0\ntrue\t5\n"
               "[no!] 2 5\n[o!] 0 6\n[o!] 2 6\n"
               "false\tfalse\tfalse\nfalse\ttrue\n[o!@] 3 7\n"
               "[h\xc3\xa9llo] 6 7\n"
               "6\n1\n3\n0\n6\n");

    // Drawn with its caret after the text, which is centered on the box's
    // height
    const auto drawn = [&] (std::string_view code) {
        recording.calls.clear();
        impl (state).run (code);
        return recording.calls;
    };
    EXPECT_EQ (drawn ("entry.set_text (\"abc\") entry.paint (g)"),
               "color ff000000\nfill_rect 0 0 100 30\n"
               "save\nclip 4 0 92 30\nfont 15\n"
               "color ffffffff\nmove_to 4 18\ntext abc\n"
               "color ffffffff\nfill_rect 34 9 1 12\nrestore\n"
               "color ff484848\nline_width 3\n"
               "move_to 0 0\nline_to 0 30\nline_to 100 30\nline_to 100 0\nclose\nstroke\n");

    // Text wider than the box scrolls to keep the caret in it: 20 characters
    // are 200 wide, and there's room for 91 and the caret
    out.str ("");
    impl (state).run (R"(
        entry.set_text ("abcdefghijklmnopqrst")
        entry.paint (g)
        print (entry.scroll)
        entry.pressed (at (4, 10))     # what's at the left edge now
        print (entry.caret)
        entry.paint (g)
        print (entry.scroll)
        key (widgets.key_home)
        entry.paint (g)
        print (entry.scroll)
        entry.set_text ("ab")
        entry.paint (g)
        print (entry.scroll)
    )");
    EXPECT_EQ (out.str(), "109.0\n11\n109.0\n0.0\n0.0\n");

    // One without the focus has no caret, and one with no room no text
    EXPECT_EQ (drawn ("var plain = widgets.Entry() plain.set_size (100, 30) plain.set_text (\"a\") plain.paint (g)").find ("fill_rect 14"), std::string::npos);
    EXPECT_EQ (drawn ("plain.set_size (8, 30) plain.paint (g)").find ("text"), std::string::npos);
    recording.ascent = recording.descent = recording.character_width = 0;
}

TEST (Module, BuiltInWidgetsDraw) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    State state;
    find_toolkit (state);
    impl (state).run (widget_events);
    // What a script draws, leaving out the points of its paths unless asked
    const auto drawn = [&] (std::string_view code, bool points = false) {
        recording.calls.clear();
        impl (state).run (code);
        std::istringstream lines (recording.calls);
        std::string line, kept;
        while (std::getline (lines, line)) {
            const bool point = line.starts_with ("move_to") || line.starts_with ("line_to") || line.starts_with ("cubic_to") || line == "close";
            if (points || ! point)
                kept += line + "\n";
        }
        return kept;
    };

    // A button's shape and outline, then its text
    EXPECT_EQ (drawn (R"(
        var button = Counter ("OK")
        button.set_size (80, 30)
        button.paint (canvas())
    )"),
               "color ff464646\nfill\ncolor ff414141\nline_width 1.2\nstroke\ncolor ffeeeeee\nfont 13\ntext OK\n");
    // Pressed, it's darker; toggled on, it's the foreground's color
    EXPECT_EQ (drawn (R"(
        button.enter (at (1, 1))
        button.pressed (at (1, 1))
        button.paint (canvas())
    )"),
               "color ff3f3f3f\nfill\ncolor ff3a3a3a\nline_width 1.2\nstroke\ncolor ffeeeeee\nfont 13\ntext OK\n");
    EXPECT_EQ (drawn (R"(
        button.released (at (1, 1))
        button.toggle (true)
        button.paint (canvas())
    )"),
               "color 80e79500\nfill\ncolor b3ffa400\nline_width 1.2\nstroke\ncolor ff090909\nfont 13\ntext OK\n");

    // A vertical bar fills up from the bottom to its value
    EXPECT_EQ (drawn (R"(
        var slider = Watched()
        slider.set_size (20, 100)
        slider.set_value (0.25)
        slider.paint (canvas())
    )"),
               "color ff141414\nfill_rect 0 0 20 100\ncolor ffa76b00\nfill_rect 0 75 20 25\n");

    // A thumb on a track, kept 4 pixels in from the ends
    EXPECT_EQ (drawn (R"(
        slider.set_vertical (false)
        slider.set_bar (false)
        slider.set_size (200, 20)
        slider.paint (canvas())
    )"),
               "save\ncolor ff090909\nfill_rect 0 8 200 4\nrestore\ncolor ffa76b00\nfill\n");

    // A dial's circle, and its pointer turned to its value: straight up half
    // way, and down to the left at its minimum
    const std::string circle = "line_width 2.5\ncolor ff7f7f7f\nmove_to 30 12.08\ncubic_to\ncubic_to\ncubic_to\ncubic_to\nclose\nfill\n"
                               "color ff252525\nmove_to 30 12.08\ncubic_to\ncubic_to\ncubic_to\ncubic_to\nclose\nstroke\n";
    const auto pointer = [] (std::string_view angle) {
        return "save\ntranslate 30 30\nrotate " + std::string (angle) + "\nline_width 4\ncolor ff000000\nmove_to 0 -1\nline_to 0 -15.92\nstroke\nrestore\n";
    };
    EXPECT_EQ (drawn (R"(
        var dial = widgets.Dial()
        dial.set_size (60, 60)
        dial.set_value (0.5)
        dial.paint (canvas())
    )", true),
               circle + pointer ("0"));
    EXPECT_EQ (drawn (R"(
        dial.set_value (0)
        dial.paint (canvas())
    )", true),
               circle + pointer ("-2.36"));

    // A dial too small for its circle draws nothing
    EXPECT_EQ (drawn (R"(
        dial.set_size (20, 20)
        dial.paint (canvas())
    )"),
               "");

    // A style given to a widget is used by the widgets in it
    EXPECT_EQ (drawn (R"(
        class Flat : widgets.Style
            override function draw_button_shape (g: graphics.Graphics, button: widgets.Button, highlight: bool, down: bool)
                g.set_color (0xff00ff00)
                g.fill_rect (0, 0, button.width(), button.height())
            end
        end
        var panel = widgets.Widget()
        var inside = Counter ("In")
        inside.set_size (40, 20)
        panel.add (inside)
        panel.set_style (Flat())
        inside.paint (canvas())
    )"),
               "color ff00ff00\nfill_rect 0 0 40 20\ncolor ffeeeeee\nfont 11\ntext In\n");
}

TEST (Module, Widgets) {
    if constexpr (! ffi::supported)
        GTEST_SKIP();
    std::ostringstream out;
    State state;
    state.set_output (out);
    find_toolkit (state);
    impl (state).run (R"(
        import graphics
        import widgets

        class Pad : widgets.Widget
            resizes: int = 0
            override function resized() self.resizes += 1 end
            override function paint (g: graphics.Graphics) g.fill_rect (0, 0, 10, 10) end
            override function obstructed (x: int, y: int): bool return x < 100 end
        end

        class Quit : widgets.TextButton
            override function clicked() print ("quit") end
        end

        var pad = Pad()
        function add_button()
            var button = Quit ("Quit")
            pad.add (button)
            button.set_bounds (230, 160, 80, 30)
        end
        add_button()
    )");
    // pad keeps the functions its widget calls, and the button added to it
    state.collect();
    impl (state).run (R"(
        # Resizing calls the toolkit, which calls Pad's resized
        pad.set_size (320, 200)
        pad.show_all()
        print (pad.resizes, pad.width(), pad.height(), pad.visible(), len (pad.children), pad.children[0] as Quit != nil)
        var dial = widgets.Dial()
        dial.set_range (0, 10)
        dial.set_value (2.5)
        print (dial.value())
        var button = widgets.TextButton ("Again")
        pad.add (button)
        pad.remove (button)
        print (len (pad.children), pad.children[0].width())

        # Widget's own obstructed is the toolkit's: true where a child takes the mouse
        var plain = widgets.Widget()
        var inner = Pad()
        plain.set_size (100, 100)
        plain.add (inner)
        inner.set_bounds (0, 0, 50, 50)
        plain.show_all()
        print (plain.obstructed (10, 10), plain.obstructed (80, 80), pad.obstructed (50, 50))
    )");
    EXPECT_EQ (out.str(), "1\t320\t200\tfalse\t1\ttrue\n2.5\n1\t80\ntrue\tfalse\ttrue\n");
}
#endif
