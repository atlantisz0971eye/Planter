// Writes a recording that shows the door doing everything it can do, in front of a viewer who stands still:
// glimpses (low m), standing there, a lure walk, two jumps. Replay it with
//   node server.js --replay <out> --port 8792
// and connect as ws://127.0.0.1:8792/ws?role=viewer
import fs from 'node:fs';

const [, , source, out] = process.argv;
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta');
const snap = lines.find((l) => l.t === 'snapshot');

// a clearing in front of the viewer, so the door is not behind a trunk
const before = snap.cells.length;
snap.cells = snap.cells.filter((c) => { const x = c.x ?? c[0], y = c.y ?? c[1]; return !(x >= -1 && x <= 9 && y >= -4 && y <= 5); });
snap.player = { x: 0.5, y: 0.5, h: 0 };
snap.door = { m: 0 };
snap.over = null;

const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
const END = 150000;
for (let ms = 0; ms <= END; ms += 500) msgs.push({ t: 'player', x: 0.5, y: 0.5, h: 0, blocked: false, wall: false, ms });

const r2 = (v) => Math.round(v * 100) / 100;
let x = 5.5, y = 0.5, gen = 1;
const door = (ms, m, jumpFrom) => msgs.push({ t: 'door', gen: gen++, x: r2(x), y: r2(y), m: r2(m), ...(jumpFrom ? { jumpFrom } : {}), ms });

let ms = 2000;
for (let m = 0.03; m < 0.34; m += 0.02, ms += 500) door(ms, m);              // glimpses, about 8 s
for (let m = 0.36; m <= 0.8; m += 0.04, ms += 500) door(ms, m);              // it stands there
for (let i = 0; i < 8; i++, ms += 500) { y += 0.45; door(ms, 0.85); }        // lured off to one side
for (let i = 0; i < 6; i++, ms += 500) door(ms, 0.9);
for (let i = 0; i < 8; i++, ms += 500) { y -= 0.45; door(ms, 0.9); }         // and back
for (let i = 0; i < 6; i++, ms += 500) door(ms, 0.95);
let from = { x: r2(x), y: r2(y) }; x = 4.0; y = -2.2; door(ms, 0.95, from); ms += 500;   // a jump
for (let i = 0; i < 16; i++, ms += 500) door(ms, 1);
from = { x: r2(x), y: r2(y) }; x = 3.2; y = 0.7; door(ms, 1, from); ms += 500;           // a jump, close
for (; ms <= END; ms += 500) door(ms, 1);

msgs.sort((a, b) => a.ms - b.ms);
fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
const marks = msgs.filter((m) => m.t === 'door' && (m.jumpFrom || m.m === 0.36 || m.m === 0.85)).map((m) => `${m.ms}:${m.jumpFrom ? 'jump' : m.m}`);
console.log(`cells ${before} -> ${snap.cells.length}; ${msgs.length} lines; marks ${[...new Set(marks)].slice(0, 12).join(' ')}`);
console.log('cell sample', JSON.stringify(snap.cells[0]));
