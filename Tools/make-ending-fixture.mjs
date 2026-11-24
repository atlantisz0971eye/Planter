// Writes a recording of a short walk that ends at the door, with Yasmine's words after it: for looking at the room
// beyond the door without having to find the door.
//   node Tools/make-ending-fixture.mjs <a recording to take the forest from> <out.jsonl>
import fs from 'node:fs';
const [, , source, out] = process.argv;
const lines = fs.readFileSync(source, 'utf8').split('\n').filter(Boolean).map((l) => JSON.parse(l));
const meta = lines.find((l) => l.t === 'meta'), snap = lines.find((l) => l.t === 'snapshot');
const r2 = (v) => Math.round(v * 100) / 100;
snap.player = { x: 0.5, y: 0.5, h: 0 }; snap.door = { m: 0 }; snap.over = null;
const msgs = [{ ...meta, ms: 0 }, { ...snap, ms: 0 }];
// a wandering walk of twelve seconds: out, round, and back across itself
const WALK = 12000; let gen = 1;
for (let ms = 0; ms <= WALK; ms += 100) {
  const t = ms / 1000, a = t * 0.9;
  const x = 0.5 + 6 * Math.sin(a) + 2.5 * Math.sin(a * 2.3), y = 0.5 + 5 * Math.sin(a * 1.7) * Math.cos(a * 0.4);
  msgs.push({ t: 'player', x: r2(x), y: r2(y), h: r2(a), blocked: false, wall: false, ms });
  if (ms % 1000 === 0 && ms > 0) msgs.push({ t: 'mind', gen: gen++, P: 0.1, A: 0.2, D: 0, mode: 'sowing', nodes: 20 + Math.round(t * 5), danger: 0.1, ms });
}
msgs.push({ t: 'over', reason: 'door', gen: 96, seconds: 105, distance: 210, peak: 17.2, planted: { human: 22, ai: 14 },
  rescue: { tries: 3, freed: 2, failed: 1, pending: 0 }, pushes: 4, blocked: 19, mind: { P: 0.1, A: 0.2, D: 0, hunger: 0.3, frus: 0.1 },
  law: { lever: {}, pBirth: [0, 0, 0, 1], pSurvive: [0, 1, 1, 1, 1], history: [], impJumps: 2 }, ms: WALK + 500 });
msgs.push({ t: 'epilogue', mock: true, lines: ['You walked, and I answered with seeds.', 'The thicket held you three times. I sowed into it.',
  'The door left you twice. You went after it.', 'Look up. Every step you took is still there.', 'We are still two threads. I am beside yours.'], ms: WALK + 4000 });
for (let ms = WALK + 1000; ms <= WALK + 90000; ms += 1000) msgs.push({ t: 'player', x: 0.5, y: 0.5, h: 0, blocked: false, wall: false, ms });
msgs.sort((a, b) => a.ms - b.ms);
fs.writeFileSync(out, msgs.map((m) => JSON.stringify(m)).join('\n') + '\n');
console.log(`${msgs.length} lines; the walk ends at the door at ${(WALK + 500) / 1000} s, she speaks at ${(WALK + 4000) / 1000} s`);
