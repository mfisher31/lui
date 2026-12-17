# Grammar

```text
program         → block
block           → ";"* ( statement ";"* )* ( return ";"* )?
statement       → print | varDecl | assignment | if
return          → "return" expression?
if              → "if" expression "then" block
                  ( "elseif" expression "then" block )*
                  ( "else" block )? "end"
print           → "print" expression
varDecl         → "var" IDENTIFIER "=" expression
assignment      → target ( assignOp expression | "++" | "--" )
target          → IDENTIFIER | call "[" expression "]" | call "." IDENTIFIER
assignOp        → "=" | "+=" | "-=" | "*=" | "/=" | "%=" | "..="
                  | "&=" | "|=" | "^=" | "<<=" | ">>="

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
unary           → ("-" | "~" | "not") unary | primary
primary         → NUMBER | STRING | "true" | "false" | "nil" | IDENTIFIER | "(" expression ")"
```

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
| 12 (highest) | unary `-` `~` `not` | right | `unary` |
