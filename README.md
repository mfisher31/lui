
## Grammar

```ebnf
program         → statement*
statement       → print
print           → "print" expression

expression      → additive
additive        → multiplicative ( ("+" | "-") multiplicative )*
multiplicative  → primary ( ("*" | "/" ) primary)*
primary         → NUMBER | "(" expression ")"
```

| Precedence | Operators | Associativity | Rule |
| --- | --- | --- | --- |
| 1 (lowest) | `+` `-` | left | `additive` |
| 2 (highest) | `*` `/` | left | `multiplicative` |