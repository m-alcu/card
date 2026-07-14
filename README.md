# CARD dithering demo

An interactive demo of the **CARD** (cardinality-based) dithering algorithm — a modern C++20 port of an old Turbo C program (`CARD512.C`). It loads a grayscale image (`assets/lena512.bmp`), quantizes it from 256 gray levels down to a small number of output levels (`Ng`) using the CARD algorithm, and shows the original and the dithered result side by side. Two sliders let you change `Ng` (number of output levels) and `p` (rounding parameter) and re-dither in real time.

![lenna example - view](assets/Screen.png)

Built with [SDL3](https://libsdl.org/) for windowing/rendering and [Dear ImGui](https://github.com/ocornut/imgui) (vendored in `vendor/imgui`) for the UI.

## Project layout

```
src/main.cpp     — the whole program: CARD algorithm + SDL3/ImGui viewer
vendor/imgui     — Dear ImGui sources (SDL3 + SDL_Renderer3 backends)
assets/          — test image (lena512.bmp)
CMakeLists.txt   — build script
```

## How to compile

Requirements:

- CMake ≥ 3.16 and a C++20 compiler
- SDL3 development libraries
  - **Linux:** SDL3 is located through `pkg-config` (the exported CMake config of a `/usr/local` install is broken on this setup, so `sdl3.pc` must be visible to pkg-config).
  - **Windows:** use the official SDL3 VC development package and point `CMAKE_PREFIX_PATH` at it.

Build:

```sh
cmake -B build
cmake --build build
./build/card
```

On Windows:

```sh
cmake -B build -DCMAKE_PREFIX_PATH=C:/path/to/SDL3-devel-VC
cmake --build build --config Release
```

The path to `assets/` is baked in at configure time (`ASSETS_DIR` compile definition), so the executable can be run from anywhere.

## The maths behind the CARD algorithm

CARD is a *block-based, average-preserving* quantization/dithering scheme. Instead of deciding each output pixel independently (like ordered dithering) or diffusing error to neighbours (like Floyd–Steinberg), it decides how much total "ink" an area deserves and then distributes it recursively.

### Setup

Let the input image `f` have `Nf` gray levels (here `Nf = 256`, values `0 … 255`) and let the output image `g` have `Ng` levels (values `0 … Ng−1`). The image is processed in independent 8×8 blocks.

### Cardinality of a domain

For any rectangular domain `D`, its **cardinality** is simply the sum of its pixel values:

```
Card(D) = Σ_{(x,y) ∈ D} f(x,y)
```

This is the total brightness ("mass") of the region, implemented by `card2`.

### Step 1 — target cardinality of a block (`card5`)

Each 8×8 block gets a target output cardinality, i.e. how much total gray value the *output* block should contain once expressed in `Ng` levels. The input sum is rescaled by the factor

```
α = (n·(Ng−1) + 1) / (n·(Nf−1) + 1),      n = |D| = 64 pixels
```

which maps the range of possible input sums `[0, n(Nf−1)]` onto the range of possible output sums `[0, n(Ng−1)]` (the `+1`s account for the number of representable sums, not just their maximum). The target is then

```
CardG(D) = min( n·(Ng−1),  ⌊ α·Card(D) + p ⌋ )
```

The parameter `p ∈ [0,1]` biases the floor: `p = 0.5` is ordinary rounding, `p = 0` always rounds down, `p = 1` always rounds up. The `min` clamps to the maximum sum an output block can physically hold.

### Step 2 — recursive proportional splitting (`particion` + `card6`)

The block's cardinality is now distributed down to individual pixels by recursive bisection:

1. Split the domain `D` into two equal halves `D₁` and `D₂` (`particion` cuts a square horizontally into two wide rectangles, and a rectangle vertically into two squares, so the split alternates orientation as it descends).
2. Give `D₁` a share of the cardinality **proportional to its share of the input mass**:

   ```
   Card(D₁) = ⌊ Card_f(D₁) / Card_f(D) · CardG(D) + p ⌋
   ```

   clamped to `|D₁|·(Ng−1)`; if the whole input mass is zero, `D₁` gets 0.
3. The other half gets the remainder, `Card(D₂) = CardG(D) − Card(D₁)`, clamped likewise (any excess is pushed back to `D₁`). Because it is a remainder, no cardinality is ever created or lost during a split.
4. Recurse on each half (the code uses an explicit stack instead of recursion) until a domain is a single pixel. That pixel's output value is whatever cardinality is left, which by construction lies in `0 … Ng−1`.

### Why it works

Two invariants drive the result:

- **Exact conservation within a block:** at every split the children's cardinalities sum to the parent's, so the sum of the 64 output pixel values equals `CardG(D)` exactly. Since `CardG(D) ≈ α·Card(D)`, the **local average brightness of each 8×8 block is preserved** (up to one rounding of magnitude ≤ 1 level per block) — this is the defining property of a good dither.
- **Spatially faithful distribution:** because each half receives cardinality in proportion to its input mass, brighter sub-regions get more of the block's ink at every scale — 8×8, 8×4, 4×4, … down to 1×1. Edges and gradients inside a block are therefore respected, not smeared.

Compared with error diffusion, CARD is local (each block is independent, so it parallelizes trivially and has no directional "worm" artifacts from a serpentine scan), and unlike ordered dithering it adapts the dot placement to the actual image content rather than a fixed threshold matrix.

For display, the resulting levels `0 … Ng−1` are expanded back to `0 … 255` via `v ↦ round(v·255/(Ng−1))`.

## Reference

The algorithm was introduced in:

> [1] Y.-C. Hsueh, M.-G. Chern, and C.-H. Chu, "Image requantization by cardinality distribution," *Computers & Graphics*, vol. 15, no. 3, pp. 397–405, 1991, doi: [10.1016/0097-8493(91)90010-F](https://doi.org/10.1016/0097-8493(91)90010-F).

## Controls

- **Ng (output gray levels):** 2 – 32. At `Ng = 2` you get pure black-and-white halftoning.
- **p (rounding parameter):** 0.00 – 1.00. Values below 0.5 darken the result slightly, values above brighten it; the original program's default was 0.45.
