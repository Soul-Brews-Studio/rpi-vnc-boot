// Switches an emulated Pi 4 on, as the page has it but with a native QEMU, and with the page's network behind its cable: cable.js.
//   node start.mjs QEMU FOLDER first         the first start of the card, which takes longest: it makes the system as large as the card, and much else
//   node start.mjs QEMU FOLDER film WxH      a later one, on a monitor of this size and with the messages of the start on it. When Linux has come to
//                                            SAVED, the whole Pi is saved, and the page goes on from there. Here it goes on, too, until all is done
// FOLDER has kernel8.img, initramfs8, tree.dtb, the words for Linux (words-first.txt, words.txt) and the card, card.img. "film" adds
//   state, saved.qcow2     the Pi and what it had written on the card until then
//   film                   the monitor until then: see film() below
//   start.txt              what came out of the serial port until then
//   reads.txt              which blocks of the card it read after that, each once
import { spawn, execFileSync } from 'node:child_process';
import { connect } from 'node:net';
import { readFileSync, writeFileSync } from 'node:fs';
import { Cable } from './cable.js';
import { command } from './command.js';

const [qemu, folder, how, size = '1280x720'] = process.argv.slice(2), [w, h] = size.split('x').map(Number);
const SAVED = 'Reached target sysinit.target', VIEWER = '] on the screen: Looking for a screen to show', LIMIT = 900;       // lines on the serial port; seconds
const start = performance.now(), passed = () => ((performance.now() - start) / 1000).toFixed(1).padStart(6);
const sleep = ms => new Promise(r => setTimeout(r, ms)), say = what => console.log(`${passed()} -- ${what}`);

const first = how === 'first', words = readFileSync(`${folder}/${first ? 'words-first' : 'words'}.txt`, 'utf8').trim();
const line = command({ w, h, card: `${folder}/run.qcow2`, linux: { kernel: `${folder}/kernel8.img`, initramfs: `${folder}/initramfs8`, tree: `${folder}/tree.dtb`, words } });
if (first) line[line.findIndex(a => a.startsWith('if=sd'))] = `if=sd,format=raw,file=${folder}/card.img,cache=unsafe`;
const pi = spawn(qemu, [...line, '-serial', 'stdio',
  '-netdev', 'stream,id=wire,server=on,addr.type=unix,addr.path=/tmp/plug', '-netdev', 'hubport,id=plug,hubid=0,netdev=wire',
  '-qmp', 'unix:/tmp/qmp,server=on,wait=off', ...first ? [] : ['-trace', 'enable=sdcard_read_block']], { stdio: ['ignore', 'pipe', 'pipe'] });
pi.on('exit', code => { say(`QEMU has ended: ${code}`); process.exit(code || (done ? 0 : 1)); });
setTimeout(() => { say(`not ready within ${LIMIT} s`); pi.kill(); }, LIMIT * 1000).unref();
let done = false;

const read = new Set();
let held = '';
pi.stderr.on('data', d => {
  const lines = (held += d).split('\n');
  held = lines.pop();
  for (const l of lines) {
    const at = /sdcard_read_block.*? 0x([0-9a-f]+)/.exec(l)?.[1];
    if (at) read.add(at); else console.log(passed(), 'qemu:', l);
  }
});

const open = async path => {
  for (;;) {
    const s = connect(path);
    if (await new Promise(r => { s.once('connect', () => r(true)); s.once('error', () => r(false)); })) return s;
    await sleep(50);
  }
};

// The cable: each frame with its length in front of it. The other computer is not there yet: that one is played by the page
const wire = await open('/tmp/plug');
const cable = new Cable({ address: '192.0.2.20', on: false }, frame => {
  const f = Buffer.alloc(4 + frame.length);
  f.writeUInt32BE(frame.length);
  f.set(frame, 4);
  return wire.write(f) || true;
});
let rest = Buffer.alloc(0);
wire.on('data', d => {
  rest = Buffer.concat([rest, d]);
  while (rest.length >= 4 && rest.length >= 4 + rest.readUInt32BE()) {
    const n = rest.readUInt32BE(), frame = new Uint8Array(rest.subarray(4, 4 + n));
    rest = rest.subarray(4 + n);
    cable.take(frame);
  }
});
setInterval(() => cable.run(), 20);

const talk = await open('/tmp/qmp'), answers = [];
let heard = '';
talk.on('data', d => {
  heard += d;
  for (let end; (end = heard.indexOf('\n')) >= 0;) {
    const m = JSON.parse(heard.slice(0, end));
    heard = heard.slice(end + 1);
    if ('return' in m || 'error' in m) answers.shift()(m);
  }
});
const ask = (execute, args) => new Promise((yes, no) => {
  answers.push(m => m.error ? no(new Error(`${execute}: ${m.error.desc}`)) : yes(m.return));
  talk.write(JSON.stringify({ execute, arguments: args }) + '\n');
});
await ask('qmp_capabilities');

// The serial port
let text = '', part = '';
const waiting = [];
const come = what => text.includes(what) ? undefined : new Promise(r => waiting.push({ what, r }));
pi.stdout.on('data', d => {
  text += d;
  const lines = (part += d).split('\n');
  part = lines.pop();
  for (const l of lines) console.log(passed(), l.replace(/\r/g, ''));
  for (const w of [...waiting]) if (text.includes(w.what)) { waiting.splice(waiting.indexOf(w), 1); w.r(); }
});

// The monitor, ten times in a second, for as long as "on" says so. Most of it is lines of text that move up, so a picture is a list of lines
// of 16 rows, and each line is there only once:
//   a line of JSON: { w, h, colours: [red, green, blue, ...], pictures: [[seconds since the Pi was switched on, the line at the top, the next ...], ...] }
//   then all lines, w * 16 bytes each: the numbers of their colours
async function film(on) {
  const ROWS = 16, colours = new Map(), lines = new Map(), pictures = [], file = '/tmp/picture';
  let last;
  while (on()) {
    const next = performance.now() + 100;
    await ask('screendump', { filename: file });               // a PPM: three lines of text, then the pixels
    const all = readFileSync(file), now = all.subarray(all.length - w * h * 3);
    if (!last || Buffer.compare(last, now)) {
      // Its chip counts microseconds
      const [low, high] = (await ask('human-monitor-command', { 'command-line': 'xp /2wx 0xfe003004' })).match(/0x[0-9a-f]{8}\b/g).map(Number);
      const picture = [(high * 2 ** 32 + low) / 1e6];
      for (let y = 0; y < h; y += ROWS) {
        const rgb = now.subarray(y * w * 3, Math.min(h, y + ROWS) * w * 3), key = rgb.toString('latin1');
        if (!lines.has(key)) {
          const line = Buffer.alloc(w * ROWS);
          for (let i = 0; i < rgb.length / 3; i++) {
            const c = rgb.readUIntBE(i * 3, 3);
            if (!colours.has(c)) colours.set(c, colours.size);
            line[i] = colours.get(c);
          }
          lines.set(key, { n: lines.size, line });
        }
        picture.push(lines.get(key).n);
      }
      pictures.push(picture);
      last = now;
    }
    await sleep(next - performance.now());
  }
  if (colours.size > 256) throw new Error(`${colours.size} colours are too many`);
  const head = { w, h, colours: [...colours.keys()].flatMap(c => [c >> 16, c >> 8 & 255, c & 255]), pictures };
  writeFileSync(`${folder}/film`, Buffer.concat([Buffer.from(JSON.stringify(head) + '\n'), ...[...lines.values()].map(l => l.line)]));
  say(`the film: ${pictures.length} pictures, ${lines.size} lines, ${colours.size} colours`);
}

if (first) {
  await come('] reboot: ');                                    // "System halted": it does that by itself, see web/build
} else {
  let on = true;
  const filmed = film(() => on);
  await come(SAVED);
  on = false;
  await filmed;
  await ask('migrate-set-parameters', { 'max-bandwidth': 8e9 });
  await ask('migrate', { uri: `file:${folder}/state` });       // not stopped before: a machine that was saved while it stood still would not go on
  for (let s; (s = await ask('query-migrate')).status !== 'completed'; await sleep(50)) if (s.status === 'failed') throw new Error(s['error-desc']);
  execFileSync('cp', ['--sparse=always', `${folder}/run.qcow2`, `${folder}/saved.qcow2`]);
  writeFileSync(`${folder}/start.txt`, text.replace(/\r/g, ''));
  read.clear();
  say('saved');
  await ask('cont');
  await come(VIEWER);
  await come('Startup finished in');
  await sleep(20000);                                          // nothing more was read in the 25 minutes after that
  writeFileSync(`${folder}/reads.txt`, [...read, ''].join('\n'));
}
say(`frames of the cable: ${JSON.stringify(cable.frames)}; ${read.size} different blocks of the card read`);
done = true;
await ask('quit').catch(() => {});
