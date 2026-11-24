// Writes a recording in which the viewer walks straight up to a tree, is stopped by it and leans on it for a while,
// backs off, and does it again: for looking at the hand that goes out to the trunk (AForestWalker::BraceChance,
// set it to 1 on the live walker so it happens every time).
//   node Tools/make-brace-fixture.mjs <a recording to take the forest from> <out.jsonl>
import fs from 'node:fs';
const [, , source, out] = process.argv;
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta'), snap = lines.find((l) => l.t === 'snapshot');
const trees = new Set(snap.cells.map((c) => `${c[0]},${c[1]}`));
const isTree = (x, y) => trees.has(`${x},${y}`);
// a tree with six clear cells to its west, on its own row and the rows beside it
let pick = null;
for (const c of snap.cells) {
  const [x, y] = c; let clear = true;
  for (let d = 1; d <= 6 && clear; d++) for (const dy of [-1, 0, 1]) if (isTree(x - d, y + dy)) clear = false;
  if (clear && Math.hypot(x, y) < 9) { pick = [x, y]; break; }
}
if (!pick) { console.error('no tree with a clear approach in this forest'); process.exit(1); }
const [tx, ty] = pick, row = ty + 0.5, stop = tx - 0.001, far = tx - 5.5;
const r3 = (v) => Math.round(v * 1000) / 1000;
snap.player = { x: far, y: row, h: 0 }; snap.door = { m: 0 }; snap.over = null;
if (snap.space) { snap.space.r = snap.space.r.map(() => 40); snap.space.rEq = 40; snap.space.pressure = 0; } // thin fog
const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
let ms = 1500;
const pose = (x, blocked) => msgs.push({ t: 'player', x: r3(x), y: row, h: 0, blocked, wall: false, ms });
const marks = [];
for (let round = 0; round < 3; round++) {
  marks.push(`walks up from ${(ms / 1000).toFixed(1)} s`);
  for (let x = far; x < stop; x += 0.3) { pose(x, false); ms += 100; }
  marks.push(`against the tree from ${(ms / 1000).toFixed(1)} s`);
  for (let i = 0; i < 45; i++) { pose(stop, true); ms += 100; }
  marks.push(`backs off from ${(ms / 1000).toFixed(1)} s`);
  for (let x = stop; x > far; x -= 0.3) { pose(x, false); ms += 100; }
  for (let i = 0; i < 10; i++) { pose(far, false); ms += 100; }
}
for (let i = 0; i < 300; i++) { pose(far, false); ms += 1000; }
fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
console.log(`tree at (${tx}, ${ty}); ${marks.join('; ')}`);
