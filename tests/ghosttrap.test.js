'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

function simulation(storage) {
  const cues = [];
  const clips = [];
  const scope = vm.createContext({
    localStorage: storage, atob, btoa,
    GhostSound: {
      cue: name => cues.push(name),
      playClip: (seconds, mode) => clips.push([seconds, mode]),
      playEvent: event => clips.push(event.at),
      stop() {},
    },
  });
  scope.window = scope;
  for (const name of ['icons', 'motion', 'readings', 'views', 'camera-log', 'capture', 'session']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
  }
  const session = scope.Ghost.createSession();
  function advance(ms) {
    session.tick(ms);
    return session.changes();
  }
  function press(name, value) {
    session.action(name, value);
    return advance(0);
  }
  return { s: session.s, press, advance, cues, clips, tools: scope.Ghost.tools, api: scope.Ghost, capture: session.capture };
}

test('Manual tuning stops the sweep. Sensor spikes do not add words.', () => {
  const { s, press, advance, cues } = simulation();
  press('tool', 'pke');
  press('tuner');
  press('up');
  assert.equal(s.freq, 103.8);
  press('sweep');
  advance(525);
  assert.equal(s.word, 'Listen');
  assert.equal(s.words[0].freq, s.freq);
  press('down');
  assert.equal(s.sweep, false);
  press('spike');
  assert.equal(s.rank, 5);
  advance(525);
  assert.equal(s.words.length, 1);
  assert.equal(s.word, 'Listen');
  press('zero');
  assert.equal(s.rank, 1);
  assert.deepEqual(cues, []);
});

test('Ice Cut shows both credits for the same three-second boot in both orientations.', () => {
  const { api, s } = simulation();
  const scope = vm.createContext({ Ghost: api, Path2D: class {} });
  scope.window = scope;
  for (const name of ['ice-cut', 'loss']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
  }
  const gradient = () => ({ addColorStop() {} });
  const layers = [];
  const letters = new Set();
  const credits = [];
  const ctx = {
    globalAlpha: 1,
    save() { layers.push(this.globalAlpha); },
    restore() { this.globalAlpha = layers.pop(); },
    createLinearGradient: gradient, createRadialGradient: gradient,
    translate() {}, transform() {}, scale() {}, fillRect() {}, setLineDash() {},
    beginPath() {}, rect() {}, clip() {}, stroke() {},
    fill(path) { if (this.globalAlpha) letters.add(path); },
    fillText(text, x, y) { if (this.globalAlpha) credits.push([text, x, y]); },
  };
  const canvas = { getContext: () => ctx };
  function draw(ms, reduced) {
    credits.length = 0;
    letters.clear();
    const active = api.boot.draw(canvas, s, ms, reduced);
    assert.equal(layers.length, 0);
    return active;
  }
  assert.equal(api.boot.timeScale, 3000 / 5600);
  for (const portrait of [false, true]) {
    s.portrait = portrait;
    const complete = [
      ['Official DON-tech', portrait ? 360 : 640, portrait ? 340 : 180],
      ['Property of Donald Lloyd Massey III', portrait ? 360 : 640, portrait ? 925 : 521],
    ];
    assert.equal(draw(0, false), true);
    assert.equal(letters.size, 0);
    assert.deepEqual(credits, []);
    assert.equal(canvas.width, portrait ? 720 : 1280);
    assert.equal(canvas.height, portrait ? 1280 : 720);
    assert.equal(draw(1000, false), true);
    assert.ok(letters.size > 0 && letters.size < 8);
    assert.equal(draw(0, true), true);
    assert.deepEqual(credits, complete);
    assert.equal(letters.size, 8); // The title uses T twice.
    for (const reduced of [false, true]) {
      assert.equal(draw(2999, reduced), true);
      assert.deepEqual(credits, complete);
      assert.equal(letters.size, 8);
      assert.equal(draw(3000, reduced), false);
    }
    scope.GhostBootArt.iceCut(ctx, 3000, portrait, true);
    assert.equal(letters.size, 0);
    assert.deepEqual(credits, []);
  }
});

test('EVP playback uses the last clip. The recorder suppresses interface sounds.', () => {
  const { s, press, advance, cues, clips } = simulation();
  press('tool', 'evp');
  s.sound = true;
  press('record');
  advance(1500);
  press('night');
  press('record');
  assert.deepEqual(cues, []);
  assert.equal(s.clip, 1.5);
  press('play', 'half');
  advance(1500);
  assert.equal(s.progress, .5);
  advance(1500);
  assert.equal(s.mode, 'idle');
  press('record');
  advance(5000);
  assert.equal(s.wavs, 2);
  assert.equal(s.mode, 'idle');
  press('play', 'normal');
  press('play', 'reverse');
  assert.deepEqual(clips, [[1.5, 'half'], [5, 'normal'], [5, 'reverse']]);
  press('tool', 'music');
  assert.equal(s.mode, 'idle');
});

test('Music Box waits three seconds and saves one photo per trigger.', () => {
  const { s, press, advance } = simulation();
  press('tool', 'music');
  press('threshold', '110');
  press('arm');
  advance(2999);
  assert.equal(s.armed, false);
  advance(1);
  assert.equal(s.armed, true);
  press('step');
  assert.equal(s.photos[0].source, 'Music Box');
  assert.equal(s.events, 1);
  advance(3600);
  assert.equal(s.musicState, 'Armed');
  assert.equal(s.events, 1);
  press('peak');
  assert.equal(s.events, 0);
  press('tool', 'camera');
  assert.equal(s.armed, false);
});

test('Trap Cam keeps the last four photos and the thermal capture time.', () => {
  const { s, press, advance } = simulation();
  press('tool', 'camera');
  press('filter', '3');
  press('motion');
  advance(650);
  press('move');
  advance(1700);
  assert.equal(s.photos[0].filter, 3);
  assert.equal(s.photos[0].moving, true);
  const frame = s.photos[0].frame;
  advance(600);
  assert.equal(s.photos[0].frame, frame);
  for (const filter of ['0', '1', '2', '3', '4']) {
    press('filter', filter);
    press('snap');
  }
  assert.deepEqual(Array.from(s.photos, photo => photo.filter), [4, 3, 2, 1]);
  press('photo', '2');
  assert.equal(s.panel, 'evidence');
  assert.equal(s.photo, 2);
});

test('An antenna change clears the radio baseline. A rescan updates the counts.', () => {
  const { s, press, advance } = simulation();
  press('tool', 'rf');
  assert.equal(s.rfTab, 'traces');
  press('baseline');
  assert.equal(s.rfState, 'Locked');
  assert.equal(s.baseline, true);
  press('spike');
  assert.equal(s.rfState, 'RF change');
  assert.ok(Number(s.bleChange) > 0);
  press('antenna');
  assert.equal(s.baseline, false);
  const count = s.wifi;
  press('rescan');
  assert.equal(s.rfState, 'Scanning');
  advance(1600);
  assert.notEqual(s.wifi, count);
});

test('RF & Drain tabs switch Traces, Wi-Fi, and BLE views with locked deltas and NEW badges.', () => {
  const { s, press, advance, api } = simulation();
  const root = {
    className: '', dataset: {}, innerHTML: '',
    style: { setProperty() {} }, classList: { toggle() {} },
    querySelector: () => null, querySelectorAll: () => [],
  };
  press('tool', 'rf');
  api.render(root, s);
  assert.match(root.innerHTML, /data-plot="rf"/);
  assert.match(root.innerHTML, /data-plot="ble"/);
  assert.match(root.innerHTML, /data-act="rfTab" data-value="wifi"/);
  assert.match(root.innerHTML, /data-act="rfTab" data-value="ble"/);

  press('baseline');
  assert.equal(s.baseline, true);
  press('rfTab', 'wifi');
  s.wifiList = [{ id: 'w9', ssid: '<Hidden Network>', ch: 6, auth: 'WPA2', rssi: -62, delta: -4, isNew: false }, ...s.wifiList.slice(1)];
  api.render(root, s);
  assert.match(root.innerHTML, /data-rf-list="wifi"/);
  assert.match(root.innerHTML, /&lt;Hidden Network&gt;/);
  assert.doesNotMatch(root.innerHTML, /<strong><Hidden Network><\/strong>/);
  assert.match(root.innerHTML, /Ch \d+/);
  assert.match(root.innerHTML, /dBm/);
  assert.match(root.innerHTML, /rf-badge/);

  press('rfTab', 'ble');
  api.render(root, s);
  assert.match(root.innerHTML, /data-rf-list="ble"/);
  assert.match(root.innerHTML, /Apple 3F:1A/);
  assert.match(root.innerHTML, /~\d/);

  // Rescanning after baseline lock brings in new devices marked NEW; Reset baseline clears them.
  press('rescan');
  advance(1600);
  assert.ok(s.wifiList.some(ap => ap.isNew) || s.bleList.some(d => d.isNew));
  press('baseline');
  assert.equal(s.baseline, false);
  assert.equal(s.wifiNew, 0);
  assert.equal(s.bleNew, 0);
});

test('Port A shares the thermal overlay and keeps the tripwire active across tools.', () => {
  const { s, press } = simulation();
  press('tool', 'port');
  press('sim');
  press('tare');
  assert.equal(s.emfX, 0);
  press('module', '1');
  press('thermalCam');
  assert.equal(s.tool, 'camera');
  assert.equal(s.filter, 3);
  press('tool', 'port');
  press('module', '2');
  press('wire');
  press('tool', 'pke');
  press('spike');
  assert.equal(s.breaches, 1);
  assert.equal(s.photos[0].source, 'Tripwire');
  press('tool', 'port');
  press('sim');
  assert.equal(s.wire, false);
  assert.equal(s.overlay, false);
  assert.equal(s.filter, 0);
});

function store() {
  const data = new Map();
  return {
    get length() { return data.size; },
    key: n => [...data.keys()][n],
    getItem: k => data.get(k) || null,
    setItem: (k,v) => data.set(k,v),
    removeItem: k => data.delete(k),
  };
}

test('Home opens in Trace View with no files or findings. Hold freezes the meter.', () => {
  const { s, press, advance } = simulation();
  assert.equal(s.tool, 'home');
  assert.equal(s.design, 3);
  assert.equal(s.duration, 0);
  assert.equal(s.records.length + s.photos.length + s.words.length + s.clip, 0);
  press('tool', 'pke');
  press('hold');
  const frozen = JSON.stringify(s.trace);
  advance(900);
  assert.equal(JSON.stringify(s.trace), frozen);
  press('hold');
  advance(300);
  assert.notEqual(JSON.stringify(s.trace), frozen);
  assert.equal(s.trace.length, 201);
  press('spike');
  assert.equal(s.trace.at(-1)[0], s.pke);
  assert.equal(s.pke, 100);
});

test('Capture switches start on and survive a reload. The camera and timer stay off.', () => {
  const storage = store();
  const settings = s => [s.saveAudio, s.saveFrames, s.saveMotion, s.dim];
  const first = simulation(storage);
  assert.deepEqual(settings(first.s), [true, true, true, true]);
  first.press('setup');
  first.press('audio');
  first.press('frames');
  first.press('dim');
  first.press('home');
  first.press('local', 'on');
  first.press('setup');
  first.press('motionFrames');
  first.press('timer');
  first.press('duration', '900');
  first.press('setTime');
  assert.equal(first.s.duration, 900);
  assert.equal(storage.length, 4);
  for (let i = 0; i < storage.length; i++) assert.equal(storage.getItem(storage.key(i)), 'false');

  const next = simulation(storage);
  assert.deepEqual(settings(next.s), [false, false, false, false]);
  assert.equal(next.s.webcam, false);
  assert.equal(next.s.duration, 0);
  assert.equal(next.s.records.length, 0);
  next.press('setup');
  next.press('start');
  next.press('spike');
  next.advance(1000);
  next.advance(31000);
  assert.equal(next.s.asleep, false);
  next.press('finish');
  assert.equal(next.s.run.events[0].clip || next.s.run.events[0].frame, false);
  next.press('setup');
  next.press('frames');
  next.press('demo');
  assert.equal(next.s.run.frames, true);
  assert.equal(next.s.run.audio, false);
  assert.deepEqual(settings(next.s), [false, true, false, false]);
  next.press('remove');
  next.press('confirm');
  const last = simulation(storage);
  assert.deepEqual(settings(last.s), [false, true, false, false]);
  assert.equal(last.s.records.length, 1);
  assert.equal(last.s.run.frames, false);
});

test('Camera logs exclude simulated media and preserve the simulation switches.', () => {
  const storage = store();
  const { s, press } = simulation(storage);
  press('local', 'on');
  press('setup');
  press('motionFrames');
  press('start');
  assert.equal(s.run.camera, true);
  assert.equal(s.run.audio || s.run.frames, false);
  press('finish');
  assert.equal(s.webcam, false);
  assert.equal(s.saveAudio && s.saveFrames, true);
  assert.equal(simulation(storage).s.saveMotion, false);
  press('local', 'on');
  press('setup');
  press('motionFrames');
  const fresh = simulation(storage);
  assert.equal(fresh.s.webcam, false);
  assert.equal(fresh.s.saveMotion, true);
});

test('A damaged option affects only that switch. Failed saves leave the tab usable.', () => {
  const storage = store();
  const first = simulation(storage);
  first.press('setup');
  first.press('audio');
  first.press('dim');
  storage.setItem(storage.key(0), 'invalid');
  const next = simulation(storage);
  assert.equal(next.s.saveAudio, true);
  assert.equal(next.s.dim, false);
  storage.setItem = () => { throw Error('Full'); };
  next.press('setup');
  assert.match(next.press('frames').notice, /could not save the option/);
  next.press('start');
  assert.equal(next.s.run.frames, false);
  next.press('finish');
  assert.equal(next.s.saveFrames, false);
  assert.equal(simulation(storage).s.saveFrames, true);
});

test('The timer accepts preset and custom times. Cancel keeps the previous setting.', () => {
  const { s, press, advance } = simulation(store());
  press('timer');
  press('duration', '900');
  press('adjust', '3600');
  press('adjust', '60');
  press('setTime');
  assert.equal(s.duration, 4560);
  assert.equal(s.captureView, '');
  press('setup');
  press('timer');
  for (let i=0;i<24;i++) press('adjust','3600');
  assert.equal(s.draft, 86400);
  press('cancelTime');
  assert.equal(s.captureView, 'setup');
  assert.equal(s.duration, 4560);
  press('timer');
  press('duration','900');
  press('adjust','-3600');
  assert.equal(s.draft, 60);
  press('setTime');
  press('start');
  for(let i=0;i<59;i++) advance(1000);
  assert.equal(s.asleep,true);
  press('wake');
  assert.equal(s.captureView,'live');
  advance(1000);
  assert.equal(s.captureView,'results');
  assert.equal(s.run.elapsed,60);
  assert.equal(s.run.status,'complete');
  assert.equal(s.run.events.length,0);
});

test('An open-ended capture continues across an eight-hour boundary. It records gaps honestly.', () => {
  const storage=store();
  const { s, press, advance, api } = simulation(storage);
  press('start');
  advance(28800000);
  assert.equal(s.captureView,'live');
  assert.equal(s.records.length,2);
  assert.equal(s.records[1].rows.length,28800);
  assert.equal(s.records[1].rows[1],null);
  assert.equal(s.records[1].events.length,0);
  assert.equal(s.run.start, s.records[1].start + 28800000);
  assert.equal(s.run.part,2);
  advance(1000);
  assert.equal(api.elapsed(s.run),28801);
  press('wake');
  press('spike');
  press('finish');
  assert.equal(s.run.events.length,1);
  assert.equal(s.run.status,'stopped');
  assert.equal(simulation(storage).s.records.length,2);
});

test('The timer can cross a log boundary and stop in the next minute.', () => {
  const { s, press, advance } = simulation(store());
  press('timer');
  press('duration','28800');
  press('adjust','60');
  press('setTime');
  press('start');
  advance(28800000);
  assert.equal(s.captureView,'live');
  advance(60000);
  assert.equal(s.run.part,2);
  assert.equal(s.run.elapsed,60);
  assert.equal(s.run.status,'complete');
  assert.equal(s.captureView,'results');
});

test('Capture stays silent. It groups coincident sources and saves one marked finding.', () => {
  const storage=store();
  const { s, press, advance, cues, api } = simulation(storage);
  s.sound=true;
  press('start');
  press('spike');
  for(let i=0;i<6;i++) advance(1000);
  assert.equal(s.run.events.length,1);
  const event=s.run.events[0];
  assert.equal(event.test,true);
  assert.equal(event.sources.length,4);
  assert.equal(event.clip && event.frame,true);
  assert.deepEqual(cues,[]);
  press('finish');
  press('bookmark');
  press('channel','saved');
  assert.equal(api.matching(s).length,1);
  const copy=simulation(storage);
  assert.equal(copy.s.run.events[0].saved,true);
  copy.press('review','0');
  copy.press('remove');
  copy.press('return');
  assert.equal(storage.length,1);
  copy.press('remove');
  copy.press('confirm');
  assert.equal(storage.length,0);
});

test('The night demo crosses midnight. A recorded grid and its matching timestamp survive import.', () => {
  const { s, press, api, capture }=simulation(store());
  press('demo');
  const r=s.run;
  assert.equal(r.rows.length,28800);
  assert.equal(api.stamp(r,0),'22:00:00');
  assert.equal(api.stamp(r,r.elapsed),'06:00:00');
  assert.notEqual(api.stamp(r,0,'date'),api.stamp(r,r.elapsed,'date'));
  assert.equal(r.events.length,11);
  assert.deepEqual(Array.from(r.events[4].sources), ['vibration']);
  assert.equal(r.events[5].at, r.events[4].at + 1);
  assert.deepEqual(Array.from(r.events[5].sources), ['sound', 'motion']);
  assert(r.events.every(e=>e.clip && e.frame));
  assert(r.events[0].trail[7][0]>=20);
  assert.equal(r.events[0].trail[7][0], r.rows[r.events[0].at][3]);
  assert.equal(api.validateRun(r),true);
  press('channel','linked');
  assert(api.matching(s).every(e=>e.sources.length>=2));
  press('channel','motion');
  press('event','1');
  const selected=api.matching(s)[1];
  press('detail');
  assert.equal(s.second, selected.at);
  press('time','-1');
  assert.equal(s.second,0);
  press('return');
  assert.equal(s.cursor,1);
  assert.equal(s.saveAudio && s.saveFrames,true);
  const text=JSON.stringify(r);
  capture.importLog(text);
  assert.equal(s.records.length,1);
  const fresh=simulation(store());
  fresh.capture.importLog(text);
  assert.equal(fresh.s.run.events[0].at,r.events[0].at);
  assert.equal(JSON.stringify(fresh.s.run.events[0].trail),JSON.stringify(r.events[0].trail));
});

test('A reload during Capture preserves a checkpoint and marks the log as interrupted.', () => {
  const storage=store();
  const { press, advance, capture }=simulation(storage);
  press('start');
  advance(1000);
  capture.checkpoint();
  const copy=simulation(storage);
  assert.equal(copy.s.captureView,'');
  assert.equal(copy.s.run.status,'interrupted');
  assert.equal(copy.s.run.elapsed,1);
  assert.equal(copy.s.run.rows.length,1);
});

test('If storage fails, the user can still review and export the log.', () => {
  const storage=store();
  storage.setItem=()=>{throw Error('Full');};
  const { s, press, advance }=simulation(storage);
  press('start');
  press('spike');
  advance(1000);
  press('finish');
  assert.equal(s.storage,false);
  assert.equal(s.run.events.length,1);
  assert.equal(s.captureView,'results');
});

test('A bad log cannot add invalid readings, text, times, or camera data.', () => {
  const { s, press, advance, api, capture }=simulation(store());
  press('start');
  press('spike');
  advance(1000);
  press('finish');
  const log=s.run;
  const event=log.events[0];
  assert(api.validateRun(log));
  for(const changes of [
    {rows:[[2,1]]},{elapsed:9999},{status:'running'},{port:'<invalid>'},{camera:true},{duration:-1},
    {events:[{...event,sources:['unsupported']}]},{events:[{...event,at:-1}]},
    {events:[{...event,trail:[[]]}]},{events:[{...event,note:'<invalid>'}]},
  ]) capture.importLog(JSON.stringify({...log,...changes}));
  assert.equal(s.records.length,1);
  assert.equal(s.run,log);
});

test('The local camera log stores motion and light only. A replay uses measured grids.', () => {
  const { api }=simulation(store());
  const r={elapsed:0,duration:60,threshold:10,events:[],rows:[]};
  const sensor=api.cameraLog(r);
  for(let i=0;i<20;i++) {
    const changed=i===9;
    sensor.advance(i?250:0,{kind:changed?'motion':'still',level:changed?28:0,light:55,cells:Array(336).fill(i)});
  }
  sensor.stop();
  assert.equal(r.events.length,1);
  assert.equal(r.events[0].at,2);
  assert.equal(r.events[0].trail[7][0],28);
  assert.equal(r.events[0].trail[7][2],9);
  assert.equal(r.events[0].trail[0][2],2);
  assert.equal(r.events[0].trail.at(-1)[2],16);
  assert.equal(r.rows[2].join(','),'28,55');
  assert.equal(r.events[0].clip || r.events[0].frame,false);
});

test('An eight-hour checkpoint preserves every reading and uses less space than JSON.', () => {
  const storage=store();
  const { s, press }=simulation(storage);
  press('connect');
  press('module','2');
  press('demo');
  const json=JSON.stringify(s.run);
  const checkpoint=storage.getItem(storage.key(0));
  assert.ok(checkpoint.length < json.length * .6);
  const copy=simulation(storage);
  assert.equal(JSON.stringify(copy.s.run),json);
});

test('A compact checkpoint can store missing camera readings without a false zero.', () => {
  const storage=store();
  const { s, api, press, capture }=simulation(storage);
  press('local','on');
  press('setup');
  press('start');
  const run=s.run;
  Object.assign(run,{rows:Array.from({length:120},()=>[15,50]),elapsed:120});
  run.rows[50]=null;
  assert(api.validateRun(run));
  capture.checkpoint();
  const copy=simulation(storage);
  assert.equal(copy.s.run.rows[50],null);
  assert.equal(copy.s.run.rows[51].join(','),'15,50');
});

test('Each sensor has an independent wait and keeps its own trigger time.', () => {
  const { api } = simulation(store());
  const run = {
    id: 1, start: 1000, offset: 0, duration: 60, elapsed: 0, status: 'complete',
    demo: false, audio: false, frames: false, port: 'none', rows: [], events: [],
  };
  // t=0: Sound only (no motion, frames=false -> trail starts undefined).
  api.addRow(run, [65, 70, 5, 2, 1, 28, 2400, 5, 2, 0]);
  assert.equal(run.events.length, 1);
  assert.equal(run.events[0].at, 0);
  assert.equal(run.events[0].trail, undefined);

  const both = [88, 75, 10, 32, 1, 28, 2400, 5, 2, 0];
  api.addRow(run, both);
  assert.equal(run.events.length, 2);
  assert.equal(run.events[0].peak, 65);
  assert.equal(run.events[1].at, 1);
  assert.deepEqual(Array.from(run.events[1].sources), ['motion']);
  assert.equal(run.events[1].trail.length, 15);
  while (run.elapsed < 10) api.addRow(run, both);
  assert.deepEqual(run.events.map(e => e.at), [0, 1, 8, 9]);
  assert.deepEqual(Array.from(run.events[2].sources), ['sound']);
  assert.deepEqual(Array.from(run.events[3].sources), ['motion']);
  run.limits = { ...api.defaultLimits, interval: 1 };
  api.addRow(run, both);
  assert.deepEqual(Array.from(run.events[4].sources), ['sound', 'motion']);
});

test('Quota-full toggle back to ON removes stale false key, and deleting a session restores s.storage.', () => {
  const data = new Map();
  let quotaFull = false;
  const quotaStore = {
    get length() { return data.size; },
    key: n => [...data.keys()][n],
    getItem: k => data.get(k) || null,
    setItem: (k, v) => {
      if (quotaFull) throw Error('QuotaExceededError');
      data.set(k, v);
    },
    removeItem: k => data.delete(k),
  };
  const first = simulation(quotaStore);
  first.press('setup');
  first.press('audio');
  assert.equal(first.s.saveAudio, false);
  first.press('demo');
  assert.equal(first.s.storage, true);

  // Now simulate full quota: toggling saveAudio back ON uses removeItem (succeeds!), while new session hits quota.
  quotaFull = true;
  first.press('setup');
  first.press('audio');
  assert.equal(first.s.saveAudio, true);
  assert.equal(simulation(quotaStore).s.saveAudio, true);

  first.press('demo');
  assert.equal(first.s.storage, false);
  // Deleting an old session frees space and restores s.storage = true!
  first.press('remove');
  first.press('confirm');
  assert.equal(first.s.storage, true);
});

test('Status toast (.feedback) survives full tablet render() calls, and Lesson 1 & Guide Topics arrows work.', () => {
  const { s, api } = simulation(store());
  const cvPath = join(__dirname, '..', 'mockups', 'ghosttrap', 'capture-views.js');
  vm.runInNewContext(readFileSync(cvPath, 'utf8'), { Ghost: api, window: { Ghost: api } }, { filename: cvPath });
  const toastNode = { className: 'feedback', hidden: false, textContent: 'Marked the current time.' };
  let appended = null;
  const root = {
    className: '',
    dataset: {},
    innerHTML: '',
    style: { setProperty() {} },
    classList: { toggle() {} },
    querySelector: sel => sel === '.feedback' ? toastNode : null,
    querySelectorAll: () => [],
    append: node => { appended = node; },
  };
  api.render(root, s);
  assert.equal(appended, toastNode);
  assert.equal(toastNode.hidden, false);
  assert.equal(toastNode.textContent, 'Marked the current time.');

  // Verify Lesson 1 Home diagram tab names in guide.js.
  const guideScope = vm.createContext({ Ghost: api });
  guideScope.window = guideScope;
  for (const name of ['guide-pages', 'guide', 'help']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), guideScope, { filename: file });
  }
  const homeExample = api.guideExample(0);
  for (const tab of ['Home', 'PKE', 'EVP', 'Music', 'Cam', 'RF', 'Port A']) {
    assert.ok(homeExample.includes(tab), 'Missing Lesson 1 tab ' + tab);
  }
  for (const stale of ['Score', 'Voice', 'Radio']) {
    assert.ok(!homeExample.includes('>' + stale + '<'), 'Found stale Lesson 1 tab ' + stale);
  }

  // Verify Guide Topics header buttons handle ArrowDown / ArrowRight without swallowing on NaN.
  let focused = null;
  const headerBtns = [0, 1, 2].map(i => ({
    hasAttribute: () => false,
    dataset: {},
    focus() { focused = 'head-' + i; },
  }));
  const topicBtns = Array.from({ length: 24 }, (_, i) => ({
    hasAttribute: k => k === 'data-page',
    dataset: { page: String(i) },
    focus() { focused = 'topic-' + i; },
  }));
  const popupEl = {
    className: '',
    innerHTML: '',
    isConnected: true,
    setAttribute() {},
    remove() {},
    addEventListener() {},
    querySelector: sel => sel.includes('header button') ? headerBtns[0] : topicBtns[0],
    querySelectorAll: sel => sel === '[data-page]' ? topicBtns : sel.includes('header button') ? headerBtns : [...headerBtns, ...topicBtns],
  };
  const helpRoot = {
    offsetWidth: 1280,
    offsetHeight: 720,
    querySelector: () => ({ inert: false, querySelector: () => null }),
    append() {},
  };
  const docMock = { createElement: () => popupEl, activeElement: headerBtns[0] };
  vm.runInContext('var document = this.__doc;', Object.assign(guideScope, { __doc: docMock }));
  const help = guideScope.Ghost.createHelp(helpRoot, s, () => {});
  help.showGuide();
  // Switch guide to topics mode by invoking keydown/move via internal render:
  // Re-open topics and test ArrowRight on headerBtns[0] and ArrowDown into topicBtns!
  s.helpOpen = true;
  // Simulate clicking Topics via popup click listener:
  let clickHandler;
  popupEl.addEventListener = (ev, fn) => { if (ev === 'click') clickHandler = fn; };
  const help2 = guideScope.Ghost.createHelp(helpRoot, s, () => {});
  help2.showGuide();
  clickHandler({
    stopPropagation() {},
    target: { closest: () => ({ dataset: { tip: 'topics' } }) },
  });
  help2.keydown({ key: 'ArrowRight', target: headerBtns[0], preventDefault() {} });
  assert.equal(focused, 'head-1');
  help2.keydown({ key: 'ArrowDown', target: headerBtns[1], preventDefault() {} });
  assert.equal(focused, 'topic-0');
});

test('dist/GhostTrap.html matches mockups/export.py build() byte-for-byte.', () => {
  const { execFileSync } = require('node:child_process');
  const script = [
    'import sys; sys.dont_write_bytecode = True',
    'import importlib.util, pathlib',
    'root = pathlib.Path("mockups")',
    'spec = importlib.util.spec_from_file_location("export", root / "export.py")',
    'mod = importlib.util.module_from_spec(spec); spec.loader.exec_module(mod)',
    'built = mod.build()',
    'disk = (root / "dist" / "GhostTrap.html").read_text(encoding="utf-8")',
    'assert built == disk, f"Mismatch: built={len(built)} vs disk={len(disk)}"',
  ].join('; ');
  execFileSync('python3', ['-B', '-c', script], { cwd: join(__dirname, '..') });
});

test('Webcam 8 h rollover finalizes Part 1 cleanly and boot gallery sound at 3.000 s does not report failure.', async () => {
  const { api } = simulation(store());
  const part1 = { elapsed: 0, duration: 10, threshold: 10, events: [], rows: [] };
  const part2 = { elapsed: 0, duration: 10, threshold: 10, events: [], rows: [] };
  let step = 0;
  const cam1 = api.cameraLog(part1, 10, () => ({ frame: step }));
  for (; step < 40; step++) {
    const moving = step >= 36; // Motion active across the rollover boundary!
    cam1.advance(250, { kind: moving ? 'motion' : 'still', level: moving ? 25 : 0, light: 50, cells: Array(336).fill(step) });
  }
  const carry = cam1.stop();
  assert.equal(carry.continuing, true);
  assert.ok(carry.recent.length > 0);
  const cam2 = api.cameraLog(part2, 10, () => ({ frame: step }), carry);
  cam2.advance(250, { kind: 'motion', level: 8, light: 50, cells: Array(336).fill(41) });
  cam2.stop();
  assert.equal(part2.events.length, 1);
  assert.ok(api.motionFrames(part2.events[0]).some(f => f.ms < 0));

  // Verify boots/sound.js returns true at ms >= 3000 instead of falsely reporting audio unavailable.
  const bootScope = vm.createContext({
    URL,
    document: { currentScript: { src: 'http://localhost/boots/sound.js' } },
    Audio: class { pause() {} async play() {} },
  });
  bootScope.window = bootScope;
  const bootSoundPath = join(__dirname, '..', 'mockups', 'boots', 'sound.js');
  vm.runInContext(readFileSync(bootSoundPath, 'utf8'), bootScope, { filename: bootSoundPath });
  assert.equal(await bootScope.bootAudio.play(3000), true);
});
