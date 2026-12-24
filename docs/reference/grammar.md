# Grammar

```text
program         → block
block           → ";"* ( statement ";"* )* ( return ";"* )?
statement       → varDecl | functionDecl | typeDecl | classDecl | interfaceDecl | assignment | call
                  | if | while | "break" | "continue"
                  | import | export | extern
import          → "import" moduleName ( "as" IDENTIFIER )?
                  | "from" moduleName "import" importName ( "," importName )*
importName      → IDENTIFIER ( "as" IDENTIFIER )?
moduleName      → IDENTIFIER ( "." IDENTIFIER )*
export          → "export" ( varDecl | functionDecl | typeDecl | classDecl | interfaceDecl )
extern          → "extern" STRING? ( externType | externStruct | externFunction )* "end"
externType      → "export"? "type" IDENTIFIER
externStruct    → "export"? "struct" IDENTIFIER ( IDENTIFIER ":" type )+ "end"
externFunction  → "export"? "function" IDENTIFIER
                  "(" ( IDENTIFIER ":" type ( "," IDENTIFIER ":" type )* )? ")"
                  ( ":" type )? ( "=" STRING )?
return          → "return" expression?
varDecl         → "var" IDENTIFIER ( ":" type )? "=" expression
                  | "var" IDENTIFIER ":" type        (a fixed-size array, which has no value)
functionDecl    → "function" IDENTIFIER functionBody
typeDecl        → "type" IDENTIFIER "=" type
classDecl       → "class" IDENTIFIER ( ":" type ( "," type )* )? ( classField | "override"? functionDecl )* "end"
classField      → IDENTIFIER ":" type ( "=" expression )?
interfaceDecl   → "interface" IDENTIFIER interfaceMethod* "end"
interfaceMethod → "function" IDENTIFIER "(" parameters? ")" ( ":" type )?
assignment      → target ( assignOp expression | "++" | "--" )
target          → IDENTIFIER | call "[" expression "]" | call "." IDENTIFIER
assignOp        → "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "..="
                  | "&=" | "|=" | "^=" | "<<=" | ">>="
if              → "if" expression "then" block
                  ( "elseif" expression "then" block )*
                  ( "else" block )? "end"
while           → "while" expression "do" block "end"

expression      → or
or              → and ( "or" and )*
and             → bitOr ( "and" bitOr )*
bitOr           → bitXor ( "|" bitXor )*
bitXor          → bitAnd ( "^" bitAnd )*
bitAnd          → equality ( "&" equality )*
equality        → comparison ( ("==" | "!=") comparison )*
comparison      → shift ( ("<" | "<=" | ">" | ">=") shift )*
shift           → concat ( ("<<" | ">>") concat )*
concat          → additive ( ".." concat )?
additive        → multiplicative ( ("+" | "-") multiplicative )*
multiplicative  → unary ( ("*" | "/" | "%") unary )*
unary           → ("-" | "~" | "not") unary | conversion
conversion      → call ( "as" type )*
call            → primary ( "(" arguments? ")" | "[" expression "]" | "." IDENTIFIER )*
arguments       → expression ( "," expression )*
primary         → NUMBER | STRING | "true" | "false" | "nil" | "self" | IDENTIFIER
                  | "super" "." IDENTIFIER "(" arguments? ")"
                  | "(" expression ")" | "function" functionBody | table
                  | conditional
conditional     → "if" expression "then" expression
                  ( "elseif" expression "then" expression )*
                  "else" expression
functionBody    → "(" parameters? ")" ( ":" type )? block "end"
parameters      → parameter ( "," parameter )*
parameter       → IDENTIFIER ":" type
table           → "{" ( entry ( ( "," | ";" ) entry )* ( "," | ";" )? )? "}"
entry           → "[" expression "]" "=" expression | IDENTIFIER "=" expression | expression

type            → baseType "*"? "?"?        ("*" only after a struct's name)
baseType        → IDENTIFIER ( "." IDENTIFIER )?
                  | "[" type ( ":" type | "," NUMBER )? "]"
                  | "{" field ( "," field )* ","? "}"
                  | "(" types? ")" "->" ( type | "(" ")" )
                  | "(" type ")"
field           → IDENTIFIER ":" type
types           → type ( "," type )*
```

`import`, `export`, `extern`, `class` and `interface` are only allowed at the top level of a file. `self` is only allowed inside a class's methods, and `super` only inside the methods of a class that extends another. The types after a class's `:` name the class it extends, if any, first, then interfaces, and the type after `as` names a class. In a type, `module.Name` is a type a module exports: see [](modules.md).

In a type, `[T]` is an array, `[K: V]` a map, `{ ... }` a record, and `(A, B) -> R` a function. `-> ()` is the result of a function that returns no value. Brackets around a single type only group it. `->` groups to the right, so `(int) -> (int) -> int` is a function that returns a function.

| Precedence | Operators | Associativity | Rule |
| --- | --- | --- | --- |
| 1 (lowest) | `or` | left | `or` |
| 2 | `and` | left | `and` |
| 3 | `\|` | left | `bitOr` |
| 4 | `^` | left | `bitXor` |
| 5 | `&` | left | `bitAnd` |
| 6 | `==` `!=` | left | `equality` |
| 7 | `<` `<=` `>` `>=` | left | `comparison` |
| 8 | `<<` `>>` | left | `shift` |
| 9 | `..` | right | `concat` |
| 10 | `+` `-` | left | `additive` |
| 11 | `*` `/` `%` | left | `multiplicative` |
| 12 | unary `-` `~` `not` | right | `unary` |
| 13 (highest) | calls `f (x)`, indexing `t[k]` and `t.name` | left | `call` |

A conditional's last branch is a whole `expression`, so it reaches as far right as it can: `if c then a else b + 1` is `if c then a else (b + 1)`.

A statement that's only an expression has to be a call, such as `print (x)`. `break` and `continue` have to be inside a loop in the same function. Comments, which run from `#` to the end of a line, can appear between any two tokens.
