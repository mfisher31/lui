# Stack Safety

Each C++ function call takes a piece of the thread's stack, and gives it back when it returns. A function that calls itself, directly or through other functions, is **recursive**, and it takes one more piece for each level it goes down.

Lui recurses in six places: the parser, the resolver, the type checker, the tree-walking interpreter, the native compiler and the syntax tree's destructor. Each of them handles nested code by calling itself for the inner part, so each level of nesting in a script is another level of recursion in C++.

A thread's stack has a fixed size. A thread that goes past the end of it crashes, and takes the whole program with it, not just the script. So Lui stops deep code with an error before that can happen. Three different things recurse, and each one has its own guard:

| What recurses | When | Guard | Error |
| --- | --- | --- | --- |
| The parser, on its way down into nested code | while parsing | a level counter, plus `StackLimit` | `nesting too deep` |
| The resolver, the type checker, the interpreter, the compiler and the destructor, walking the finished tree | after parsing, including while the script runs | the tree's height, checked once while parsing | `nesting too deep` |
| Script functions calling each other | while the script runs | `StackLimit`, at each script call | `stack overflow` |

The second row is the least obvious: a check made while parsing is what keeps a running script safe. Evaluating any one expression or statement walks down its part of the tree, and the parser has already made sure no tree is more than 200 levels tall.

The sections below explain each guard. Height comes first, because two of them depend on it.

## Height and Depth

Both measure distance in the tree, from opposite ends:

- A node's **height** is the number of nodes on the longest path from it down to a leaf, itself included. A leaf's height is 1.
- A node's **depth** is the number of nodes from the root down to it, itself included. The root's depth is 1.

The root's height equals the depth of the deepest leaf, and that's the height of the whole tree.

This script:

```
if x > 0 then
    print (a + b * c)
else
    y = 1
end
```

parses into this tree, with each node's height **h** and depth **d**:

```{mermaid}
flowchart TD
    if["If<br/>h6 d1"]
    gt["#gt;<br/>h2 d2"]
    x["x<br/>h1 d3"]
    zero["0<br/>h1 d3"]
    stmt["ExprStmt<br/>h5 d2"]
    fcall["Call<br/>h4 d3"]
    print["print<br/>h1 d4"]
    add["+<br/>h3 d4"]
    a["a<br/>h1 d5"]
    mul["*<br/>h2 d5"]
    b["b<br/>h1 d6"]
    c["c<br/>h1 d6"]
    assign["Assign y<br/>h2 d2"]
    one["1<br/>h1 d3"]

    if -- condition --> gt
    gt --> x
    gt --> zero
    if -- body --> stmt
    stmt --> fcall
    fcall --> print
    fcall --> add
    add --> a
    add --> mul
    mul --> b
    mul --> c
    if -- else --> assign
    assign --> one
```

- **Only the tallest child counts.** The `If` has children of height 2, 5 and 2, so its height is 1 + 5 = 6.
- **Height and depth are independent.** `print`, `a` and `b` all have height 1, at depths 4, 5 and 6.
- **A block isn't a node.** The `then` body and the `else` part are lists of statements. A list's height is the height of its tallest statement, with no level for the list itself.

## The Nesting Limit

`Parser::max_nesting` is 200. It limits two things: the height of the tree, and the depth of the parser's own recursion.

### Tree Height

`Expr` and `Stmt` each have a `height` field. The parser makes every node through its `make_expr` and `make_stmt` members, which set the height and check it:

```cpp
expr->height = 1 + std::visit (ChildHeight {}, expr->node);
if (expr->height > max_nesting)
    fail ("nesting too deep");
```

The parser builds the tree bottom-up: a node's children always exist before the node does. In `1 + 2 * 3` it makes `1`, then `2`, `3` and `*`, and `+` last. So when a node is made, its children's heights are already stored, and its own height is one more than the tallest of them. No subtree is walked, and a tree never gets past the limit, even while it's being built.

Height is the measure that's known at that moment. A node's depth depends on the nodes that will be built around it later.

`ChildHeight` is a visitor with one `operator()` for each node type. Each overload returns the height of that node's tallest child, or 0 for a node with none:

```cpp
uint32_t operator() (const Literal&) const { return 0; }
uint32_t operator() (const Unary& u) const { return height (u.operand); }
uint32_t operator() (const Binary& b) const { return tallest (b.lhs, b.rhs); }
uint32_t operator() (const While& w) const { return tallest (w.condition, w.body); }
```

- `std::visit` calls the overload for the type the node's variant holds. It needs an overload for every type, so adding a node type without one is a compile error.
- `height` is overloaded for `ExprPtr` (0 for a missing expression, such as a bare `return`), `StmtPtr` and `Block` (its tallest statement).
- `tallest` takes any number of children of any of those types, and returns the height of the tallest.
- `Function` is an expression whose child is a block of statements, so code inside a function counts toward the same limit as the code around it.

Every pass after the parser that recurses over the tree uses a few C++ frames per level, and none of them checks anything itself:

- the resolver
- the type checker
- the interpreter
- the native compiler
- the tree's destructor, through `std::unique_ptr`

The height limit keeps all of them within a known amount of stack.

A long chain of one operator, such as `a + a + ... + a`, is parsed in a loop without recursion, but it builds a tree as tall as the chain is long. The height check limits it like any other nesting.

### Parser Recursion

The height check can't protect the parser itself, because of when it runs. Take `- - - 1`:

1. The parser calls `unary` for the first `-`.
2. That calls `unary` for the second `-`, which calls `unary` for the third.
3. The third reaches `1` and makes the `Literal` node.
4. Only now does the recursion start to return. Each `unary` makes its `Unary` node on the way back up, and each node's height is checked as it's made.

So the heights are checked on the way **up**, after the parser has already gone all the way **down**. With 100,000 `-` signs, the parser would run out of stack in step 2, before a single height was checked. Parentheses are worse: `((1))` makes no nodes at all, just the literal `1` with height 1, but the parser still goes one level down for each `(`.

The parser's way down needs a guard of its own, one that counts levels as it goes.

`_nesting` counts the levels of the parser's own recursion. It's a depth: the parser enters nested code from the outside in. A `Nesting` guard adds one level for as long as it's in scope, and fails with `nesting too deep` when the count would pass `max_nesting`. There's a guard in each place the parser can recurse without limit:

- `block`, for each block of statements
- `expression`, for each parenthesized expression, argument, index, table entry and condition
- `unary`, for each unary operator applied to another
- `binary`, for the right operand of `..`, which is right-associative

Binary operators are parsed by precedence climbing, so the other recursion in `binary` goes at most one level for each of the eleven precedence levels, and needs no guard.

The script's own block and the argument list of a call each count as a level. So `print (` followed by 198 `(` reaches the limit.

## StackLimit

The nesting limit counts levels, but the stack a level uses varies with the build and the thread. `StackLimit` checks the actual stack of the running thread. It's declared in `threadstack.hpp`.

`thread_stack_end()` gives the lowest address of the calling thread's stack: the stack grows down toward it.

| Platform | Source |
| --- | --- |
| macOS | `pthread_get_stackaddr_np` minus `pthread_get_stacksize_np` |
| Linux | `pthread_getattr_np` and `pthread_attr_getstack` |
| Windows | `GetCurrentThreadStackLimits` |
| Any other | unknown: the limit is never reached |

A `StackLimit` is made on the thread it watches. It sets a floor above the stack's end, keeping back a reserve:

- 128 KB, or
- half of what's left of the stack when it's made, if that's less, for a thread with a small stack.

`reached()` is true once the current stack position is below the floor. The position is the current function's frame address, from `__builtin_frame_address`, or `_AddressOfReturnAddress` with MSVC. Addresses are compared as integers, because comparing pointers to unrelated objects isn't defined in C++.

The reserve is room for everything that runs between two checks:

- the frames of the code between one checked call and the next
- native functions
- throwing the error and unwinding

### Where It's Checked

- **The parser** makes a `StackLimit` when it starts, on the thread that's parsing. Each `Nesting` guard checks it, as well as the level count.
- **The state** makes one at the start of each run, since each run may be on a different thread. Each script call checks it before entering the function, and throws `stack overflow` when it's reached.

Script calls need this check because the tree can't limit them. This script is a tree only a few levels tall:

```
function f()
    f()
end
f()
```

But running it calls `f` forever, and each call goes one more level down the C++ stack. How deep calls go depends on what the script does as it runs, not on the shape of its code, so only a check made while it runs can catch it.

That's the only check the interpreter needs. Between two script calls, it's running one function body, and that body's tree is at most 200 levels tall.

Compiled programs don't check their stack yet. A compiled program whose calls nest too deeply crashes.

### Stack Use

| | Release build | Debug build |
| --- | --- | --- |
| A script call | under 1 KB | about 5 KB |
| A level of parentheses, while parsing | about 0.65 KB | about 2 KB |
| Walking and destroying a tree 200 levels tall | well under 128 KB | about 384 KB |

So on an 8 MB stack a release build reaches about 10,900 nested script calls. A release build stays safe on a thread with a 128 KB stack, and a debug build needs about 384 KB for the deepest trees, which is under the 512 KB that macOS gives a new thread.
