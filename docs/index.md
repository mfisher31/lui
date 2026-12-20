# Lui

Lui is a small, statically typed scripting language for realtime audio and user interfaces. Its syntax is close to Lua's, with C's operators. It runs scripts in an interpreter, compiles them into programs of their own, and embeds in C++ programs. It comes with a C++ toolkit for user interfaces.

```
function scale (x: double, gain: double): double
    return x * gain
end

var voices = 8
print ("voices: " .. voices .. ", level: " .. scale (0.5, 0.8))
```

Lui is in early development. The reference describes the language as designed, and says where a part isn't built yet.

```{toctree}
:maxdepth: 2
:caption: Guide

guide/getting-started
```

```{toctree}
:maxdepth: 2
:caption: Reference

reference/index
```

```{toctree}
:maxdepth: 2
:caption: C++

embedding/index
widgets/index
internals/index
```

```{toctree}
:maxdepth: 1
:caption: Plans

plans/index
```
