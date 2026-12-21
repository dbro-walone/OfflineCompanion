#!/usr/bin/env node
/**
 * Render every workshop skin to a transparent WebP for the homepage skin wall.
 *
 *     node scripts/homepage/render-skins.mjs [--workshop ../KuroCat-Workshop] [--chrome /usr/bin/chromium]
 *
 * Reads the official skins in homepage/pet/skins.json and every community/<slug>/ skin in the
 * KuroCat-Workshop checkout, draws each one with the real renderer (homepage/pet/renderer.js)
 * in headless Chrome, trims the transparent margin with ImageMagick and writes
 *   homepage/assets/skins/<id>.webp
 *   homepage/assets/skins/index.json   (the wall's manifest, newest first)
 * Rerun it whenever skins are added to the workshop, then rebuild the page.
 */
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import http from 'node:http';
import { spawn, execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '..', '..');
const HOME = path.join(ROOT, 'homepage');
const OUT = path.join(HOME, 'assets', 'skins');

const args = process.argv.slice(2);
const arg = (name, fallback) => {
  const i = args.indexOf(name);
  return i > -1 && args[i + 1] ? args[i + 1] : fallback;
};
const WORKSHOP = path.resolve(arg('--workshop', path.join(ROOT, '..', 'KuroCat-Workshop')));
const CHROME = arg('--chrome', ['/usr/bin/chromium', '/usr/bin/google-chrome',
  '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome'].find((p) => fs.existsSync(p)));

if (!fs.existsSync(path.join(WORKSHOP, 'community'))) {
  console.error(`KuroCat-Workshop checkout not found at ${WORKSHOP} (pass --workshop <path>)`);
  process.exit(1);
}
if (!CHROME) {
  console.error('Chrome / Chromium not found (pass --chrome <path>)');
  process.exit(1);
}

// ---------- Collect skins ----------
const OFFICIAL_ORDER = ['black', 'siamese', 'orangeWhite', 'mackerel-tabby', 'xiao-douni'];
const official = JSON.parse(fs.readFileSync(path.join(HOME, 'pet', 'skins.json'), 'utf8'))
  .sort((a, b) => OFFICIAL_ORDER.indexOf(a.id) - OFFICIAL_ORDER.indexOf(b.id))
  .map((e) => ({
    id: e.id, official: true, title: e.labelZh, titleEn: e.labelEn, author: 'KuroCat',
    eyeTheme: e.eyeTheme, skin: e.skin, createdAt: '2026-11-01'
  }));
const officialNames = new Set(official.map((s) => s.title));
// Skins the homepage deliberately leaves out (still downloadable in the workshop).
const EXCLUDE = new Set(['dazed-cat']);

const community = [];
for (const slug of fs.readdirSync(path.join(WORKSHOP, 'community')).sort()) {
  const dir = path.join(WORKSHOP, 'community', slug);
  const skinFile = path.join(dir, 'skin.kurocat');
  const metaFile = path.join(dir, 'meta.json');
  if (!fs.existsSync(skinFile) || !fs.existsSync(metaFile)) continue;
  try {
    const meta = JSON.parse(fs.readFileSync(metaFile, 'utf8'));
    const skin = JSON.parse(fs.readFileSync(skinFile, 'utf8'));
    if (officialNames.has(meta.title) || EXCLUDE.has(slug)) continue;
    community.push({
      id: slug, official: false, title: String(meta.title || slug).slice(0, 40),
      author: String(meta.author || '').slice(0, 40), tags: (meta.tags || []).slice(0, 3),
      createdAt: meta.createdAt || '', skin
    });
  } catch (err) {
    console.warn(`skip ${slug}: ${err.message}`);
  }
}
community.sort((a, b) => String(b.createdAt).localeCompare(String(a.createdAt)) || a.id.localeCompare(b.id));
const all = [...official, ...community];

// ---------- Static server: the workshop root (special-skin atlases load relative to the page) ----------
const PAGE = `<!doctype html><meta charset="utf-8"><body>
<script src="/__home/pet/spec.js"></script><script src="/__home/pet/renderer.js"></script>
<script>
const POSES = ['left', 'right', 'up', 'sleep', 'left', 'type'];
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
async function renderOne(raw, eyeTheme, poseIndex) {
  const resolved = KuroSpec.resolveSkin(raw);
  KuroRenderer.preloadDecorations(resolved.decorations);
  if (KuroRenderer.preloadSpecialAssets) KuroRenderer.preloadSpecialAssets(resolved.renderStyle);
  const c = document.createElement('canvas');
  c.width = 720; c.height = 640;
  const ctx = c.getContext('2d');
  const st = KuroRenderer.createDefaultState();
  st.time = 0.6; st.tailPhase = 0.9;
  const pose = POSES[poseIndex % POSES.length];
  const yaw = pose === 'left' ? -0.42 : pose === 'right' ? 0.42 : 0;
  const pitch = pose === 'up' ? -0.3 : pose === 'type' ? 0.24 : 0;
  st.headYaw = yaw; st.eyeGazeX = yaw; st.headTilt = yaw * 0.06; st.bodyTilt = yaw * 0.04;
  st.headPitch = pitch; st.eyeGazeY = pitch;
  if (pose === 'sleep') { st.sleepiness = 1; st.headPitch = 0.35; st.headOffsetY = 6; st.earFold = 0.32; }
  const opts = { kbTheme: 'classicMilk', eyeScale: 1.14, eyeTheme: eyeTheme || (resolved.colorpoint ? 'siameseBlue' : 'neonChartreuse') };
  for (let i = 0; i < 90; i++) {
    st.time += 1 / 60;
    if (KuroRenderer.stepPhysicsExtras) KuroRenderer.stepPhysicsExtras(st, resolved, pose === 'sleep' ? 'sleep' : 'idle', 1 / 60);
  }
  // The renderer scales itself to the canvas size; draw twice so late-loading decorations land.
  await sleep(250);
  KuroRenderer.drawScene(ctx, resolved, st, opts);
  await sleep(350);
  ctx.setTransform(1, 0, 0, 1, 0, 0);
  ctx.clearRect(0, 0, 720, 640);
  KuroRenderer.drawScene(ctx, resolved, st, opts);
  return c.toDataURL('image/png');
}
</script>`;

const MIME = { '.js': 'text/javascript', '.json': 'application/json', '.png': 'image/png', '.webp': 'image/webp', '.svg': 'image/svg+xml' };
const server = http.createServer((req, res) => {
  const url = decodeURIComponent(req.url.split('?')[0]);
  if (url === '/__render.html') {
    res.writeHead(200, { 'content-type': 'text/html; charset=utf-8' });
    return res.end(PAGE);
  }
  const base = url.startsWith('/__home/') ? HOME : WORKSHOP;
  const rel = url.startsWith('/__home/') ? url.slice('/__home/'.length) : url.slice(1);
  const file = path.resolve(base, rel);
  if (!file.startsWith(base) || !fs.existsSync(file) || fs.statSync(file).isDirectory()) {
    res.writeHead(404); return res.end();
  }
  res.writeHead(200, { 'content-type': MIME[path.extname(file)] || 'application/octet-stream' });
  fs.createReadStream(file).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PORT = server.address().port;

// ---------- Headless Chrome over the DevTools protocol (Node's built-in WebSocket) ----------
const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'kuro-render-'));
const chrome = spawn(CHROME, [
  '--headless=new', '--disable-gpu', '--no-first-run', '--no-default-browser-check',
  '--remote-debugging-port=0', `--user-data-dir=${profile}`, 'about:blank'
], { stdio: 'ignore' });

const portFile = path.join(profile, 'DevToolsActivePort');
for (let i = 0; i < 100 && !fs.existsSync(portFile); i++) await new Promise((r) => setTimeout(r, 100));
const [devPort] = fs.readFileSync(portFile, 'utf8').split('\n');
const targets = await (await fetch(`http://127.0.0.1:${devPort}/json`)).json();
const ws = new WebSocket(targets.find((t) => t.type === 'page').webSocketDebuggerUrl);
await new Promise((r, j) => { ws.onopen = r; ws.onerror = j; });
let seq = 0;
const pending = new Map();
ws.onmessage = (ev) => {
  const msg = JSON.parse(ev.data);
  if (msg.id && pending.has(msg.id)) { pending.get(msg.id)(msg); pending.delete(msg.id); }
};
const send = (method, params = {}) => new Promise((resolve) => {
  const id = ++seq;
  pending.set(id, resolve);
  ws.send(JSON.stringify({ id, method, params }));
});

await send('Page.enable');
await send('Page.navigate', { url: `http://127.0.0.1:${PORT}/__render.html` });
await new Promise((r) => setTimeout(r, 1500));

fs.mkdirSync(OUT, { recursive: true });
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'kuro-skins-'));
const manifest = [];
let poseIndex = 0;
for (const item of all) {
  const pose = item.id === 'black' ? 0 : poseIndex++;
  const expr = `renderOne(${JSON.stringify(item.skin)}, ${JSON.stringify(item.eyeTheme || null)}, ${pose})`;
  const r = await send('Runtime.evaluate', { expression: expr, awaitPromise: true, returnByValue: true });
  const dataUrl = r.result && r.result.result && r.result.result.value;
  if (!dataUrl) {
    console.warn(`render failed: ${item.id}`, JSON.stringify(r.result && r.result.exceptionDetails || r.error || '').slice(0, 300));
    continue;
  }
  const png = path.join(tmp, `${item.id}.png`);
  fs.writeFileSync(png, Buffer.from(dataUrl.split(',')[1], 'base64'));
  const webp = path.join(OUT, `${item.id}.webp`);
  execFileSync('magick', [png, '-trim', '+repage', '-resize', '480x>', '-define', 'webp:alpha-quality=90',
    '-quality', '86', webp]);
  const [w, h] = execFileSync('magick', ['identify', '-format', '%w %h', webp]).toString().split(' ').map(Number);
  const body = (item.skin.palette && item.skin.palette.body) || '#888888';
  manifest.push({
    id: item.id, title: item.title, ...(item.titleEn ? { titleEn: item.titleEn } : {}),
    author: item.author, official: item.official, ...(item.tags ? { tags: item.tags } : {}),
    body: body.slice(0, 7), w, h
  });
  process.stdout.write(item.official ? 'O' : '.');
}
process.stdout.write('\n');

// Drop images of skins that no longer exist.
const keep = new Set(manifest.map((m) => `${m.id}.webp`));
for (const f of fs.readdirSync(OUT)) if (f.endsWith('.webp') && !keep.has(f)) fs.unlinkSync(path.join(OUT, f));

fs.writeFileSync(path.join(OUT, 'index.json'), JSON.stringify({
  generatedAt: new Date().toISOString().slice(0, 10), count: manifest.length, skins: manifest
}) + '\n');
console.log(`rendered ${manifest.length} skins -> ${path.relative(ROOT, OUT)}`);

ws.close();
const exited = new Promise((r) => chrome.once('exit', r));
chrome.kill();
await exited;
server.close();
fs.rmSync(tmp, { recursive: true, force: true });
fs.rmSync(profile, { recursive: true, force: true });
