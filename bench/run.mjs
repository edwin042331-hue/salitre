// Usage: node bench/run.mjs [label] [warm-up steps]
// Prints a table and writes build/bench-<label>.json. Needs dist/ and a real GPU.
import { mkdirSync, writeFileSync } from 'node:fs';
import { open } from '../tools/browser.mjs';

const label = process.argv[2] ?? 'local';
const REPEATS = 5;
const WARMUP = Number(process.argv[3] ?? 1500); // steps before the clock starts, so the material is already moving
const STEPS = 640;
const CASES = [[0, 144], [0, 216], [0, 324], [1, 216], [2, 216], [3, 216]];
const median = (xs) => [...xs].sort((a, b) => a - b)[Math.floor(xs.length / 2)];

const demo = await open();
console.log(`adapter: ${demo.info.adapter}. Median of ${REPEATS} runs, kernel times in ms.\n`);
console.log('| scene | particles | grid | ms/step | M particles/s | cells | nodes | G2P |');
console.log('|---|--:|--:|--:|--:|--:|--:|--:|');
const rows = [];
for (const [scene, ny] of CASES) {
  const runs = [];
  for (let n = 0; n < REPEATS; n++) runs.push(await demo.call('bench', 'bench', scene, ny, WARMUP, STEPS));
  const { scene: name, particles, nx } = runs[0];
  const msPerStep = median(runs.map((r) => r.msPerStep));
  const kernels = Object.fromEntries(Object.keys(runs[0].kernels)
    .map((k) => [k, median(runs.map((r) => r.kernels[k]))]));
  const spread = runs.map((r) => r.msPerStep);
  rows.push({ scene: name, particles, nx, ny, msPerStep, min: Math.min(...spread), max: Math.max(...spread), kernels });
  console.log(`| ${name} | ${particles.toLocaleString('en')} | ${nx}×${ny} | ${msPerStep.toFixed(3)} `
    + `| ${(particles / msPerStep / 1000).toFixed(0)} | ${Object.values(kernels).map((v) => v.toFixed(3)).join(' | ')} |`);
}
if (demo.errors.length) console.error(demo.errors.join('\n'));
await demo.close();
mkdirSync('build', { recursive: true });
writeFileSync(`build/bench-${label}.json`, JSON.stringify({ adapter: demo.info.adapter, rows }, null, 2));
