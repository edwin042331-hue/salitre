// Builds and runs the physics suite with a clang that is itself WebAssembly. No native toolchain is
// required, which helps on locked-down machines. CI compiles the same sources natively with CMake.
import { mkdirSync, readFileSync, readdirSync, writeFileSync } from 'node:fs';
import { WASI } from 'node:wasi';
import { runClang } from '@yowasp/clang';

const sources = { src: { core: {} }, tests: {} };
for (const f of readdirSync('src/core')) sources.src.core[f] = readFileSync(`src/core/${f}`);
for (const f of ['check.hpp', 'physics_test.cpp']) sources.tests[f] = readFileSync(`tests/${f}`);

const units = Object.keys(sources.src.core).filter((f) => f.endsWith('.cpp')).map((f) => `src/core/${f}`);
const flags = ['-std=c++20', '-O2', '-Wall', '-Wextra', '-Werror', '-fno-exceptions', '-Isrc', '-Itests'];
const decode = new TextDecoder();
const print = (bytes) => bytes && process.stderr.write(decode.decode(bytes));

const out = await runClang(
  ['clang++', ...flags, ...units, 'tests/physics_test.cpp', '-o', 'physics_test.wasm'],
  sources,
  { stdout: print, stderr: print },
);
mkdirSync('build', { recursive: true });
writeFileSync('build/physics_test.wasm', out['physics_test.wasm']);

const wasi = new WASI({ version: 'preview1', args: ['physics_test', ...process.argv.slice(2)] });
const module = await WebAssembly.compile(out['physics_test.wasm']);
const instance = await WebAssembly.instantiate(module, wasi.getImportObject());
process.exitCode = wasi.start(instance);
