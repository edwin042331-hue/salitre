// Runs every scene on the GPU kernels and on the C++ reference solver and compares trajectories.
//
// The run is kept short on purpose. Granular and free-surface flow is chaotic: rounding differs
// between the two, so positions diverge exponentially and a long comparison would only measure
// that. Within this horizon a mistake in a kernel shows up orders of magnitude above the noise.
import { open } from '../../tools/browser.mjs';

const STEPS = 300;
const RMS_LIMIT = 0.001; // cells, fifty times the error of a correct build

const demo = await open();
console.log(`adapter: ${demo.info.adapter}`);
let failed = 0;
for (let scene = 0; scene < 4; scene++) {
  const r = await demo.call('compare', 'compare', scene, 72, STEPS);
  const ok = r.finite && r.rms < RMS_LIMIT && r.travel > 10 * RMS_LIMIT;
  failed += ok ? 0 : 1;
  console.log(`${ok ? 'ok  ' : 'FAIL'}  ${r.scene}: ${r.particles} particles, ${r.steps} steps, `
    + `mean travel ${r.travel.toFixed(3)}, rms error ${r.rms.toExponential(2)}, max ${r.max.toExponential(2)} cells`);
}
if (demo.errors.length) {
  failed++;
  console.log(`FAIL  browser reported errors:\n${demo.errors.join('\n')}`);
}
await demo.close();
process.exitCode = failed ? 1 : 0;
