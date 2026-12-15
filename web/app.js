// Widgets only. The simulation, its pacing and all GPU work live in the C++ module.
import createSalitre from './salitre.js';

const $ = (id) => document.getElementById(id);
const query = new URLSearchParams(location.search);
const canvas = $('stage');
const state = {
  scene: Number(query.get('scene') ?? 3),
  view: Number(query.get('view') ?? 0),
  quality: Number(query.get('quality') ?? 144),
};

function notice(message) {
  $('notice').textContent = message ?? '';
  $('notice').hidden = !message;
}

const handlers = {
  ready: start,
  failed: () => notice('This browser does not offer WebGPU. Try a recent version of Chrome or Edge.'),
  gpuerror: ({ message }) => console.error('[webgpu]', message),
  scene: ({ particles }) => { $('particles').textContent = particles.toLocaleString('en'); },
  stats({ fps, realtime }) {
    $('fps').textContent = Math.round(fps);
    $('realtime').textContent = `${realtime.toFixed(2)}×`;
  },
};

const salitre = await createSalitre({
  onEvent(name, data) {
    handlers[name]?.(data);
    window.dispatchEvent(new CustomEvent(`salitre:${name}`, { detail: data }));
  },
});
window.salitre = salitre;

function load() {
  salitre._salitre_load(state.scene, state.quality);
}

function resize() {
  const scale = Math.min(window.devicePixelRatio, 2);
  const width = Math.max(1, Math.round(canvas.clientWidth * scale));
  const height = Math.max(1, Math.round(canvas.clientHeight * scale));
  canvas.width = width;
  canvas.height = height;
  salitre._salitre_resize(width, height);
}

function choices(id, key, apply) {
  const buttons = [...$(id).querySelectorAll('button')];
  const select = (value) => {
    state[key] = value;
    for (const b of buttons) {
      const on = Number(b.dataset.value) === value;
      b.setAttribute('aria-checked', on);
      b.tabIndex = on ? 0 : -1;
    }
    apply(value);
  };
  buttons.forEach((b, i) => {
    b.setAttribute('role', 'radio');
    b.addEventListener('click', () => select(Number(b.dataset.value)));
    b.addEventListener('keydown', (e) => {
      const step = { ArrowRight: 1, ArrowDown: 1, ArrowLeft: -1, ArrowUp: -1 }[e.key];
      if (!step) return;
      e.preventDefault();
      const next = buttons[(i + step + buttons.length) % buttons.length];
      next.focus();
      select(Number(next.dataset.value));
    });
  });
  select(state[key]);
}

function start() {
  notice();
  resize();
  new ResizeObserver(resize).observe(canvas);

  $('quality').value = state.quality;
  $('quality').addEventListener('change', (e) => { state.quality = Number(e.target.value); load(); });
  choices('view', 'view', (v) => salitre._salitre_view(v));
  choices('scene', 'scene', load);

  $('restart').addEventListener('click', load);
  $('pause').addEventListener('click', (e) => {
    const paused = e.target.getAttribute('aria-pressed') !== 'true';
    e.target.setAttribute('aria-pressed', paused);
    salitre._salitre_pause(paused);
  });

  const push = (e) => {
    const box = canvas.getBoundingClientRect();
    if (e.type === 'pointerdown') canvas.setPointerCapture(e.pointerId);
    salitre._salitre_pointer((e.clientX - box.left) / box.width,
      1 - (e.clientY - box.top) / box.height, e.buttons > 0);
  };
  for (const type of ['pointerdown', 'pointermove', 'pointerup', 'pointercancel']) {
    canvas.addEventListener(type, push);
  }

  if (!query.has('idle')) salitre._salitre_run();
}

// `start` runs inside the module's callback, so it must find `salitre` already assigned.
salitre._salitre_boot();
