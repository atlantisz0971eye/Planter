// Writes a recording for looking at the door in thick fog: the space is small and close about the viewer all the
// way (sight under three cells, the fog reddening) but for a reach of it that runs out to the door, as it would in
// play, where the server keeps the door a cell or more inside the edge. (With the door outside the space, the painted
// trees beyond the edge stand all round it and hide it: the first version of this file.) The door appears 14 cells
// ahead (its flash), the viewer walks up to it stopping at 9, 7, 5, 3.5 and 2 cells (the face through the fog, then the fog drawing back and the glow
// behind the door), then the door jumps ten cells off to the right (its flash again) and the viewer goes after it.
//   node Tools/make-veil-fixture.mjs <a recording to take the forest from> <out.jsonl> [x y]
// (x y: where to start, in cells; 0 0 by default)
//   node server.js --replay <out.jsonl> --port 8792        (in forest/)
// and connect as ws://127.0.0.1:8792/ws?role=viewer
import fs from 'node:fs';

const [, , source, out, ox = '0', oy = '0'] = process.argv;
const OX = Number(ox), OY = Number(oy);
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta');
const snap = lines.find((l) => l.t === 'snapshot');

const FIRST = { x: OX + 14.5, y: OY + 0.5 }, SECOND = { x: OX + 21.5, y: OY + 5.5 };
const near = (c, p, d) => Math.abs((c.x ?? c[0]) - p.x) <= d && Math.abs((c.y ?? c[1]) - p.y) <= d;
// The trees stay (they are what the flash shows up), but for a lane to walk in and the ground round each door.
snap.cells = snap.cells.filter((c) => {
  const x = c.x ?? c[0], y = c.y ?? c[1];
  if (x >= OX - 1 && x <= FIRST.x && y >= OY - 1 && y <= OY + 1) return false;
  return !near(c, FIRST, 2) && !near(c, SECOND, 2);
});
const RADIUS = 5.5;
let aim = FIRST; // the space reaches out toward this
const spaceAt = (x, y) => {
  const to = Math.atan2(aim.y - y, aim.x - x), far = Math.hypot(aim.x - x, aim.y - y) + 4;
  const r = Array.from({ length: 64 }, (_, i) => {
    let off = Math.abs(i / 64 * Math.PI * 2 - to) % (Math.PI * 2); if (off > Math.PI) off = Math.PI * 2 - off;
    const reach = Math.min(1, Math.max(0, (0.6 - off) / 0.2)); // all of it within 23 degrees of the door, none beyond 34
    return Math.round((RADIUS + (Math.max(RADIUS, far) - RADIUS) * reach) * 100) / 100;
  });
  return { cx: x, cy: y, r, rEq: RADIUS, min: snap.space?.min ?? 3, max: snap.space?.max ?? 40, pressure: 0.5, spread: 0 };
};
snap.player = { x: OX + 0.5, y: OY + 0.5, h: 0 };
snap.door = { m: 0 };
snap.over = null;
snap.space = { ...snap.space, ...spaceAt(OX + 0.5, OY + 0.5) };

const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
const r2 = (v) => Math.round(v * 100) / 100;
let ms = 0, x = OX + 0.5, y = OY + 0.5, h = 0, gen = 1, door = null, jumped = null;
const marks = [];
const mark = (what) => marks.push(`${(ms / 1000).toFixed(1)}s  ${what}`);
const tick = () => {
  ms += 100;
  msgs.push({ t: 'player', x: r2(x), y: r2(y), h: r2(h), blocked: false, wall: false, ms });
  if (ms % 500 === 0) {
    msgs.push({ t: 'space', gen, ...spaceAt(r2(x), r2(y)), ms });
    if (door) { msgs.push({ t: 'door', gen, x: door.x, y: door.y, m: 1, ...(jumped ? { jumpFrom: jumped } : {}), ms }); jumped = null; }
    gen++;
  }
};
const away = () => Math.hypot(door.x - x, door.y - y);
const stand = (seconds, what) => { mark(what); for (let i = 0; i < seconds * 10; i++) tick(); };
const turnTo = (th) => { const from = h; for (let i = 1; i <= 10; i++) { h = from + (th - from) * (i / 10); tick(); } };
const approach = (gap) => { while (away() > gap + 0.01) { const step = Math.min(0.3, away() - gap); x += Math.cos(h) * step; y += Math.sin(h) * step; tick(); } };

stand(3, 'no door yet: thick fog');
door = FIRST; stand(3.5, `the door arrives ${away().toFixed(0)} cells ahead: a flash in the fog at the next half second, then nothing`);
for (const gap of [9, 7, 5, 3.5, 2]) { approach(gap); stand(3, `${gap} cells from the door`); }
jumped = FIRST; door = SECOND; aim = SECOND; stand(4, `it jumps ${away().toFixed(1)} cells off, ahead and to the right: a flash there`);
turnTo(Math.atan2(door.y - y, door.x - x)); stand(2, `turned toward it, ${away().toFixed(1)} cells`);
for (const gap of [7, 4.5, 2]) { approach(gap); stand(3, `${gap} cells from it`); }

msgs.sort((a, b) => a.ms - b.ms);
fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
console.log(`${msgs.length} lines, ${(ms / 1000).toFixed(0)} s`);
for (const m of marks) console.log(m);
