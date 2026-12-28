// Tries the page in a Chrome without a window, as a visitor would: the film, the Pi that goes on, its desktop, the screen of the demo computer, the keys.
//   node --experimental-websocket test.mjs FOLDER URL      (web/build test does that; one to three minutes). Pictures of what it saw go to FOLDER
import { spawn } from 'node:child_process';
import { mkdirSync, mkdtempSync, rmSync, writeFileSync } from 'node:fs';

const [folder, url] = process.argv.slice(2);
mkdirSync(folder, { recursive: true });
const sleep = ms => new Promise(r => setTimeout(r, ms));
let bad = 0;
const check = (ok, what, saw = '') => { if (!ok) bad++; console.log(ok ? 'ok   ' : 'WRONG', what, saw === '' ? '' : `| ${saw}`); return ok; };

const profile = mkdtempSync(`${folder}/profile-`);
const chrome = spawn('google-chrome', ['--headless=new', `--user-data-dir=${profile}`, '--remote-debugging-port=0', '--no-first-run',
  '--disable-background-networking', '--disable-gpu', '--window-size=1200,1330', 'about:blank'], { stdio: ['ignore', 'ignore', 'pipe'] });
process.on('exit', () => chrome.kill());
const end = async code => {
  await new Promise(r => { chrome.once('exit', r); line.send(JSON.stringify({ id: ++id, method: 'Browser.close' })); });
  rmSync(profile, { recursive: true, maxRetries: 10 });        // 100 MB
  process.exit(code);
};
const address = await new Promise(yes => { let said = ''; chrome.stderr.on('data', d => { const m = (said += d).match(/ws:\/\/\S+/); if (m) yes(m[0]); }); });
const line = new WebSocket(address), waiting = new Map(), wrong = new Set(), asked = [];
await new Promise(r => { line.onopen = r; });
let id = 0, session;
const send = (method, params = {}, sessionId = session) => new Promise(r => { waiting.set(++id, r); line.send(JSON.stringify({ id, method, params, sessionId })); });
line.onmessage = e => {
  const m = JSON.parse(e.data);
  if (m.id) return waiting.get(m.id)?.(m.result ?? m.error);
  if (m.method === 'Network.requestWillBeSent') asked.push(m.params.request.url);
  if (m.method === 'Runtime.exceptionThrown') wrong.add((m.params.exceptionDetails.exception?.description ?? m.params.exceptionDetails.text).split('\n')[0]);
  if (m.method === 'Log.entryAdded' && m.params.entry.level === 'error') wrong.add(m.params.entry.text);
};
const target = (await send('Target.getTargets')).targetInfos.find(t => t.type === 'page').targetId;
session = (await send('Target.attachToTarget', { targetId: target, flatten: true })).sessionId;
for (const domain of ['Page', 'Network', 'Runtime', 'Log']) await send(`${domain}.enable`);

const ask = async expression => (await send('Runtime.evaluate', { expression, returnByValue: true, awaitPromise: true, userGesture: true })).result?.value;
const shot = async name => writeFileSync(`${folder}/${name}.png`, Buffer.from((await send('Page.captureScreenshot', { format: 'png' })).data, 'base64'));
const start = performance.now(), passed = () => `${((performance.now() - start) / 1000).toFixed(1)} s after the visitor came`;
const until = async (what, seconds) => { for (const end = performance.now() + seconds * 1000; performance.now() < end; await sleep(100)) if (await ask(what)) return true; return false; };
const need = async (ok, what, saw) => {                        // without this one the others make no sense
  if (check(ok, what, saw)) return;
  await shot('wrong');
  console.log(`${await ask('state.textContent')}\n${await ask('log.textContent')}\n${[...wrong].join('\n')}`);
  await end(1);
};
const mouse = async (type, x, y) => {                          // x and y: 0 to 1, of the monitor
  const r = JSON.parse(await ask('JSON.stringify(document.getElementById("screen").getBoundingClientRect())'));
  await send('Input.dispatchMouseEvent', { type, x: r.x + x * r.width, y: r.y + y * r.height, button: type === 'mouseMoved' ? 'none' : 'left', clickCount: 1 });
};
const click = async (x, y) => { for (const type of ['mouseMoved', 'mousePressed', 'mouseReleased']) await mouse(type, x, y); };
const type = async letters => {                                // all at once: nobody waits for the Pi between two keys
  const all = [];
  for (const c of letters) for (const type of ['keyDown', 'keyUp']) all.push(send('Input.dispatchKeyEvent', { type, code: c === ' ' ? 'Space' : 'Key' + c.toUpperCase(), key: c }));
  await Promise.all(all);
};
const press = async (...codes) => {                            // all down, then all up again
  for (const code of codes) await send('Input.dispatchKeyEvent', { type: 'rawKeyDown', code });
  for (const code of codes.reverse()) await send('Input.dispatchKeyEvent', { type: 'keyUp', code });
};
// The monitor of the Pi and the screen of the demo computer (which is larger), both as 96 x 54 points: how far apart are they, of 255
const apart = `(() => {
  const small = from => { const c = new OffscreenCanvas(96, 54).getContext('2d'); c.imageSmoothingQuality = 'high'; c.drawImage(from, 0, 0, 96, 54); return c.getImageData(0, 0, 96, 54).data; };
  const its = cable.demo.desktop.pixels({ x: 0, y: 0, w: 1280, h: 720 }), full = new OffscreenCanvas(1280, 720), d = new Uint32Array(1280 * 720);
  for (let i = 0; i < d.length; i++) d[i] = its[i] | 0xff000000;
  full.getContext('2d').putImageData(new ImageData(new Uint8ClampedArray(d.buffer), 1280, 720), 0, 0);
  const a = small(document.getElementById('screen')), b = small(full);
  let sum = 0;
  for (let i = 0; i < a.length; i++) sum += Math.abs(a[i] - b[i]);
  return sum / (a.length * 3 / 4);
})()`;
const light = `(() => { const d = document.getElementById('screen').getContext('2d').getImageData(0, 0, 960, 540).data; let n = 0; for (let i = 0; i < d.length; i += 4) n += d[i] > 100; return n; })()`;

await send('Page.navigate', { url });
await need(await until(`document.readyState === 'complete' && ${light} > 3000`, 15), 'the start is on the monitor soon, as a film', passed());
check(/^Recorded/.test(await ask('tag.textContent')) && !await ask('tag.hidden'), 'and the page says that it is one', await ask('tag.textContent + " | " + state.textContent'));
await shot('1-film');
await need(await until('measured.filmed', 60), 'the film ends', passed());
await need(await until('measured.live', 120), 'the Pi in this browser goes on', passed());
check(await ask('tag.textContent') === 'Live', 'and the page says so', await ask('state.textContent'));
await until('measured.serial', 20);                            // its picture may be there before its next line
const lines = await ask('log.textContent');
check(lines.indexOf('Linux version') < lines.indexOf('here this Pi was saved') && /here this Pi was saved.*\n.*\[ +\d+\.\d+\]/.test(lines), 'the serial port has both, and a line between them');
await shot('2-live');
await need(await until('measured.viewer', 150), 'our program is there', passed());
await shot('3-viewer');
await need(await until('measured.ready', 150), 'its desktop has found the demo computer, and has its picture', passed());
await sleep(3000);
await shot('4-desktop');
check(await ask('tag.hidden'), 'nothing of the page lies on it');
check(!await ask('measured.shown'), 'the desktop stays', await ask('state.textContent'));
let from = performance.now();
await ask('{ const d = cable.demo.desktop, real = d.pointer; window.clicks = 0; d.pointer = (buttons, x, y) => { clicks += !!buttons; real.call(d, buttons, x, y); }; }');
for (const _ of [1, 2]) await click(284 / 1280, 295 / 720);    // as many people do it
await need(await until('measured.shown', 60), 'a click on "Show it", and there is the screen of the demo computer', `${((performance.now() - from) / 1000).toFixed(1)} s`);
let least = 255;
for (const end = performance.now() + 20000; least > 4 && performance.now() < end; await sleep(200)) least = Math.min(least, await ask(apart));
check(least <= 4, 'the same picture, smaller', `${least.toFixed(1)} of 255 apart`);
await sleep(600);                                              // for the first half second nothing counts there, see src/view.c
check(await ask('clicks') === 0, 'a second click on "Show it" is not one on the demo computer', `${await ask('clicks')} came`);
await click(0.3, 0.2);
from = performance.now();
await type('a');
check(await until('cable.demo.desktop.text === "a"', 60), 'a letter gets there', `${((performance.now() - from) / 1000).toFixed(1)} s`);
from = performance.now();
await type(' cat in a browser');
check(await until('cable.demo.desktop.text === "a cat in a browser"', 60), 'and 17 more, typed at once', `${((performance.now() - from) / 1000).toFixed(1)} s`);
await sleep(3000);
check(await ask('cable.demo.desktop.text') === 'a cat in a browser', 'no key hangs', JSON.stringify(await ask('cable.demo.desktop.text')));
await shot('5-typed');
console.log(`      ${await ask('state.textContent')}`);
from = performance.now();
await press('ControlLeft', 'AltLeft', 'KeyD');
check(await until('!document.getElementById("screen").classList.contains("picture")', 60), 'Ctrl+Alt+D: the desktop is back', `${((performance.now() - from) / 1000).toFixed(1)} s`);
await type('xyz');
await sleep(8000);
check(await ask('cable.demo.desktop.text') === 'a cat in a browser', 'what is typed there stays there', JSON.stringify(await ask('cable.demo.desktop.text')));
await shot('6-desktop-again');
check(await ask('document.getElementById("off").hidden'), 'the emulator runs', await ask('JSON.stringify(measured)'));
check(!/EXT4-fs error|I\/O error|Kernel panic|segfault/.test(await ask('log.textContent')), 'the card has all that was asked for');
const others = asked.filter(u => !u.startsWith(new URL(url).origin) && !/^(data|blob):/.test(u));
check(!others.length, 'no request to another host', others.length ? others.join(' ') : `${asked.length} requests`);
check(!wrong.size, 'no mistake in the program of the page', [...wrong].join(' | '));
console.log(bad ? `${bad} WRONG` : 'all well');
await end(bad ? 1 : 0);
