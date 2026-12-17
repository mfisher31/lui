#include <algorithm>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

#include "resolver.hpp"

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
        expression (*node.condition);
        block (node.body);
    }

    void operator() (For&) {}

    void operator() (Return& node) {
        if (node.value)
            expression (*node.value);
    }

    void operator() (ExprStmt& node) {
        expression (*node.expr);
    }

    // The initializer first: in `var x = x + 1`, the `x` on the right isn't
    // the one being declared
    void operator() (VarAssign& node) {
        expression (*node.init);
        node.binding = declare (node.name);
    }

    void operator() (Assign& node) {
        expression (*node.expr);
        node.binding = lookup (node.name);
    }

    void operator() (IndexAssign& node) {
        expression (*node.object);
        expression (*node.key);
        expression (*node.value);
    }

    // Expressions

    void operator() (Literal&) {}

    void operator() (Variable& node) {
        node.binding = lookup (node.name);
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
        _frames.emplace_back();
        _frames.back().scopes.emplace_back();
        for (const auto& param : node.args)
            declare (param);

        for (auto& stmt : node.body)
            statement (*stmt);

        node.frame_size = _frames.back().size;
        _frames.pop_back();
    }

private:
    struct Local {
        std::string name;
        uint32_t slot;
    };

    // A function's (or the program's) frame while it's being resolved
    struct Frame {
        std::vector<std::vector<Local>> scopes; // innermost last
        uint32_t next { 0 };                    // the slot the next declaration takes
        uint32_t size { 0 };                    // the most slots in use at once
    };

    std::vector<Frame> _frames; // innermost last; the first is the program

    // A block's declarations end with it, and their slots are free for reuse
    void block (Block& block) {
        const uint32_t next = _frames.back().next;
        _frames.back().scopes.emplace_back();

        for (auto& stmt : block)
            statement (*stmt);

        // Looked up again: a function in the block pushes onto _frames, which
        // can move the frames and leave an earlier reference dangling
        Frame& frame = _frames.back();
        frame.scopes.pop_back();
        frame.next = next;
    }

    // A new variable in the innermost scope, or a global at the program's top level
    Binding declare (const std::string& name) {
        Frame& frame = _frames.back();
        if (frame.scopes.empty())
            return {};

        const uint32_t slot = frame.next++;
        frame.size          = std::max (frame.size, frame.next);
        frame.scopes.back().push_back ({ name, slot });
        return { Binding::local, slot };
    }

    // The innermost local with this name in the current frame, else a global.
    // Searching from the latest declaration also makes a redeclaration in the
    // same scope win over the earlier one.
    Binding lookup (const std::string& name) const {
        const Frame& frame = _frames.back();
        for (auto scope = frame.scopes.rbegin(); scope != frame.scopes.rend(); ++scope) {
            for (auto local = scope->rbegin(); local != scope->rend(); ++local) {
                if (local->name == name)
                    return { Binding::local, local->slot };
            }
        }
        return {};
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
