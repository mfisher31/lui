#include <map>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include "stateimpl.hpp"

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
    };

    // Runs each program in turn on one state, and returns what they printed,
    // with each error's message on its own line
    std::string run (std::initializer_list<std::string_view> codes) {
        std::ostringstream out;
        State state;
        state.set_output (out);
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
