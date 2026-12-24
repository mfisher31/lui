// SPDX-FileCopyrightText: 2026 Michael Fisher
// SPDX-License-Identifier: ISC

#include <algorithm>
#include <cstdint>
#include <deque>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "resolver.hpp"

namespace lui {

namespace resolver {
namespace {

[[noreturn]] void fail (const SourceLocation& where, const std::string& message) {
    std::ostringstream text;
    text << "error:" << where << " " << message;
    throw std::runtime_error (text.str());
}

// The built-in types, and C's types, which every file sees and the type
// checker finds wherever they're written
bool basic_type (const std::string& name) {
    return name == "int" || name == "double" || name == "bool" || name == "string"
           || name == "int8" || name == "uint8" || name == "int16" || name == "uint16"
           || name == "int32" || name == "uint32" || name == "float" || name == "pointer";
}

// The names a file's top level sees, besides its own globals
struct TopLevel {
    Imports& imports;
    const Context* context { nullptr }; // null for code that can't import

    // For a module: its name, and its own top-level names
    std::string module {};
    std::unordered_set<std::string> values {};
    std::unordered_set<std::string> types {};
};

class Resolver {
public:
    // The program is the outermost frame. Its top level has no scope: a `var`
    // there declares a global.
    explicit Resolver (TopLevel& top) : _top (top) { _frames.emplace_back(); }

    void program (Program& program) {
        // Imports and a module's own names apply to the whole file, so a
        // function can use one written below it
        for (auto& stmt : program) {
            _where = stmt->where;
            if (auto* node = std::get_if<Import> (&stmt->node))
                import (*node);
        }
        if (! _top.module.empty()) {
            for (auto& stmt : program) {
                if (auto* node = std::get_if<VarAssign> (&stmt->node))
                    _top.values.insert (node->name);
                else if (auto* node = std::get_if<TypeDecl> (&stmt->node))
                    _top.types.insert (node->name);
                else if (auto* node = std::get_if<InterfaceDecl> (&stmt->node))
                    _top.types.insert (node->name);
                else if (auto* node = std::get_if<ClassDecl> (&stmt->node)) {
                    // A class's name is its type, and the value called to make one
                    _top.types.insert (node->name);
                    _top.values.insert (node->name);
                } else if (auto* node = std::get_if<Extern> (&stmt->node)) {
                    for (const auto& type : node->types)
                        _top.types.insert (type.name);
                    for (const auto& function : node->functions)
                        _top.values.insert (function.name);
                }
            }
        }
        for (auto& stmt : program)
            statement (*stmt);
        program.frame_size = _frames.back().size;
    }

    void statement (Stmt& stmt) {
        _where = stmt.where;
        std::visit ([this] (auto& node) { (*this) (node); }, stmt.node);
    }

    void expression (Expr& expr) {
        _where = expr.where;
        if (const auto* index = std::get_if<Index> (&expr.node)) {
            // `biquad.lowpass` is the global the module exports
            if (const Module* module = imported_module (*index->object)) {
                expr.node = Variable { export_of (*module, *index->key) };
                return;
            }
        }
        std::visit ([this] (auto& node) { (*this) (node); }, expr.node);
    }

    // Statements

    void operator() (If& node) {
        for (auto& branch : node.branches) {
            expression (*branch.condition);
            block (branch.body);
        }
        block (node.otherwise);
    }

    void operator() (While& node) {
        // The condition runs on every pass too, so it's part of the loop
        ++_frames.back().loops;
        expression (*node.condition);
        block (node.body);
        --_frames.back().loops;
    }

    void operator() (For&) {}
    void operator() (Import&) {}

    void operator() (Extern& node) {
        for (auto& type : node.types) {
            for (auto& field : type.field_types)
                this->type (field);
            if (_top.imports.types.contains (type.name))
                fail (type.where, "'" + type.name + "' is already imported");
            if (in_module())
                type.name = _top.module + "." + type.name;
        }
        for (auto& function : node.functions) {
            for (auto& type : function.param_types)
                this->type (type);
            if (function.result)
                type (*function.result);
            function.name = top_level_declaration (function.name, function.where);
        }
    }

    // A class is at the top level, so its starting values and methods see
    // only globals, like a function statement there. Each method is a
    // function whose first parameter is `self`. The starting values are
    // worked out each time an object is made, wherever that is, so they
    // mustn't refer to any local: at the top level there are none.
    void operator() (ClassDecl& node) {
        const auto where = _where;
        if (_top.imports.types.contains (node.name))
            fail (where, "'" + node.name + "' is already imported");
        node.name = top_level_declaration (node.name, where);
        if (node.base != nullptr)
            type (*node.base);
        for (auto& written : node.interfaces)
            type (written);
        for (auto& field : node.fields) {
            type (field.type);
            if (field.value != nullptr)
                expression (*field.value);
        }
        for (auto& method : node.methods)
            expression (*method.function);
    }

    // An interface's name is a type, as a class's is, but not a value:
    // nothing makes an interface's object
    void operator() (InterfaceDecl& node) {
        const auto where = _where;
        if (_top.imports.types.contains (node.name))
            fail (where, "'" + node.name + "' is already imported");
        for (auto& method : node.methods)
            type (method.type);
        if (in_module())
            node.name = _top.module + "." + node.name;
    }

    void operator() (TypeDecl& node) {
        const auto where = _where;
        type (node.type);
        if (_top.imports.types.contains (node.name))
            fail (where, "'" + node.name + "' is already imported");
        if (in_module())
            node.name = _top.module + "." + node.name;
    }
    void operator() (Break&) {}
    void operator() (Continue&) {}

    void operator() (Return& node) {
        if (node.value)
            expression (*node.value);
    }

    void operator() (ExprStmt& node) {
        expression (*node.expr);
    }

    // The initializer first: in `var x = x + 1`, the `x` on the right isn't
    // the one being declared. A function statement is the exception: its name
    // is declared first, so the function can call itself.
    void operator() (VarAssign& node) {
        if (node.type)
            type (*node.type);
        if (_frames.back().scopes.empty())
            node.name = top_level_declaration (node.name, _where);
        if (! node.is_function) {
            if (node.init)
                expression (*node.init);
            declare (node.name, node.binding);
        } else if (Local* local = declare (node.name, node.binding)) {
            local->initializer = &std::get<Function> (node.init->node);
            expression (*node.init);
            local->initializer = nullptr;
        } else {
            expression (*node.init);
        }
    }

    void operator() (Assign& node) {
        const auto where = _where;
        expression (*node.expr);
        if (Local* local = use (node.name, node.binding)) {
            local->assigned = true;
            if (local->captured)
                local->needs_cell = true;
        } else {
            node.name = global (node.name, where, true);
        }
    }

    void operator() (IndexAssign& node) {
        not_into_module (*node.object);
        expression (*node.object);
        expression (*node.key);
        expression (*node.value);
    }

    void operator() (IndexUpdate& node) {
        not_into_module (*node.object);
        expression (*node.object);
        expression (*node.key);
        expression (*node.value);
    }

    // Expressions

    void operator() (Literal&) {}

    void operator() (Variable& node) {
        if (use (node.name, node.binding) == nullptr)
            node.name = global (node.name, _where, false);
    }

    void operator() (Unary& node) {
        expression (*node.operand);
    }

    void operator() (Binary& node) {
        expression (*node.lhs);
        expression (*node.rhs);
    }

    void operator() (Logical& node) {
        expression (*node.lhs);
        expression (*node.rhs);
    }

    void operator() (Conditional& node) {
        expression (*node.condition);
        expression (*node.then);
        expression (*node.otherwise);
    }

    void operator() (Call& node) {
        expression (*node.callee);
        for (auto& arg : node.args)
            expression (*arg);
    }

    void operator() (Index& node) {
        expression (*node.object);
        expression (*node.key);
    }

    void operator() (Conversion& node) {
        expression (*node.value);
        type (*node.type);
    }

    void operator() (TableConstructor& node) {
        for (auto& entry : node.entries) {
            if (entry.key)
                expression (*entry.key);
            expression (*entry.value);
        }
    }

    // A new frame. The parameters are its first scope and take slots 0 .. n-1;
    // the body's locals share that scope, after them.
    void operator() (Function& node) {
        node.shared.function = &node;
        for (auto& written : node.arg_types) {
            if (written)
                type (*written);
        }
        if (node.result)
            type (*node.result);

        Frame& frame   = _frames.emplace_back();
        frame.function = &node;
        frame.scopes.emplace_back();

        std::vector<Binding> params (node.args.size());
        for (std::size_t i = 0; i < params.size(); ++i)
            declare (node.args[i], params[i]);

        for (auto& stmt : node.body)
            statement (*stmt);

        end_scope (frame);
        for (const auto& param : params) {
            if (param.kind == Binding::local_cell)
                node.cell_params.push_back (param.slot);
        }
        node.frame_size = frame.size;
        _frames.pop_back();
    }

private:
    TopLevel& _top;
    SourceLocation _where {}; // where the statement or expression being resolved is

    bool in_module() const { return ! _top.module.empty(); }

    // Adds an import's names to the file's
    void import (const Import& node) {
        if (_top.context == nullptr)
            fail (_where, "'import' isn't allowed here");
        const auto found = _top.context->modules.find (node.module);
        if (found == _top.context->modules.end())
            fail (_where, "module " + node.module + " isn't loaded"); // the state loads imports first
        const Module& module = found->second;

        if (node.names.empty()) {
            not_taken (node.alias, _where);
            _top.imports.modules[node.alias] = &module;
            return;
        }
        // A class is both a type and a value, the one called to make one
        for (const auto& name : node.names) {
            not_taken (name.alias, name.where);
            const auto value = module.values.find (name.name);
            const auto type  = module.types.find (name.name);
            if (value == module.values.end() && type == module.types.end())
                fail (name.where, "module " + module.name + " doesn't export '" + name.name + "'");
            if (value != module.values.end())
                _top.imports.values[name.alias] = { value->second, module.name };
            if (type != module.types.end())
                _top.imports.types[name.alias] = { type->second, module.name };
        }
    }

    // A name an import brings in can't already be taken by another import,
    // or by the module's own top-level names
    void not_taken (const std::string& name, const SourceLocation& where) const {
        if (_top.imports.modules.contains (name) || _top.imports.values.contains (name) || _top.imports.types.contains (name))
            fail (where, "'" + name + "' is already imported");
    }

    // The module `object` names, if it's the name of an imported module that
    // no local variable hides
    const Module* imported_module (const Expr& object) const {
        const auto* var = std::get_if<Variable> (&object.node);
        if (var == nullptr || is_local (var->name))
            return nullptr;
        const auto it = _top.imports.modules.find (var->name);
        return it == _top.imports.modules.end() ? nullptr : it->second;
    }

    // The global a module's export is, for `module.name`
    std::string export_of (const Module& module, const Expr& key) const {
        const auto* literal = std::get_if<Literal> (&key.node);
        if (literal == nullptr || ! literal->value.is_string())
            fail (_where, "a module's names are used as module.name");
        const std::string name { literal->value.as_string()->view() };
        const auto it = module.values.find (name);
        if (it == module.values.end() && module.types.contains (name))
            fail (_where, "'" + name + "' is a type in module " + module.name + ", not a value");
        if (it == module.values.end())
            fail (_where, "module " + module.name + " doesn't export '" + name + "'");
        return it->second;
    }

    // Only a module's own code assigns its variables
    void not_into_module (const Expr& object) const {
        if (const Module* module = imported_module (object))
            fail (_where, "only module " + module->name + "'s own code can assign its variables");
    }

    bool is_local (const std::string& name) const {
        for (const auto& frame : _frames) {
            if (find (frame, name) != nullptr)
                return true;
        }
        return false;
    }

    // The global name a top-level declaration makes
    std::string top_level_declaration (const std::string& name, const SourceLocation& where) const {
        if (_top.imports.modules.contains (name) || _top.imports.values.contains (name))
            fail (where, "'" + name + "' is already imported");
        return in_module() ? _top.module + "." + name : name;
    }

    // The global a name means, where no local has it
    std::string global (const std::string& name, const SourceLocation& where, bool assigning) const {
        if (_top.imports.modules.contains (name))
            fail (where, "'" + name + "' is a module, not a value: use its names, as in " + name + ".name");
        if (const auto it = _top.imports.values.find (name); it != _top.imports.values.end()) {
            if (assigning)
                fail (where, "'" + name + "' belongs to module " + it->second.module + ", so only its own code can assign it");
            return it->second.global;
        }
        if (! in_module())
            return name;
        // A module sees only its own names, its imports and the built-ins
        if (_top.values.contains (name))
            return _top.module + "." + name;
        if (_top.context->builtins.contains (name))
            return name;
        fail (where, (assigning ? "cannot assign undefined variable '" : "undefined variable '") + name + "'");
    }

    // Renames the type names in a written type to the global type names they mean
    void type (TypeExpr& written) const {
        for (auto& item : written.items)
            type (item);
        if (written.kind != TypeExpr::named)
            return;

        // biquad.Coeffs
        if (const auto dot = written.name.find ('.'); dot != std::string::npos) {
            const auto alias = written.name.substr (0, dot);
            const auto name  = written.name.substr (dot + 1);
            const auto it    = _top.imports.modules.find (alias);
            if (it == _top.imports.modules.end())
                fail (written.where, "'" + alias + "' isn't an imported module");
            const auto found = it->second->types.find (name);
            if (found == it->second->types.end())
                fail (written.where, "module " + it->second->name + " doesn't export a type '" + name + "'");
            written.name = found->second;
            return;
        }
        if (const auto it = _top.imports.types.find (written.name); it != _top.imports.types.end()) {
            written.name = it->second.global;
            return;
        }
        if (! in_module() || basic_type (written.name))
            return;
        if (! _top.types.contains (written.name))
            fail (written.where, "unknown type '" + written.name + "'");
        written.name = _top.module + "." + written.name;
    }

    struct Local {
        std::string name;
        uint32_t slot;
        uint32_t loops; // how many loops the declaration is inside of, in its frame

        bool assigned { false };   // an assignment has been seen so far
        bool captured { false };   // a function has captured it so far
        bool needs_cell { false }; // it can change after being captured

        std::vector<Binding*> uses {}; // every binding made for it: the kinds are settled when its scope ends

        // For a function statement: the function, while it's being resolved,
        // and which of its captures is itself
        Function* initializer { nullptr };
        std::size_t itself_index { 0 };
        Function* itself_in { nullptr };
    };

    // Locals are held by pointer, because uses in inner functions refer to them
    using Scope = std::vector<std::unique_ptr<Local>>;

    // A function's (or the program's) frame while it's being resolved
    struct Frame {
        Function* function { nullptr };        // null for the program
        std::vector<Scope> scopes {};          // innermost last
        std::vector<const Local*> captured {}; // the variable behind each of function->captures
        uint32_t next { 0 };                   // the slot the next declaration takes
        uint32_t size { 0 };                   // the most slots in use at once
        uint32_t loops { 0 };                  // how many loops the current position is inside of
    };

    // Innermost last; the first is the program. A deque, so that a reference
    // to a frame stays good while functions inside it are pushed and popped.
    std::deque<Frame> _frames;

    // A block's declarations end with it, and their slots are free for reuse
    void block (Block& block) {
        Frame& frame        = _frames.back();
        const uint32_t next = frame.next;
        frame.scopes.emplace_back();

        for (auto& stmt : block)
            statement (*stmt);

        end_scope (frame);
        frame.next = next;
    }

    // Nothing can refer to the scope's variables any more, so it's now known
    // which of them need a cell
    static void end_scope (Frame& frame) {
        for (auto& local : frame.scopes.back()) {
            if (local->needs_cell) {
                for (Binding* use : local->uses)
                    use->kind = use->kind == Binding::local ? Binding::local_cell : Binding::capture_cell;
            } else if (local->itself_in != nullptr) {
                // The variable has no value yet when the closure is made, so
                // it can't be copied from its slot: it's the closure itself
                local->itself_in->captures[local->itself_index] = { Capture::itself, 0 };
            }
        }
        frame.scopes.pop_back();
    }

    // Declares a new variable in the innermost scope. Returns null, leaving a
    // global binding, at the program's top level.
    Local* declare (const std::string& name, Binding& binding) {
        Frame& frame = _frames.back();
        binding      = {};
        if (frame.scopes.empty())
            return nullptr;

        const uint32_t slot = frame.next++;
        frame.size          = std::max (frame.size, frame.next);

        auto& local = frame.scopes.back().emplace_back (std::make_unique<Local> (Local { name, slot, frame.loops }));
        binding     = { Binding::local, slot };
        local->uses.push_back (&binding);
        return local.get();
    }

    // Binds a use of a name to the innermost variable with that name: in the
    // current frame, else in the functions around it, which captures it.
    // Returns null, leaving a global binding, if there's none.
    Local* use (const std::string& name, Binding& binding) {
        binding = {};
        for (std::size_t owner = _frames.size(); owner-- > 0;) {
            Local* local = find (_frames[owner], name);
            if (local == nullptr)
                continue;

            if (owner + 1 == _frames.size()) {
                binding = { Binding::local, local->slot };
            } else {
                // In a loop that goes round again, an assignment before the
                // capture also runs after it
                local->captured = true;
                if (local->assigned && _frames[owner].loops > local->loops)
                    local->needs_cell = true;
                binding = { Binding::capture, capture (*local, owner) };
            }
            local->uses.push_back (&binding);
            return local;
        }
        return nullptr;
    }

    // Searching from the latest declaration makes a redeclaration in the same
    // scope win over the earlier one
    static Local* find (const Frame& frame, const std::string& name) {
        for (auto scope = frame.scopes.rbegin(); scope != frame.scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if ((*local)->name == name)
                    return local->get();
            }
        }
        return nullptr;
    }

    // Captures a variable of the frame at `owner` into the current function,
    // and into every function between them: each closure is made by running the
    // one around it, so the variable has to be handed down. Returns its index
    // in the current function's captures.
    uint32_t capture (Local& local, std::size_t owner) {
        Capture from { Capture::local, local.slot };
        for (std::size_t i = owner + 1; i < _frames.size(); ++i) {
            Frame& frame   = _frames[i];
            auto& captures = frame.function->captures;

            const auto found = std::find (frame.captured.begin(), frame.captured.end(), &local);
            const auto index = static_cast<uint32_t> (found - frame.captured.begin());
            if (found == frame.captured.end()) {
                frame.captured.push_back (&local);
                captures.push_back (from);
                if (frame.function == local.initializer) {
                    local.itself_in    = frame.function;
                    local.itself_index = index;
                }
            }
            from = { Capture::capture, index };
        }
        return from.slot;
    }
};

} // namespace

void resolve (Program& program) {
    Imports none;
    TopLevel top { none };
    Resolver (top).program (program);
}

void resolve (Program& program, Imports& imports, const Context& context) {
    TopLevel top { imports, &context };
    Resolver (top).program (program);
}

Module resolve_module (Program& program, const std::string& name, const Context& context) {
    Imports imports;
    TopLevel top { imports, &context, name };
    Resolver (top).program (program);

    Module module { name, {}, {} };
    for (const auto& stmt : program) {
        // The resolver has renamed them already
        if (const auto* node = std::get_if<VarAssign> (&stmt->node); node && node->exported)
            module.values[node->name.substr (name.size() + 1)] = node->name;
        else if (const auto* node = std::get_if<TypeDecl> (&stmt->node); node && node->exported)
            module.types[node->name.substr (name.size() + 1)] = node->name;
        else if (const auto* node = std::get_if<InterfaceDecl> (&stmt->node); node && node->exported)
            module.types[node->name.substr (name.size() + 1)] = node->name;
        else if (const auto* node = std::get_if<ClassDecl> (&stmt->node); node && node->exported) {
            module.types[node->name.substr (name.size() + 1)]  = node->name;
            module.values[node->name.substr (name.size() + 1)] = node->name;
        } else if (const auto* node = std::get_if<Extern> (&stmt->node)) {
            for (const auto& type : node->types) {
                if (type.exported)
                    module.types[type.name.substr (name.size() + 1)] = type.name;
            }
            for (const auto& function : node->functions) {
                if (function.exported)
                    module.values[function.name.substr (name.size() + 1)] = function.name;
            }
        }
    }
    return module;
}

void resolve (Expr& expr) {
    Imports none;
    TopLevel top { none };
    Resolver (top).expression (expr);
}

void resolve (Expr& expr, const Imports& imports) {
    Imports copy = imports;
    TopLevel top { copy };
    Resolver (top).expression (expr);
}

} // namespace resolver

} // namespace lui
