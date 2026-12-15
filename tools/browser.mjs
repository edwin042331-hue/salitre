// Opens the built demo in a real browser and exposes the module's events as promises.
import { existsSync } from 'node:fs';
import puppeteer from 'puppeteer-core';
import { serve } from './serve.mjs';

const candidates = [
  process.env.CHROME_PATH,
  'C:/Program Files/Google/Chrome/Application/chrome.exe',
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome',
  '/usr/bin/google-chrome',
  '/usr/bin/chromium',
];

export async function open({ query = 'idle', viewport = { width: 1280, height: 960 } } = {}) {
  const executablePath = candidates.find((p) => p && existsSync(p));
  if (!executablePath) throw new Error('Chrome not found. Set CHROME_PATH.');
  const software = process.env.WEBGPU_ADAPTER === 'swiftshader';
  const server = await serve('dist');
  const browser = await puppeteer.launch({
    executablePath,
    headless: true,
    protocolTimeout: 600_000,
    args: [
      '--enable-unsafe-webgpu',
      // Lifts the 100 microsecond quantisation of timestamp queries.
      '--enable-webgpu-developer-features',
      ...(software ? ['--use-webgpu-adapter=swiftshader', '--enable-features=Vulkan', '--no-sandbox'] : []),
    ],
  });
  const page = await browser.newPage();
  await page.setViewport(viewport);
  const errors = [];
  page.on('console', (m) => m.type() === 'error' && errors.push(m.text()));
  page.on('pageerror', (e) => errors.push(String(e)));
  await page.evaluateOnNewDocument(() => {
    window.nextEvent = (name) => new Promise((resolve) => {
      window.addEventListener(`salitre:${name}`, (e) => resolve(e.detail), { once: true });
    });
    window.booted = Promise.race([
      window.nextEvent('ready').then((info) => ({ ...info, ok: true })),
      window.nextEvent('failed').then((e) => ({ ok: false, ...e })),
    ]);
  });
  const close = async () => { await browser.close(); server.close(); };
  await page.goto(`http://127.0.0.1:${server.address().port}/?${query}`);
  const info = await Promise.race([
    page.evaluate(() => window.booted),
    new Promise((resolve) => { setTimeout(resolve, 60_000, { ok: false, message: 'timed out while booting' }); }),
  ]);
  if (!info.ok) {
    await close();
    throw new Error([info.message, ...errors].join('\n'));
  }
  return {
    page, errors, info, close,
    call: (name, event, ...args) => page.evaluate((n, e, a) => {
      const result = window.nextEvent(e);
      window.salitre[`_salitre_${n}`](...a);
      return result;
    }, name, event, args),
  };
}
