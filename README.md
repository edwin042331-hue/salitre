# Salitre

[![CI](https://github.com/edwin042331-hue/salitre/actions/workflows/ci.yml/badge.svg)](https://github.com/edwin042331-hue/salitre/actions/workflows/ci.yml)

Water, sand and snow that push each other around in real time, simulated on the GPU with WebGPU
compute shaders and a C++20 host compiled to WebAssembly.

**[Open the demo](https://edwin042331-hue.github.io/salitre/)** (needs a browser with WebGPU, such as
Chrome or Edge) · [Versión en español](README.es.md)

![Water climbing over a pile of sand while a snowball slides down the other side](docs/media/mixed.webp)

## What is in it

- An MLS-MPM solver in three WGSL kernels: one atomic operation per particle and step, no fixed point.
- Three materials on the same grid: weakly compressible water, Drucker-Prager sand, and snow that
  compacts and hardens.
- A C++20 host that owns the device, the pacing, the timestamp profiler and the renderer. Particles
  are drawn straight from their storage buffers and never return to the CPU.
- A serial reference solver in C++, tested against physical laws. CI runs the kernels against it on
  every pull request.

## Performance

Time per simulation step on an **integrated** Intel GPU (Gen 12LP), median of five runs, before and
after replacing the atomic scatter with cell lists:

| Scene | Particles | Before | After | |
|---|--:|--:|--:|--:|
| Dam break | 43,040 | 0.836 ms | 0.262 ms | 3.2× |
| Dam break | 100,365 | 1.850 ms | 0.554 ms | 3.3× |
| Dam break | 230,950 | 4.282 ms | 1.338 ms | 3.2× |
| Sand column | 52,540 | 1.174 ms | 0.431 ms | 2.7× |
| Snow impact | 74,932 | 1.954 ms | 0.529 ms | 3.7× |
| All three | 97,168 | 1.868 ms | 0.618 ms | 3.0× |

At medium resolution, around 43 thousand particles, the dam break runs in real time at 60 frames per
second on that machine. Higher resolutions need more and shorter steps, so they play in slow motion.

[docs/DESIGN.md](docs/DESIGN.md) explains how the bottleneck was found, the design decisions and the
known limits.

## Build

The web build needs [Emscripten](https://emscripten.org) 7.0.5:

```sh
emcmake cmake -S . -B build-web && cmake --build build-web
mkdir -p dist && cp web/* build-web/salitre.js build-web/salitre.wasm dist/
npm ci
npm run serve        # http://127.0.0.1:8080
```

The physics tests need only CMake and a C++20 compiler:

```sh
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

Without a native toolchain, `npm run test:physics` builds and runs them with a WebAssembly clang.

With `dist/` built and Chrome installed, `npm run test:gpu` compares the kernels with the reference
solver and `npm run bench` reproduces the "After" column.

## Layout

```
src/core/   reference solver, scenes and units; no GPU, no browser
src/gpu/    device, simulation, profiler and renderer on webgpu_cpp.h
src/app/    browser entry point and frame pacing
shaders/    WGSL kernels and rendering
tests/      physics suite and GPU comparison
bench/      benchmark
```

## Next

- Periodic particle sorting; the expected gain is measured in the design notes.
- Three dimensions.
- A CUDA backend, to compare both on NVIDIA hardware.

## License

[MIT](LICENSE) © 2026 Edwin Villa
