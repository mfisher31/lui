# Lui

Lui is a small, statically typed scripting language for realtime audio and user interfaces. Its syntax is close to Lua's, with C's operators, and it embeds in C++ programs through a header-based API.

```
function scale (x: double, gain: double): double
    return x * gain
end

var voices = 8
print ("voices: " .. voices .. ", level: " .. scale (0.5, 0.8))
```

Lui is in early development. The reference describes the language as designed, and parts of it aren't implemented yet.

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
internals/index
```
