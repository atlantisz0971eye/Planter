// Writes a recording for looking at the wrist device: a viewer stands in a lopsided space that slowly closes,
// with the door eight cells ahead. The kin speaks three times (once as a rescue) and changes what it is doing;
// the viewer turns once all the way round (so the aerial sweeps past the door), and the door jumps once.
//   node Tools/make-device-fixture.mjs <a recording to take the forest from> <out.jsonl>
//   node server.js --replay <out.jsonl> --port 8792        (in forest/)
// and connect as ws://127.0.0.1:8792/ws?role=viewer, with the walker's bAutoRaise set.
import fs from 'node:fs';

const [, , source, out] = process.argv;
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta');
const snap = lines.find((l) => l.t === 'snapshot');
const TAU = Math.PI * 2, r2 = (v) => Math.round(v * 100) / 100;

const spaceAt = (t) => {
  const base = 15 - 0.14 * t;
  const r = Array.from({ length: 64 }, (_, i) => r2(base + 2.6 * Math.sin((i / 64) * TAU * 2 + 0.5) + 1.2 * Math.sin((i / 64) * TAU * 5)));
  const rEq = Math.sqrt(r.reduce((s, v) => s + v * v, 0) / 64);
  return { cx: 0.5, cy: 0.5, r, rEq: r2(rEq), min: snap.space.min ?? 6, max: snap.space.max ?? 40, pressure: r2(Math.min(1, t / 40)), spread: 0 };
};

snap.cells = snap.cells.filter((c) => { const x = c.x ?? c[0], y = c.y ?? c[1]; return !(x >= -1 && x <= 10 && y >= -3 && y <= 9); });
snap.player = { x: 0.5, y: 0.5, h: 0 };
snap.door = { m: 0 };
snap.over = null;
snap.space = { ...snap.space, ...spaceAt(0) };

const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
const END = 36;
const heading = (t) => (t < 6 ? 0 : t < 22 ? ((t - 6) / 16) * TAU : 0);
const mode = (t) => (t < 5 ? 'idle' : t < 9 ? 'foraging' : t < 16 ? 'sowing' : t < 23 ? 'rescuing' : t < 30 ? 'breathing' : 'idle');
let door = { x: 8.5, y: 0.5 }, gen = 1;
for (let ms = 0; ms <= END * 1000; ms += 100) {
  const t = ms / 1000;
  msgs.push({ t: 'player', x: 0.5, y: 0.5, h: r2(heading(t)), blocked: false, wall: false, ms });
  if (ms % 500 === 0 && ms > 0) {
    let jumpFrom;
    if (ms === 27000) { jumpFrom = { ...door }; door = { x: 0.5, y: 7.5 }; }
    msgs.push({ t: 'door', gen, x: door.x, y: door.y, m: 1, ...(jumpFrom ? { jumpFrom } : {}), ms });
  }
  if (ms % 1000 === 0 && ms > 0) {
    gen++;
    msgs.push({ t: 'space', gen, ...spaceAt(t), ms });
    msgs.push({ t: 'mind', gen, P: 0.1, A: 0.3, D: 0, mood: 0, energy: 0.6, hunger: 0.3, frus: 0.1, surprise: 0, nodes: 12, winner: null, rumination: 0, urge: 0.4, queue: 1,
      mode: mode(t), known: 9, blocked: 0, near: 20, rescue: { tries: 0, freed: 0, failed: 0, pending: 0 }, pushes: 0, danger: r2(Math.min(1, t / 40)), ms });
  }
}
const say = (ms, text, extra = {}) => msgs.push({ t: 'plant', seed: { id: 9000 + ms, gen: Math.round(ms / 1000), x: 3, y: 2, who: 'ai', text, intent: 'ahead', species: 0, ...extra }, cells: [], ms });
say(4000, 'I put this where you turned. Keep to the left of it.');
say(13000, 'Stand still. I am coming through the trees.', { rescue: true, intent: 'rescue' });
say(21000, 'The wall listens when you walk in circles.');

msgs.sort((a, b) => a.ms - b.ms);
fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
console.log(`${msgs.length} lines, ${END} s. Says at 4, 13 (rescue), 21 s; turns round 6-22 s (door dead ahead at 6 and 22); door jumps to the right-hand side at 27 s.`);
