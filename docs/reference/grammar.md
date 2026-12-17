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

expression      → or
or              → and ( "or" and )*
and             → equality ( "and" equality )*
equality        → comparison ( ("==" | "!=") comparison )*
comparison      → concat ( ("<" | "<=" | ">" | ">=") concat )*
concat          → additive ( ".." concat )?
additive        → multiplicative ( ("+" | "-") multiplicative )*
multiplicative  → unary ( ("*" | "/" | "%") unary )*
unary           → ("-" | "not") unary | primary
primary         → NUMBER | STRING | "true" | "false" | "nil" | IDENTIFIER | "(" expression ")"
```

| Precedence | Operators | Associativity | Rule |
| --- | --- | --- | --- |
| 1 (lowest) | `or` | left | `or` |
| 2 | `and` | left | `and` |
| 3 | `==` `!=` | left | `equality` |
| 4 | `<` `<=` `>` `>=` | left | `comparison` |
| 5 | `..` | right | `concat` |
| 6 | `+` `-` | left | `additive` |
| 7 | `*` `/` `%` | left | `multiplicative` |
| 8 (highest) | unary `-` `not` | right | `unary` |
