#include <algorithm>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "resolver.hpp"

namespace lui {

namespace resolver {
namespace {

class Resolver {
public:
    // The program is the outermost frame. Its top level has no scope: a `var`
    // there declares a global.
    Resolver() { _frames.emplace_back(); }

    void program (Program& program) {
        for (auto& stmt : program)
            statement (*stmt);
        program.frame_size = _frames.back().size;
    }

    void statement (Stmt& stmt) {
        std::visit ([this] (auto& node) { (*this) (node); }, stmt.node);
    }

    void expression (Expr& expr) {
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
    void operator() (TypeDecl&) {}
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
        if (! node.is_function) {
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
        expression (*node.expr);
        if (Local* local = use (node.name, node.binding)) {
            local->assigned = true;
            if (local->captured)
                local->needs_cell = true;
        }
    }

    void operator() (IndexAssign& node) {
        expression (*node.object);
        expression (*node.key);
        expression (*node.value);
    }

    void operator() (IndexUpdate& node) {
        expression (*node.object);
        expression (*node.key);
        expression (*node.value);
    }

    // Expressions

    void operator() (Literal&) {}

    void operator() (Variable& node) {
        use (node.name, node.binding);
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
    static Local* find (Frame& frame, const std::string& name) {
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
    Resolver().program (program);
}

void resolve (Expr& expr) {
    Resolver().expression (expr);
}

} // namespace resolver

} // namespace lui
