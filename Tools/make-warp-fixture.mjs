// Writes a recording for looking at how the door is felt: it stands still, fully appeared, 18 cells ahead in a
// wide calm space (thin fog), and the viewer walks up to it, stops two cells short, then turns away from it
// (side on, back to it) and turns back.
//   node Tools/make-warp-fixture.mjs <a recording to take the forest from> <out.jsonl>
//   node server.js --replay <out.jsonl> --port 8792        (in forest/)
// and connect as ws://127.0.0.1:8792/ws?role=viewer
import fs from 'node:fs';

const [, , source, out] = process.argv;
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta');
const snap = lines.find((l) => l.t === 'snapshot');

const DOOR = { x: 18.5, y: 0.5 };
snap.cells = snap.cells.filter((c) => { const x = c.x ?? c[0], y = c.y ?? c[1]; return !(x >= -1 && x <= 21 && y >= -3 && y <= 3); });
snap.player = { x: 0.5, y: 0.5, h: 0 };
snap.door = { m: 0 };
snap.over = null;
snap.space = { ...snap.space, cx: 0.5, cy: 0.5, r: Array(64).fill(40), rEq: 40, max: 40, pressure: 0 };

const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
const r2 = (v) => Math.round(v * 100) / 100;
let ms = 0, x = 0.5, y = 0.5, h = 0;
const marks = [];
const say = () => msgs.push({ t: 'player', x: r2(x), y: r2(y), h: r2(h), blocked: false, wall: false, ms });
const mark = (what) => marks.push(`${(ms / 1000).toFixed(1)}s  ${what}`);
const stand = (seconds, what) => { mark(what); for (let i = 0; i < seconds * 10; i++, ms += 100) say(); };
const walkTo = (tx) => { while (x < tx - 0.01) { x = Math.min(tx, x + 0.3); ms += 100; say(); } };
const turnTo = (th) => { const from = h; for (let i = 1; i <= 15; i++) { h = from + (th - from) * (i / 15); ms += 100; say(); } };

stand(3, `${(DOOR.x - x).toFixed(0)} cells away: nothing should be felt`);
for (const gap of [14, 10, 7, 4, 2]) { walkTo(DOOR.x - gap); stand(2.5, `${gap} cells away, facing it`); }
turnTo(Math.PI / 2); stand(2.5, '2 cells away, it is 90 degrees to the left: out of view');
turnTo(Math.PI); stand(2.5, '2 cells away, it is behind');
turnTo(Math.PI * 2); h = 0; stand(3, '2 cells away, facing it again');

let gen = 1;
for (let t = 500; t <= ms; t += 500) msgs.push({ t: 'door', gen: gen++, x: DOOR.x, y: DOOR.y, m: 1, ms: t });
msgs.sort((a, b) => a.ms - b.ms);
fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
console.log(`${msgs.length} lines, ${(ms / 1000).toFixed(0)} s`);
for (const m of marks) console.log(m);
