# The Math Module

The `math` module comes with Lui. It has the functions the operators don't cover: trigonometry, powers and logarithms, rounding, and turning a `double` into an `int`. A script imports it like any module:

```
import math

var angle = math.pi / 4
print (math.sin (angle))      # 0.7071067811865475
```

or brings in only the names it uses:

```
from math import sqrt, pow

print (sqrt (2.0), pow (2, 10))   # 1.4142135623730951   1024.0
```

Most of its functions are the C library's own math functions, declared in an `extern` block (see [](c-functions.md)), so a call is a direct call to C. A compiled program calls them as fast as C++ does, and many become a single machine instruction. The rest are written in Lui. The module is the file `math.lui` in the folder of modules that come with Lui (see [Where Modules Are Found](modules.md#where-modules-are-found)), and it's a short file worth reading.

Every function takes and gives `double`s unless it says otherwise. An `int` argument is turned into a `double`, so `pow (2, 10)` is the same as `pow (2.0, 10.0)`.

## Constants

| Name | Value |
| --- | --- |
| `pi` | π, 3.141592653589793: half a turn, in radians |
| `tau` | 2π, 6.283185307179586: a whole turn |
| `e` | 2.718281828459045, the base of natural logarithms |

They're variables the module exports, so code could change them. Don't: every file that imports `math` shares them.

## Trigonometry

Angles are in **radians**: a whole turn is `tau`, so 90 degrees is `tau / 4`, or `pi / 2`. To turn degrees into radians, multiply by `pi / 180`.

| Function | Gives |
| --- | --- |
| `sin (x)`, `cos (x)`, `tan (x)` | the sine, cosine and tangent of the angle `x` |
| `asin (x)`, `acos (x)`, `atan (x)` | the angle whose sine, cosine or tangent is `x` |
| `atan2 (y, x)` | the angle of the point (`x`, `y`) from the positive x axis, from -π to π. Unlike `atan (y / x)`, it knows which quarter the point is in, and works when `x` is 0 |
| `sinh (x)`, `cosh (x)`, `tanh (x)` | the hyperbolic sine, cosine and tangent. `tanh` is a common soft clipper in audio: it keeps any input between -1 and 1 |

An oscillator is the most common use in audio. This works out one second of a 440 Hz sine wave at 48000 samples a second:

```
import math

var rate = 48000
var phase = 0.0
var step = math.tau * 440 / rate   # how far round the circle each sample moves
var i = 0
while i < rate do
    var sample = math.sin (phase)
    phase += step
    i += 1
end
```

## Powers and Logarithms

| Function | Gives |
| --- | --- |
| `pow (base, exponent)` | `base` to the power `exponent` |
| `sqrt (x)`, `cbrt (x)` | the square root and the cube root |
| `hypot (x, y)` | `sqrt (x * x + y * y)`, the length of the line to (`x`, `y`), without overflowing when `x` or `y` is huge |
| `exp (x)`, `exp2 (x)` | `e` to the power `x`, and 2 to the power `x` |
| `log (x)`, `log2 (x)`, `log10 (x)` | the logarithm of `x` to base `e`, 2 and 10 |

A square root or logarithm of a negative number has no answer that's a real number, so it gives NaN, "not a number". The logarithm of 0 is negative infinity.

Decibels are a logarithm too. A gain of `g` is `20 * log10 (g)` decibels, and the other way, `d` decibels is a gain of `pow (10, d / 20)`.

## Rounding

These round a `double` to a whole number, and give it as a `double`:

| Function | Rounds | `2.5` | `-2.5` |
| --- | --- | --- | --- |
| `floor (x)` | down | `2.0` | `-3.0` |
| `ceil (x)` | up | `3.0` | `-2.0` |
| `round (x)` | to the nearest; a half away from zero | `3.0` | `-3.0` |
| `trunc (x)` | toward zero, dropping the fraction | `2.0` | `-2.0` |

### Rounding to an Int

An `int` becomes a `double` on its own wherever a `double` is expected, since that needs no choice. The other way does: which whole number should 2.5 become? So a `double` is turned into an `int` with one of these, which round the same ways as the table above, and give an `int`:

| Function | Rounds |
| --- | --- |
| `floor_int (x)` | down |
| `ceil_int (x)` | up |
| `round_int (x)` | to the nearest; a half away from zero |
| `trunc_int (x)` | toward zero |

```
import math

var samples = 44100 * 1.5
var whole = math.round_int (samples)   # 66150, an int
```

A `double` too big for an `int`, or NaN, has no `int` to round to, and the result is meaningless. Check the value first where it could be.

## Comparing and Limiting

| Function | Gives |
| --- | --- |
| `abs (x)` | `x` without its sign: `abs (-3.5)` is `3.5` |
| `abs_int (n)` | the same, for an `int` |
| `min (a, b)`, `max (a, b)` | the smaller and the larger of two `double`s |
| `min_int (a, b)`, `max_int (a, b)` | the same, for `int`s |
| `clamp (v, lo, hi)` | `v`, kept between `lo` and `hi`: `lo` if it's below, `hi` if it's above |
| `lerp (a, b, t)` | the value a fraction `t` of the way from `a` to `b`: `a` when `t` is 0, `b` when it's 1, and halfway at 0.5 |

A function's name says the type it works on, since a module's function has one type: `abs` is for `double`s, and `abs_int` for `int`s. The same goes for rounding: `round` gives a `double`, and `round_int` an `int`.

`clamp` keeps a value in a safe range, such as a gain between 0 and 1, and `lerp` fades between two values:

```
import math

var gain = math.clamp (1.25, 0.0, 1.0)   # 1.0
var mixed = math.lerp (0.8, 0.2, 0.3)    # 0.62: 70% of 0.8 and 30% of 0.2
```
