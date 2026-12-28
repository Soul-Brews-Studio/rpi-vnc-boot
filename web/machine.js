// Raspberry Pi OS starts in this page. The first part is a film: the same Pi, from its first message to the moment when it was saved (start.mjs).
// Meanwhile the browser loads QEMU and the saved Pi, and wakes it up. When the film is over, the monitor of that Pi takes its place.
// The functions _page_... are in page.c of rpi-vnc-baremetal, which this QEMU is made from.
import { come } from './come.js';
import { command } from './command.js';
import { hands } from './hands.js';
import { network } from './network.js';
import { Unpack } from './unpack.js';

const $ = id => document.getElementById(id);
const screen = $('screen'), power = $('power'), state = $('state'), log = $('log'), bar = $('bar'), tag = $('tag');
const context = screen.getContext('2d', { alpha: false });
const measured = window.measured = { pictures: 0 };            // times in ms since the start; tests read this
const w = 960, h = 540;                                        // the state is that of a Pi with this monitor
const SPEED = 4;                                               // of the film, against the Pi's own clock
let started = false;
let filmed = false;                                            // the film is over
let live = false;                                              // the picture is that of the Pi in this browser
let viewer = false;                                            // our program is there, with its desktop
let ready = false;                                             // it has the whole picture of the demo computer, and waits for a click on "Show it"
let shown = false;                                             // the screen of the demo computer is on the monitor
let arrived = () => {};                                        // see hands.js
let over = false;                                              // the emulator has stopped or could not start, and does not come back
let loaded = false, megabytes = '';

const unpacked = f => f.pipeThrough(new DecompressionStream('gzip'));
const whole = async stream => new Uint8Array(await new Response(stream).arrayBuffer());

// QEMU, and pi.gz: the size of the SD card, the card, and the state of the Pi. Both are unpacked while they come in
async function load() {
  const answers = await Promise.all(['qemu-system-aarch64.wasm.gz', 'pi.gz'].map(come));
  const sizes = answers.map(r => Number(r.headers.get('Content-Length')));
  const all = sizes.includes(0) ? 0 : sizes[0] + sizes[1];     // 0: nobody knows, a server need not say it
  let done = 0;
  const [program, pi] = answers.map(r => unpacked(r.body.pipeThrough(new TransformStream({
    transform(part, to) {
      done += part.length;
      to.enqueue(part);
      megabytes = `: ${(done / 1e6).toFixed(0)}${all ? ` of ${(all / 1e6).toFixed(0)}` : ''} MB`;
      if (all) bar.value = done / all; else bar.removeAttribute('value');
    },
  }))));
  const file = new Unpack();
  const read = async () => {
    for (const reader = pi.getReader();;) {
      const { value, done } = await reader.read();
      if (done) return file.whole;
      file.give(value);
    }
  };
  const [module, d] = await Promise.all([WebAssembly.compileStreaming(new Response(program, { headers: { 'Content-Type': 'application/wasm' } })), read()]);
  const card = 4 + new DataView(d.buffer).getUint32(0, true);
  return { program: module, card: d.slice(4, card), saved: d.subarray(card) };
}

// The film, as start.mjs has written it: a line of JSON, then lines of 16 rows, one byte for each point. What the Pi said on its serial port comes in step
async function film() {
  const [d, text] = await Promise.all([come('film.gz').then(r => whole(unpacked(r.body))), come('start.txt').then(r => whole(r.body))]);
  const read = new TextDecoder(), end = d.indexOf(10), { colours, pictures } = JSON.parse(read.decode(d.subarray(0, end)));
  const lines = d.subarray(end + 1), LINE = w * 16, image = context.createImageData(w, h), points = new Uint32Array(image.data.buffer);
  const colour = Uint32Array.from({ length: colours.length / 3 }, (_, i) => (255 << 24 | colours[3 * i + 2] << 16 | colours[3 * i + 1] << 8 | colours[3 * i]) >>> 0);
  const said = read.decode(text).trimEnd().split('\n');
  const begin = pictures[1][0] - 2, from = performance.now();  // the monitor of a Pi is black at first, for some seconds
  let next = 0, line = 0, clock = 0;
  await new Promise(done => {
    const look = () => {
      const now = begin + (performance.now() - from) / 1000 * SPEED;
      let picture;
      while (next < pictures.length && pictures[next][0] <= now) picture = pictures[next++];
      if (picture) {
        for (let at = 0, i = 1; at < points.length; at += LINE, i++) {
          const line = picture[i] * LINE;
          for (let k = Math.min(LINE, points.length - at) - 1; k >= 0; k--) points[at + k] = colour[lines[line + k]];
        }
        context.putImageData(image, 0, 0);
      }
      for (; line < said.length; line++) {
        clock = Number(/^\S*\[ *(\d+\.\d+)\]/.exec(said[line])?.[1] ?? clock);
        if (clock > now && next < pictures.length) break;
        write(said[line], true);
      }
      if (next < pictures.length) requestAnimationFrame(look); else done();
    };
    look();
  });
  filmed = true;
  write('---- here this Pi was saved, and here it goes on in your browser ----', true);
}

function write(line, own) {
  const at_end = log.scrollTop + log.clientHeight > log.scrollHeight - 20;
  const e = document.createElement(own ? 'i' : 'span');
  e.textContent = line + '\n';
  log.append(e);
  while (log.childElementCount > 700) log.firstChild.remove();
  if (at_end) log.scrollTop = log.scrollHeight;
}

async function start() {
  const clicked = performance.now(), time = name => { measured[name] ??= Math.round(performance.now() - clicked); };
  power.hidden = started = true;
  words();
  const early = [];                                            // what the Pi says while the film still runs
  const recorded = film().then(() => { time('filmed'); early.forEach(l => write(...l)); early.length = 0; });
  recorded.catch(() => {});                                    // it is asked for its trouble below
  const say = (...line) => filmed ? write(...line) : early.push(line);
  let [{ program, card, saved }, { default: qemu }] = await Promise.all([load(), import('./qemu-system-aarch64.js')]);
  time('loaded');
  loaded = true;
  const pi = await qemu({
    arguments: [...command({ w, h, card: '/card' }), '-serial', 'file:/dev/stdout', '-incoming', 'file:/state'],
    instantiateWasm: (imports, take) => { WebAssembly.instantiate(program, imports).then(it => take(it, program)); return {}; },
    print: line => {
      time('serial');
      if (line.includes('] on the screen: ')) { time('viewer'); viewer = true; }
      if (line.includes('] the picture of ')) { time('ready'); ready = true; }
      if (line.includes('PICTURE on the screen')) { time('shown'); arrived(); shown = true; }
      if (line.includes('back to the desktop')) shown = false;
      if (line.includes(' ended after ')) ready = shown = false;
      say(line.replace(/\r/g, ''));
    },
    printErr: line => {                                        // our end of the cable gets its plug right after this warning
      if (line.includes('hub 0 is not connected')) return;
      say('emulator: ' + line, true);
      if (line.startsWith('worker sent an error')) stopped();  // one of its threads has crashed
    },
    onAbort: stopped,
    preRun: [m => { m.FS.writeFile('/card', card, { canOwn: true }); m.FS.writeFile('/state', saved, { canOwn: true }); }],
  });
  saved = null;
  time('emulator');
  window.pi = pi;
  if (over) return;
  window.cable = network(pi, () => over);
  arrived = hands(pi, screen, () => over, () => live && viewer, 20);           // until then nothing on the monitor wants them
  let ticks = 0, silent = 0;
  setInterval(() => {                                          // QEMU can also end by itself, as with a command line that it does not like
    const now = pi._page_ticks();
    silent = now === ticks ? silent + 1 : 0;
    measured.silent = Math.max(measured.silent ?? 0, silent);
    ticks = now;
    if (silent >= 30) stopped();                               // not by the clock: a computer that slept has not lost its Pi
  }, 1000);
  await recorded;
  picture(pi, time);
}

function stopped() {
  if (over) return;
  over = true;
  $('off').textContent = 'The emulator has stopped';
  $('off').hidden = false;
  $('typing').hidden = bar.hidden = tag.hidden = true;
  state.textContent = 'The emulator has stopped. If it said why, that is below, at the serial port.';
  power.textContent = 'Load the page again';
  power.hidden = false;
}

function picture(pi, time) {
  const recent = [];
  let image;
  const look = () => {
    if (over) return;
    requestAnimationFrame(look);
    const news = pi._page_look();
    if (news < 1 || news === 1 && !live) return;               // 1 is a black picture: right at the beginning it has none of its own yet
    const width = pi._page_width(), height = pi._page_height(), at = Number(pi._page_picture());
    if (image?.width !== width || image.height !== height) {
      screen.width = width;
      screen.height = height;
      image = context.createImageData(width, height);
    }
    image.data.set(pi.HEAPU8.subarray(at, at + width * height * 4));     // a canvas does not take memory that is shared with other threads
    context.putImageData(image, 0, 0);
    if (!live) {
      live = true;
      time('live');
      pi.FS.unlink('/state');                                  // it is in the memory of the Pi now
      words();
    }
    measured.pictures++;
    recent.push(performance.now());
  };
  look();
  setInterval(() => {
    while (recent.length && recent[0] < performance.now() - 5000) recent.shift();
    measured.rate = recent.length / 5;
  }, 1000);
}

// What the page says below the monitor, and on it
let most = 0;
function words() {
  if (over) return;
  const left = window.cable?.waiting ?? 0;
  most = live && viewer && !shown && !ready && left ? Math.max(most, left) : 0;
  tag.className = live ? 'live' : '';
  tag.textContent = live ? 'Live' : `Recorded, ${SPEED} times as fast`;
  tag.hidden = viewer && live;                                 // it would lie on the desktop
  screen.classList.toggle('picture', live && shown);
  if (live) bar.value = most ? 1 - left / most : 0;
  bar.hidden = live ? most < 1e5 : loaded;                     // less than that is only the greeting
  state.textContent = !live ? (loaded ? 'Your browser wakes the saved Pi up' : `Your browser loads a whole Raspberry Pi${megabytes}`)
      + (filmed ? ', and it goes on from here.' : '. Until then you see a film of its first 43 seconds.')
    : shown ? `The screen of the demo computer. Click it and type; Ctrl+Alt+D goes back to the desktop. New pictures: ${(measured.rate ?? 0).toFixed(1)} each second.`
    : !bar.hidden ? `The first picture of the demo computer: ${((most - left) / 1e3).toFixed(0)} of ${(most / 1e3).toFixed(0)} kB have reached the Pi.`
    : ready ? 'The desktop. Click the icons, drag the windows. "Show it" opens the screen of the demo computer. The Pi follows your hand a little late.'
    : viewer ? 'Raspberry Pi OS is there, with its desktop. It looks for other computers on its network.'
    : 'Now Raspberry Pi OS starts in your browser, for real and slower.';
  if (viewer && live && power.hidden) {
    power.textContent = 'Start it again';
    power.hidden = false;
  }
}

const go = () => {
  setInterval(words, 500);
  start().catch(e => {
    over = bar.hidden = tag.hidden = true;
    $('off').textContent = 'The Pi is off';
    $('off').hidden = false;
    state.textContent = `This did not work: ${e.message ?? e}`;
    power.textContent = 'Load the page again';
    power.hidden = false;
    console.error(e);
  });
};
power.addEventListener('click', () => started ? location.reload() : go());

async function threads() {                                      // a browser gives them only to a page with two headers from its server
  if (crossOriginIsolated) return delete sessionStorage.headers;
  if (!navigator.serviceWorker || sessionStorage.headers) return false;
  sessionStorage.headers = 'asked for';                        // once, not for ever
  await navigator.serviceWorker.register('headers.js');        // its server does not send them: from the next load on, this adds them
  await navigator.serviceWorker.ready;
  location.reload();
  return new Promise(() => {});
}

if (!await threads().catch(() => false)) {
  state.textContent = 'The browser gives this page no threads. Open it over https, or with serve.py on the computer it lies on. If it is open that way already, its server has to send the headers Cross-Origin-Opener-Policy and Cross-Origin-Embedder-Policy itself.';
} else if (!matchMedia('(pointer: coarse)').matches) {
  go();
} else {                                                       // a phone or a tablet: it may be too small, and pay for each MB
  state.textContent = 'This loads about 40 MB and needs up to 1.5 GB of address space: better on a computer than on a phone.';
  power.hidden = false;
}
