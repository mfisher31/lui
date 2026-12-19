# Editor Support

This plan is for a **language server**: a mode of `build/lui` that editors talk to while someone writes Lui. It colors code by what each name means, shows errors as you type, shows the type of whatever the cursor is on, and jumps to where a name is declared. None of it is built yet.

## What It's For

An editor colors code using a **grammar**: a set of patterns that match text. The VSCode extension in `editors/vscode/` has one. Patterns only see text, so they guess what a name is from what's around it. In

```
var gain = 0.5
function apply (x: double): double
    return x * gain
end
```

a pattern can tell that `apply` is being declared, but it can't tell that `x` is a parameter and `gain` is a global: they look the same. It also can't find mistakes. A wrong type is only found when the script runs.

Lui already knows all of this. The parser builds the syntax tree, the resolver works out what every name refers to, and the type checker works out every expression's type and finds type errors. A language server runs those same stages on the file being edited, and tells the editor what they found.

### Terms

- The **Language Server Protocol**, or **LSP**, is a standard set of messages between an editor and a language server. VSCode speaks it, and so do many other editors, so one server works in all of them.
- **JSON-RPC** is how those messages are written: each one is a JSON object, sent with a `Content-Length` header that says how many bytes it has.
- **Semantic tokens** are what the server sends for coloring: for each name in the file, where it is, how long it is, and what kind of thing it is, such as a parameter or a type.
- **Diagnostics** are the errors and warnings the server finds, each with a range of the file and a message. The editor underlines the range.
- **Hover** is what the editor shows when the mouse rests on a name: here, its type.

## How It Fits Together

1. The VSCode extension starts `build/lui --lsp` when a `.lui` file is opened.
2. The editor and the server send messages over the server's standard input and output.
3. When the file is opened or changed, the editor sends its whole text. The server parses, resolves and checks it, then sends back the diagnostics.
4. The editor asks for semantic tokens, hover text, or where a name is declared, and the server answers from the syntax tree it kept for the file.

Checking a file of a few hundred lines takes well under a millisecond, so the server can check the whole file again after every change. It doesn't need to update its results bit by bit.

The extension keeps its grammar. It colors the file straight away, before the server has answered, and it colors what semantic tokens don't cover: comments, strings, numbers and operators.

## The Server

### Messages

The server reads messages from standard input, handles each one, and writes its answers to standard output. The first version needs:

| Message | What the server does |
|---|---|
| `initialize` | says what it can do: which kinds of tokens it sends, and that it answers hover and definition requests |
| `textDocument/didOpen`, `didChange` | keeps the file's new text, checks it, and sends `publishDiagnostics` |
| `textDocument/didClose` | forgets the file |
| `textDocument/semanticTokens/full` | sends the tokens for the whole file |
| `textDocument/hover` | sends the type of the expression under the cursor |
| `textDocument/definition` | sends where the name under the cursor is declared |
| `shutdown`, `exit` | stops |

Messages are JSON, so the server needs to read and write JSON. Lui has no dependencies apart from GoogleTest, so a small JSON reader and writer of its own, for just what LSP uses, keeps it that way.

### Checking a File

Each open file is checked on its own `lui::State`, so files can't affect each other. Imports are found the way `build/lui` finds them, relative to the file's directory. A module that's open in the editor is read from the editor's text, not from the disk, so a change to a module shows up in the files that import it before it's saved.

Nothing is run: the server only parses, resolves and checks. A file's `extern` declarations are checked but not looked up, since the server isn't the program that will call them.

## Coloring

Each name gets a **token type**, and sometimes **modifiers**. VSCode's color themes already have colors for the standard ones:

| Lui | Token type | Modifiers |
|---|---|---|
| a module's name, as in `biquad.lowpass` | `namespace` | |
| a type's name | `type` | `declaration` where it's declared |
| `int`, `double`, `bool`, `string` | `type` | `defaultLibrary` |
| a parameter | `parameter` | |
| a local variable | `variable` | `declaration` where it's declared |
| a global variable | `variable` | `static` |
| a record's field | `property` | |
| a function | `function` | `declaration` where it's declared |
| `print`, `len`, a built-in module's function | `function` | `defaultLibrary` |
| a C function | `function` | a modifier of Lui's own, `extern`, which a theme can color |
| a built-in module's constant | `variable` | `readonly`, `defaultLibrary` |

The type checker decides which names are functions: a variable that holds a function, such as `var f = function (x: int): int ... end`, is colored as a function where it's called.

### Positions in the Syntax Tree

To send a token, the server needs to know where each name is. The syntax tree keeps where each expression and statement starts, but not where every name is:

- a function's parameter names
- the name in `var x` and `function f`
- the field names in a record type and a table constructor
- the names in an `extern` block

The parser has to record a position for each of these. Hover also needs to know where an expression ends, not just where it starts, to find the expression the cursor is inside.

## Errors as You Type

The parser, resolver and checker each report an error by throwing a `std::runtime_error` whose message starts with `error:line:column`. The server needs the position and the message separately, and needs a range to underline, not a single point. So errors become a type of their own, with a start, an end and a message. `build/lui` prints them the same way it does now.

The first version reports the first error in each file, since that's where the stages stop. Finding more than one means **recovering**: carrying on after an error, by skipping to the next statement in the parser, and by giving an expression with a wrong type a type that fits anything in the checker. That's a later step.

When a file doesn't parse, there's no syntax tree to make tokens from. The server sends the tokens from the last time the file parsed, moved to fit the text where it can, so colors don't flicker off while someone is in the middle of typing.

## The Extension

The extension gets a small JavaScript file that starts the server with the `vscode-languageclient` package, which handles the protocol on the editor's side. A setting, `lui.path`, says where `build/lui` is.

Other editors that speak LSP, such as Neovim, Helix, Zed and Emacs, can use the same server with a few lines of their own configuration.

## Tests

The server is tested in GoogleTest by giving it messages and checking its answers, without an editor: open a file with a type error and check the diagnostic's range, ask for tokens and check each one's type, hover over an expression and check the type shown.

## Steps

1. **A better grammar**, for the extension as it is: parameters, type annotations after `:` and `->`, the name in `var x`, module names, and `extern` blocks.
2. **Errors as values**, with a start, an end and a message.
3. **Positions** for every name in the syntax tree, and where each expression ends.
4. **`lui --lsp` with diagnostics:** JSON, the messages, checking files and their modules, and the extension's JavaScript. *Milestone: type errors are underlined as you type.*
5. **Semantic tokens.** *Milestone: every name is colored by what it is.*
6. **Hover** with types.
7. **Go to definition.**
8. **Recovery**, for more than one error at a time.
9. **Completion:** the names in scope, and a record's fields after `.`.

## Open Questions

- **JSON:** a small reader and writer of Lui's own, or a library.
- **Unsaved modules:** how a file that imports a module open in the editor is checked again when the module changes.
- **Building the extension:** the JavaScript needs `vscode-languageclient`, installed with npm, and the extension packaged. Where that happens, and whether CMake does it.
- **Warnings:** what Lui would warn about, such as an unused variable, or a `var` that's never changed.
