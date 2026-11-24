// Writes a recording of a walk for looking at the ground: a viewer is led from pool to pool through a wide, calm
// space (so the fog stays thin), pausing at each. Nothing in it comes from a real walk except the first forest.
//   node Tools/make-walk-fixture.mjs <a recording to take the forest from> <out.jsonl>
//   node server.js --replay <out.jsonl> --port 8792        (in forest/)
// and connect as ws://127.0.0.1:8792/ws?role=viewer
import fs from 'node:fs';

const [, , source, out] = process.argv;
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta');
const snap = lines.find((l) => l.t === 'snapshot');

// The same function as Forest::GroundHeight in ForestTypes.h. Keep the two in step.
const H = (x, y) =>
  20.0 * Math.sin(x * 0.212 + 1.3) * Math.cos(y * 0.177 - 0.4)
  + 13.0 * Math.sin((x * 0.83 + y * 0.56) * 0.39 + 2.1)
  + 10.0 * Math.sin((x * -0.47 + y * 0.88) * 0.61 - 0.7) * Math.cos((x * 0.91 + y * 0.42) * 0.33)
  + 9.0 * Math.sin(x * 1.31 + y * 0.74 + 0.5) * Math.sin(y * 1.17 - x * 0.58 + 1.9)
  + 4.0 * Math.sin(x * 2.3 - y * 1.1 + 4.0) * Math.sin(y * 2.6 + x * 0.9 + 0.3);
const WATER = -27;

// the deepest spots nearby, a few cells apart: one in each pool
const deep = [];
for (let y = -22; y <= 22; y += 0.5) for (let x = -22; x <= 22; x += 0.5) if (H(x, y) < WATER - 4) deep.push({ x, y, h: H(x, y) });
deep.sort((a, b) => a.h - b.h);
const pools = [];
for (const d of deep) if (pools.every((p) => Math.hypot(p.x - d.x, p.y - d.y) > 7)) pools.push(d);

// visit them nearest first
const stops = [];
let at = { x: 0.5, y: 0.5 };
const left = pools.slice(0, 6);
while (left.length) {
  left.sort((a, b) => Math.hypot(a.x - at.x, a.y - at.y) - Math.hypot(b.x - at.x, b.y - at.y));
  at = left.shift(); stops.push(at);
}

snap.player = { x: 0.5, y: 0.5, h: 0 };
snap.door = { m: 0 };
snap.over = null;
snap.space = { ...snap.space, cx: 0.5, cy: 0.5, r: Array(64).fill(40), rEq: 40, max: 40, pressure: 0 };

const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
const r2 = (v) => Math.round(v * 100) / 100;
let ms = 0, x = 0.5, y = 0.5, h = 0;
const say = () => msgs.push({ t: 'player', x: r2(x), y: r2(y), h: r2(h), blocked: false, wall: false, ms });
const marks = [];
for (const stop of stops) {
  // stop two cells short of the pool's middle, looking at it
  const whole = Math.hypot(stop.x - x, stop.y - y), want = Math.atan2(stop.y - y, stop.x - x);
  const tx = x + Math.cos(want) * Math.max(0, whole - 2), ty = y + Math.sin(want) * Math.max(0, whole - 2);
  for (let i = 0; i < 10; i++, ms += 100) { let d = want - h; d = Math.atan2(Math.sin(d), Math.cos(d)); h += d * 0.35; say(); }
  h = want;
  for (;;) {
    const gap = Math.hypot(tx - x, ty - y);
    if (gap < 0.01) break;
    const step = Math.min(gap, 0.3);   // 3 cells a second, ten messages a second
    x += Math.cos(want) * step; y += Math.sin(want) * step; ms += 100; say();
  }
  marks.push(`${(ms / 1000).toFixed(1)}s at (${r2(x)}, ${r2(y)}) facing a pool at (${stop.x}, ${stop.y}), ${stop.h.toFixed(0)} cm`);
  for (let i = 0; i < 30; i++, ms += 100) say();   // look at it for three seconds
  // then walk through it
  for (let i = 0; i < 14; i++) { x += Math.cos(want) * 0.3; y += Math.sin(want) * 0.3; ms += 100; say(); }
}
for (let i = 0; i < 100; i++, ms += 100) say();

fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
console.log(`${msgs.length} lines, ${(ms / 1000).toFixed(0)} s`);
for (const m of marks) console.log(m);
