'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

function review(reduced = false) {
  const played = [];
  const scope = vm.createContext({
    localStorage: { length: 0, getItem: () => null, setItem() {}, removeItem() {} },
    matchMedia: () => ({ matches: reduced }),
    GhostSound: { stop() {}, playEvent(event, mode = '1x') { played.push([event.at, mode]); } },
    atob, btoa,
  });
  scope.window = scope;
  for (const name of ['icons', 'motion', 'readings', 'views', 'camera-log', 'capture', 'capture-views']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
  }
  const state = { source: 'off', sound: true };
  const capture = scope.Ghost.createCapture(state, () => {}, () => {});
  return {
    state, played, press: capture.action, tick: capture.tick, api: scope.Ghost,
    screen: () => scope.Ghost.captureScreen(state),
  };
}

test('Review Play sound opens 1x, 0.5x, and Reverse options; switching speed, Stop, selection changes, and long >5s WAV clips work cleanly.', () => {
  const { state, played, press, tick, screen } = review();
  press('sessions');
  press('demo');
  assert.match(screen(), /Simulated sound/);
  assert.match(screen(), /Play sound/);
  press('listen');
  assert.equal(state.soundMenu, true);
  assert.equal(state.listen, false);
  assert.match(screen(), /data-act="listenMode" data-value="1x"/);
  assert.match(screen(), /data-act="listenMode" data-value="0\.5x"/);
  assert.match(screen(), /data-act="listenMode" data-value="reverse"/);

  // Start at 1x, then switch directly to 0.5x (doubles duration to 10000 ms), then Reverse, then Stop.
  press('listenMode', '1x');
  assert.equal(state.listen, true);
  assert.equal(state.listenMode, '1x');
  assert.match(screen(), /Stop 1x/);
  tick(2400);
  assert.equal(state.audioTime, 2400);

  press('listenMode', '0.5x');
  assert.equal(state.listen, true);
  assert.equal(state.listenMode, '0.5x');
  assert.equal(state.audioDuration, 10000);
  assert.match(screen(), /Stop 0\.5x/);
  tick(6000);
  assert.equal(state.listen, true); // > 5s still playing at 0.5x!

  press('listenMode', 'reverse');
  assert.equal(state.listen, true);
  assert.equal(state.listenMode, 'reverse');
  assert.equal(state.audioDuration, 5000);
  assert.match(screen(), /Stop Rev/);

  // Tapping active Stop Rev stops playback while keeping 1x / 0.5x / Reverse ready.
  press('listenMode', 'reverse');
  assert.equal(state.listen, false);
  assert.equal(state.soundMenu, true);

  // Selecting another finding collapses back to Play sound.
  press('listenMode', '1x');
  press('event', '1');
  assert.equal(state.listen, false);
  assert.equal(state.soundMenu, false);
  assert.match(screen(), /Play sound/);

  // Long 9-second imported Tab5 WAV plays full 9s at 1x and 18s at 0.5x!
  state.run.events[1].pcm = { rate: 16000, samples: new Float32Array(144000), duration: 9 };
  press('listen');
  press('listenMode', '1x');
  assert.equal(state.audioDuration, 9000);
  tick(8999);
  assert.equal(state.listen, true);
  tick(1);
  assert.equal(state.listen, false);
  assert.equal(state.soundMenu, true);

  press('listenMode', '0.5x');
  assert.equal(state.audioDuration, 18000);
  tick(18000);
  assert.equal(state.listen, false);

  const e0 = state.run.events[0].at, e1 = state.run.events[1].at;
  assert.deepEqual(played, [
    [e0, '1x'], [e0, '0.5x'], [e0, 'reverse'], [e0, '1x'], [e1, '1x'], [e1, '0.5x'],
  ]);
});

test('A reading without a clip explains the Capture option. A motion grid alone cannot open an image.', () => {
  const { state, played, press, screen } = review();
  press('setup');
  assert.match(screen(), /Save sound clips/);
  press('audio');
  press('frames');
  press('demo');
  assert.match(screen(), /Sound level only/);
  assert.match(screen(), /Save sound clips/);
  assert.doesNotMatch(screen(), /data-act="(listen|image)"/);
  press('listen');
  press('image');
  assert.equal(played.length, 0);
  assert.equal(state.captureView, 'results');
  press('frame');
  assert.equal(state.captureView, 'frame');
});

test('The image, motion replay, and readings use the selected finding.', () => {
  const { state, press, screen } = review();
  press('setup');
  press('audio');
  press('demo');
  press('event', '3');
  assert.match(screen(), /View image/);
  assert.doesNotMatch(screen(), /Play sound/);
  press('image');
  assert.match(screen(), /Simulated image/);
  assert.match(screen(), /data-plot="log-image"/);
  press('frame');
  assert.equal(state.captureView, 'frame');
  press('return');
  press('detail');
  assert.equal(state.second, state.run.events[3].at);
  press('return');
  assert.equal(state.cursor, 3);
});

test('Color replay includes two seconds on each side. Saved logs and manual marks keep grids only.', () => {
  const { api, state, press, tick, screen } = review(true);
  state.webcam = true;
  press('start');
  assert.equal(state.run, null);
  press('setup');
  assert.match(screen(), /Save motion frames/);
  assert.match(screen(), /30 MB/);
  assert.equal(state.saveMotion, true);
  let step = 0;
  api.motion.sample = () => ({
    kind: step === 8 ? 'motion' : 'still', light: 61, level: step === 8 ? 32 : 0, cells: Array(336).fill(step),
  });
  api.motion.snapshot = () => ({ pixels: step });
  press('start');
  for (; step <= 44; step++) tick(step ? 250 : 0);
  press('markMoment');
  press('finish');
  const [event, mark] = state.run.events;
  const frames = api.motionFrames(event);
  assert.equal(event.trail.length, 16);
  assert.equal(frames.length, 17);
  assert.equal(frames[0].ms, -2000);
  assert.equal(frames[8].image.pixels, 8);
  assert.equal(frames.at(-1).ms, 2000);
  assert(frames.every(f => f.image.pixels === f.reading.cells[0]));
  assert.equal(api.motionFrames(mark), undefined);
  assert.equal(api.validateRun(state.run), true);
  const log = JSON.stringify(state.run);
  assert.doesNotMatch(log, /pixels/);
  assert.equal(api.motionFrames(JSON.parse(log).events[0]), undefined);
  press('frame');
  assert.equal(state.replayView, 'trails');
  assert.match(screen(), /replay-modes/);
  assert.equal(state.replay, false);
  assert.equal(state.frameIndex, 8);
  press('freeze');
  tick(750);
  // Resumes from trigger frame 8 (0.00 s = 2000 ms from -2.00 s clip start), reaching 2750 ms (+0.75 s).
  assert.equal(state.replayMs, 2750);
  press('position','7');
  tick(250);
  assert.equal(state.frameIndex, 8);
  press('seek','16');
  assert.equal(state.frameIndex, 16);
  assert.equal(state.replay, false);
  press('replayView','camera');
  assert.equal(state.replayView,'camera');
  press('replayView','grid');
  assert.equal(state.replayView,'grid');
  press('return');
  press('event','1');
  press('frame');
  assert.doesNotMatch(screen(), /replay-modes/);
  press('return');
  press('remove');
  press('confirm');
  assert.equal(state.records.length, 0);
  assert.equal(api.motionFrames(event), undefined);
});

test('Grid-only capture never requests an image. The ninth color replay releases the oldest images.', () => {
  const { api, state, press, tick } = review();
  state.webcam = true;
  press('setup');
  press('motionFrames');
  assert.equal(state.saveMotion, false);
  const reading = level => ({ kind:'motion', light:56, level, cells:Array(336).fill(0) });
  api.motion.sample = () => reading(36);
  api.motion.snapshot = () => assert.fail('Grid-only capture requested a camera image.');
  press('start');
  tick(0);
  press('finish');
  const event = state.run.events[0];
  assert.equal(event.trail.length, 15);
  assert.equal(api.motionFrames(event), undefined);
  const run = { threshold:10, elapsed:0, duration:120, rows:[], events:[] };
  const log = api.cameraLog(run,120,() => ({ pixels:true }));
  for (let i=0; i<=256; i++) log.advance(i ? 250 : 0, reading(i%32 ? 0 : 36));
  log.stop();
  assert.equal(run.events.length, 9);
  assert.equal(api.motionFrames(run.events[0]), undefined);
  assert.equal(run.events[0].trail[7][0], 36);
  assert(run.events.slice(1).every(e=>api.motionFrames(e)));
});

test('Motion keeps the replay open through quiet gaps. Missing frames hold the last image and its time.', () => {
  const { api } = review();
  const run = { threshold:10, elapsed:0, duration:60, rows:[], events:[] };
  let ms = 0;
  const log = api.cameraLog(run,60,() => (ms === 4300 || ms === 4400) ? null : { at:ms });
  for (; ms <= 17000; ms += 100) {
    const level = ms === 3100 || ms === 12200 ? 19 : ms > 3100 && ms <= 13100 ? 5 : 0;
    log.advance(ms ? 100 : 0, { level, light:40, cells:Array(336).fill(level), kind:level?'motion':'still' });
  }
  log.stop();
  assert.equal(run.events.length, 1);
  const event = run.events[0];
  assert.equal(event.at, 3);
  assert.equal(event.trail[7][0], 19);
  const frames = api.replayFrames(event);
  assert.equal(frames[0].ms, -2000);
  assert.equal(frames.at(-1).ms, 12000);
  assert.equal(frames.at(-1).image.at, 15100);
  assert(frames.every(f=>f.image && f.image.at === f.ms + 3100));
  assert.equal(frames[api.replayIndex(frames, 1300)].ms, 1100);
  assert.equal(frames[api.replayIndex(frames, 1400)].ms, 1400);

  // A saved grid has no color images. Gaps must not cause a blank frame.
  const saved = JSON.parse(JSON.stringify(event));
  saved.trail[8] = null;
  const grids = api.replayFrames(saved);
  assert.equal(grids[api.replayIndex(grids, 250)].ms, 0);
  assert.equal(grids[api.replayIndex(grids, 500)].ms, 500);
  assert(grids.every(f=>!f.image));
});

test('A long movement stays within the image limit and preserves the start, trigger, and end.', () => {
  const { api } = review();
  const run = { threshold:10, elapsed:0, duration:240, rows:[], events:[] };
  let ms = 0;
  const log = api.cameraLog(run,240,() => ({ at:ms }));
  for (; ms <= 186000; ms += 100) {
    const level = ms >= 3100 && ms <= 183000 ? 24 : 0;
    log.advance(ms ? 100 : 0, { level, light:63, cells:Array(336).fill(0), kind:level?'motion':'still' });
  }
  log.stop();
  assert.equal(run.events.length, 1);
  const frames = api.motionFrames(run.events[0]);
  assert(frames.length <= 900 && frames.length > 440);
  assert.equal(frames[0].image.at, 1100);
  assert.equal(frames[api.replayIndex(frames,0)].image.at, 3100);
  assert.equal(frames.at(-1).image.at, 185000);
  assert(frames.every((f,i)=>!i || f.ms > frames[i-1].ms));
});

test('A capture can start or stop during motion. Its replay uses only available frames.', () => {
  const { api } = review();
  const run = { threshold:10, elapsed:0, duration:60, rows:[], events:[] };
  const log = api.cameraLog(run,60,() => ({ pixels:true }));
  const reading = { kind:'motion', level:35, light:50, cells:Array(336).fill(0) };
  log.advance(0, reading);
  log.advance(250, reading);
  log.advance(250, {...reading});
  log.stop();
  const event = run.events[0];
  const frames = api.motionFrames(event);
  assert.equal(frames.length, 2);
  assert.equal(frames[0].ms, 0);
  assert.equal(frames[1].ms, 500);
  assert.equal(event.trail[8], null);
  assert.equal(event.trail[9][0], 35);
});

test('Sustained webcam motion starting during the 8 s cooldown triggers immediately when cooldown expires.', () => {
  const { api } = review();
  const run = { threshold: 10, elapsed: 0, duration: 30, rows: [], events: [] };
  let ms = 0;
  const log = api.cameraLog(run, 30, () => ({ at: ms }));
  for (; ms <= 14000; ms += 250) {
    // Trigger 1 at t=0.0 s, quiet 0.5..3.0 s (so clip 1 closes at ~2.5 s), then continuous motion 3.5..12.0 s!
    const moving = ms === 0 || (ms >= 3500 && ms <= 12000);
    const level = moving ? 26 : 0;
    log.advance(ms ? 250 : 0, { kind: moving ? 'motion' : 'still', level, light: 50, cells: Array(336).fill(level) });
  }
  log.stop();
  assert.equal(run.events.length, 2);
  assert.equal(run.events[0].at, 0);
  assert.equal(run.events[1].at, 8);
  assert.ok(api.motionFrames(run.events[1]).length > 10);
});

test('Color clips still record in memory after 100 findings while keeping serialized trails capped at 100.', () => {
  const { api } = review();
  const run = {
    camera: true, threshold: 10, id: 1, start: 1000000, offset: 0,
    elapsed: 0, duration: 1800, status: 'complete', demo: false, audio: false, frames: false, port: 'none',
    rows: [], events: [],
  };
  const log = api.cameraLog(run, 1800, () => ({ pixels: true }));
  for (let sec = 0; sec < 105 * 9; sec++) {
    const moving = sec % 9 === 0;
    for (let q = 0; q < 4; q++) {
      log.advance(sec === 0 && q === 0 ? 0 : 250, {
        kind: moving && q === 0 ? 'motion' : 'still',
        level: moving && q === 0 ? 30 : 0,
        light: 55,
        cells: Array(336).fill(0),
      });
    }
  }
  log.stop();
  assert.equal(run.events.length, 105);
  assert.equal(run.events.filter(e => e.trail).length, 100);
  assert.equal(api.validateRun(run), true);
  assert.ok(api.motionFrames(run.events[104]));
});

test('Options Apply/Cancel, Alert limits, 1 min test, and Delete finding align Trace View with Tab5 firmware.', () => {
  const { state, press, tick, screen } = review();
  // Options visible without webcam, Cancel reverts, Apply commits.
  press('setup');
  assert.match(screen(), /Save motion frames/);
  assert.match(screen(), /Save photos/);
  assert.match(screen(), /Save sound clips/);
  press('motionFrames');
  press('frames');
  assert.equal(state.saveMotion, false);
  assert.equal(state.saveFrames, false);
  press('cancelOptions');
  assert.equal(state.captureView, '');
  assert.equal(state.saveMotion, true);
  assert.equal(state.saveFrames, true);

  press('options');
  press('motionFrames');
  press('applyOptions');
  assert.equal(state.saveMotion, false);

  // Alert limits modal/screen (including rendered DOM data-act / data-value colon preservation).
  press('limits');
  const limitsHtml = screen();
  assert.match(limitsHtml, /Alert limits/);
  assert.match(limitsHtml, /data-act="adjustLimit" data-value="sound:1"/);
  assert.match(limitsHtml, /data-act="adjustLimit" data-value="sound:-1"/);
  assert.match(limitsHtml, /data-act="adjustLimit" data-value="vibration:-5"/);
  assert.match(limitsHtml, /data-act="adjustLimit" data-value="interval:4"/);
  for (const [, act, val] of limitsHtml.matchAll(/data-act="(adjustLimit)" data-value="([^"]+)"/g)) {
    press(act, val);
    assert.ok(Object.values(state.draftLimits).every(Number.isFinite), 'NaN after ' + val);
  }
  press('defaultLimits');
  press('adjustLimit', 'sound:5');
  press('adjustLimit', 'interval:4');
  assert.equal(state.draftLimits.sound, 20);
  assert.equal(state.draftLimits.interval, 12);
  press('cancelLimits');
  assert.equal(state.limits.sound, 15);
  press('limits');
  press('adjustLimit', 'interval:4');
  press('applyLimits');
  assert.equal(state.limits.interval, 12);
  press('limits');
  press('defaultLimits');
  press('applyLimits');
  assert.equal(state.limits.interval, 8);

  // 1 min practice sensor test runs in memory only.
  press('testSensors');
  assert.equal(state.captureView, 'live');
  assert.equal(state.run.temporary, true);
  assert.equal(state.run.duration, 60);
  assert.match(screen(), /Sensor test/);
  press('finish');
  assert.equal(state.captureView, 'results');
  assert.equal(state.unsaved.has(state.run.id), true);

  // Delete finding removes only the selected finding while keeping the hunt and other findings.
  press('demo');
  const initialCount = state.run.events.length;
  const removedAt = state.run.events[0].at;
  press('remove');
  assert.match(screen(), /Choose what to delete/);
  assert.match(screen(), /Delete finding/);
  assert.match(screen(), /Delete hunt/);
  press('askDelete', 'finding');
  assert.match(screen(), /Delete this finding\?/);
  press('confirmFinding');
  assert.equal(state.captureView, 'results');
  assert.equal(state.run.events.length, initialCount - 1);
  assert.ok(!state.run.events.some(e => e.at === removedAt));
  assert.equal(state.run.rows.length, 28800);
});

test('Tab5 folder import surfaces damaged session banners, LOG.BAK recovery badges, and dismissal cleanly in Review.', () => {
  const notices = [];
  const scope = vm.createContext({
    localStorage: { length: 0, getItem: () => null, setItem() {}, removeItem() {} },
    matchMedia: () => ({ matches: false }),
    GhostSound: { stop() {}, playEvent() {} },
    atob, btoa,
  });
  scope.window = scope;
  for (const name of ['icons', 'motion', 'readings', 'views', 'camera-log', 'capture', 'capture-views']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
  }
  const state = { source: 'off', sound: true };
  const cap = scope.Ghost.createCapture(state, text => notices.push(text), () => {});
  const screen = () => scope.Ghost.captureScreen(state);

  // 1. Damaged session + valid root EVP -> opens list view showing root EVP chip and damaged session alert naming ID!
  cap.importFolder({
    sessions: [],
    rootEvp: [{ name: 'EVP_0001.WAV', path: 'sdcard/EVP_0001.WAV', file: {} }],
    rootEvid: [],
    warnings: ['Session 00000007 could not be imported: The Tab5 LOG.CSV header checksum failed.'],
    damagedSessions: [{ session: '00000007', tab5Id: 7, reason: 'The Tab5 LOG.CSV header checksum failed.' }],
    recoveredSessions: [],
  });
  assert.equal(state.captureView, 'list');
  const listWithDamaged = screen();
  assert.match(listWithDamaged, /EVP_0001\.WAV/);
  assert.match(listWithDamaged, /sd-import-banner is-warning/);
  assert.match(listWithDamaged, /00000007/);
  assert.match(notices.at(-1), /00000007/);

  // 2. Single session recovered from LOG.BAK -> opens results with explicit Recovered from LOG.BAK badge!
  const recoveredRun = {
    id: 1000009, tab5: true, tab5Id: 9, version: 3, part: 1,
    start: Date.UTC(2026, 9, 31, 22, 0, 0), offset: 0, clockUnavailable: false,
    duration: 60, elapsed: 1, status: 'interrupted', demo: false, audio: false, frames: false, port: 'none',
    recovery: true, recoveredFromBackup: true,
    rows: [[64, 41, 4, 28, 0, 0, 0, 0, 0, 0]],
    tab5Rows: [{ available: 7, sourcesMask: 4, db: 41, mg: 4, motion: 28, light: 50, wifiDelta: 0, bleDelta: 0, wifiCount: 0, bleCount: 0, peak: 64 }],
    events: [{ at: 0, sources: ['motion'], tab5Labels: ['Motion'], sourcesMask: 4, peak: 64, saved: false, test: false, clip: false, frame: false }],
  };
  cap.importFolder({
    sessions: [recoveredRun],
    rootEvp: [],
    rootEvid: [],
    warnings: [],
    damagedSessions: [],
    recoveredSessions: [{ session: '00000009', tab5Id: 9, reason: 'LOG.CSV was damaged; recovered from LOG.BAK.' }],
  });
  assert.equal(state.captureView, 'results');
  assert.match(screen(), /Recovered from LOG\.BAK/);
  assert.match(notices.at(-1), /00000009/);
  assert.doesNotMatch(screen(), /log-temperature/);
  Object.assign(state.run.tab5Rows[0], {available: 71, spotC: 19.5});
  assert.match(screen(), /log-temperature/);
  assert.match(screen(), /Low 19.5 °C/);

  // Returning to Sessions list also shows the LOG.BAK badge on the recovered row and dismisses cleanly.
  cap.action('sessions');
  const listWithRecovery = screen();
  assert.match(listWithRecovery, /Recovered from LOG\.BAK/);
  assert.match(listWithRecovery, /00000009/);
  cap.action('dismissImportBanner');
  assert.doesNotMatch(screen(), /sd-import-banner/);
  assert.match(screen(), /Recovered from LOG\.BAK/);
});

test('review.js sd-picker surfaces #import-banner, #notice, and transport recovery label for damaged/recovered Tab5 folders.', async () => {
  const listeners = new Map();
  const makeEl = (id = '') => {
    const attrs = new Map();
    return {
      id, hidden: true, innerHTML: '', textContent: '', value: '', className: '',
      dataset: {}, style: { setProperty() {} }, clientWidth: 1280, clientHeight: 720, offsetWidth: 0, offsetHeight: 48,
      classList: { toggle() {}, add() {}, remove() {}, contains: () => false },
      setAttribute(k, v) { attrs.set(k, String(v)); },
      getAttribute(k) { return attrs.get(k) || ''; },
      addEventListener(type, fn) { listeners.set((id || 'doc') + ':' + type, fn); },
      querySelector: () => null,
      querySelectorAll: () => [],
      contains: () => false,
      closest: () => null,
      replaceChildren() {},
      click() {},
      showModal() {},
      close() {},
    };
  };
  const elements = new Map();
  for (const id of ['tablet', 'stage', 'notes', 'boot', 'concepts', 'workbench', 'dimensions', 'announce', 'notice', 'import-banner', 'sd-picker', 'log-picker', 'feedback', 'compare-tool', 'comparison', 'comparison-grid', 'review-guide', 'sound-label', 'save-status', 'note-concept']) {
    elements.set(id, makeEl(id));
  }
  const bootCanvas = makeEl('boot-canvas');
  elements.get('boot').querySelector = () => bootCanvas;
  const sourceDemo = makeEl('source-demo');
  const transportEl = makeEl('transport');
  const stageAreaEl = makeEl('stage-area');
  const docBody = makeEl('body');
  const docEl = makeEl('html');

  const doc = {
    body: docBody,
    documentElement: docEl,
    activeElement: null,
    hidden: false,
    getElementById: id => elements.get(id) || null,
    querySelector: sel => sel === '.dimensions .demo' ? sourceDemo : sel === '.transport' ? transportEl : sel === '.stage-area' ? stageAreaEl : makeEl(sel),
    querySelectorAll: () => [],
    addEventListener(type, fn) { listeners.set('document:' + type, fn); },
    createElement: () => makeEl('created'),
  };

  const scope = vm.createContext({
    document: doc,
    location: { hash: '#trace/home' },
    history: { replaceState() {} },
    innerWidth: 1280, innerHeight: 800,
    performance: { now: () => 0 },
    requestAnimationFrame: () => 0,
    setTimeout: () => 1,
    clearTimeout() {},
    getComputedStyle: () => ({ columnGap: '0' }),
    ResizeObserver: class { observe() {} },
    matchMedia: () => ({ matches: false, addEventListener() {} }),
    localStorage: { length: 0, getItem: () => null, setItem() {}, removeItem() {} },
    Blob, TextEncoder, TextDecoder, atob, btoa,
    GhostSound: { stop() {}, cue() {}, playEvent() {}, playClip() {}, enable: async () => true, disable() {} },
  });
  scope.window = scope;
  scope.window.addEventListener = () => {};
  for (const name of ['icons', 'motion', 'readings', 'archive', 'views', 'camera-log', 'capture', 'capture-views', 'session']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
  }
  Object.assign(scope.Ghost, {
    boot: { draw: () => false },
    image: () => '',
    drawPlots: () => {},
    createHelp: () => ({ guideOpen: false, show() {}, showGuide() {}, close() {}, refresh() {}, resetGuide() {}, keydown: () => false }),
  });
  const reviewFile = join(__dirname, '..', 'mockups', 'ghosttrap', 'review.js');
  vm.runInContext(readFileSync(reviewFile, 'utf8'), scope, { filename: reviewFile });

  const sdChange = listeners.get('sd-picker:change');
  assert.equal(typeof sdChange, 'function');

  const sealCsv = body => {
    let crc = -1;
    for (const byte of Buffer.from(body, 'utf8')) {
      crc ^= byte;
      for (let i = 0; i < 8; i++) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
    }
    return body + ',' + (~crc >>> 0).toString(16).padStart(8, '0') + '\n';
  };
  const makeFile = (relPath, data) => {
    const buf = typeof data === 'string' ? Buffer.from(data, 'utf8') : Buffer.from(data);
    return {
      name: relPath.split('/').pop(),
      webkitRelativePath: relPath,
      size: buf.length,
      async text() { return buf.toString('utf8'); },
      async arrayBuffer() { return buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength); },
      slice(a = 0, b = buf.length) {
        const sub = buf.subarray(a, b);
        return {
          async text() { return sub.toString('utf8'); },
          async arrayBuffer() { return sub.buffer.slice(sub.byteOffset, sub.byteOffset + sub.byteLength); },
        };
      },
    };
  };
  const cols22 = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n';
  const validLog = id => sealCsv(`GT3,${id},60,2026-10-31 22:00:00,15,45,10,6,8`) + cols22 + sealCsv('0,7,4,410,4,28,50,0,0,0,0,64,0,0,0,1,0,0,0,0,0') + 'END\n';
  const wav = Buffer.alloc(44 + 64);
  wav.write('RIFF', 0); wav.write('WAVEfmt ', 8);

  // 1. Damaged LOG.CSV + valid root EVP -> banner + notice both name 00000007.
  await sdChange({ target: { files: [makeFile('sdcard/GT/00000007/LOG.CSV', 'corrupt'), makeFile('sdcard/EVP_0001.WAV', wav)], value: 'x' } });
  const banner = elements.get('import-banner');
  const notice = elements.get('notice');
  assert.equal(banner.hidden, false);
  assert.match(banner.innerHTML, /00000007/);
  assert.match(banner.className, /is-warning/);
  assert.equal(notice.hidden, false);
  assert.match(notice.textContent, /00000007/);

  // 2. Damaged LOG.CSV + valid LOG.BAK -> banner and transport label clearly mark recovery from LOG.BAK!
  await sdChange({ target: { files: [makeFile('sdcard/GT/00000009/LOG.CSV', 'bad'), makeFile('sdcard/GT/00000009/LOG.BAK', validLog(9))], value: 'x' } });
  assert.equal(banner.hidden, false);
  assert.match(banner.className, /is-recovery/);
  assert.match(banner.innerHTML, /Recovered from LOG\.BAK/);
  assert.match(banner.innerHTML, /00000009/);
  assert.equal(sourceDemo.textContent, 'Tab5 microSD · Recovered from LOG.BAK');

  // 3. Only damaged session -> banner + notice clearly name 00000012.
  await sdChange({ target: { files: [makeFile('sdcard/GT/00000012/LOG.CSV', 'broken')], value: 'x' } });
  assert.equal(banner.hidden, false);
  assert.match(banner.innerHTML, /00000012/);
  assert.match(notice.textContent, /00000012/);

  // 4. Clean valid folder clears banner with no warning!
  await sdChange({ target: { files: [makeFile('sdcard/GT/00000015/LOG.CSV', validLog(15)), makeFile('sdcard/README.txt', 'hi')], value: 'x' } });
  assert.equal(banner.hidden, true);
  assert.equal(sourceDemo.textContent, 'Tab5 microSD');
});

test('The U028 graph shows a drop at the finding and leaves a gap for a disconnected sensor.', () => {
  const { state, api } = review();
  state.channel = 'all';
  state.cursor = 0;
  state.run = {
    events: [{ at: 2 }],
    rows: Array(6).fill([0]),
    tab5Rows: [23, 22, 19, null, 21, 23].map(spotC => ({ available: spotC === null ? 0 : 64, spotC })),
  };
  const path = [];
  const ctx = {
    beginPath() {}, fillRect() {}, stroke() {},
    moveTo(x, y) { path.push(['move', x, y]); },
    lineTo(x, y) { path.push(['line', x, y]); },
  };
  const canvas = { dataset: { plot: 'log-temperature' }, getContext: () => ctx, width: 320, height: 40 };
  api.drawCapture(canvas, state, { accent: '#ffffff', ink: '#000000' });
  assert.deepEqual(path.map(point => point[0]), ['move', 'line', 'line', 'move', 'line']);
  assert.deepEqual(path[2], ['line', 160, 38]);
});

test('The WAV spectrum places a 1 kHz tone in bin 8 and marks the finding second', () => {
  const { state, api } = review();
  state.channel = 'all';
  state.cursor = 0;
  const samples = Float32Array.from({ length: 16000 }, (_, i) => Math.sin(i * Math.PI / 8));
  state.run = {
    events: [{ at: 0, pcm: { samples, rate: 16000 } }],
    rows: [[0]],
    tab5Rows: [{ measurements: [...Array(25).fill(null), 500] }],
  };
  const bins = [];
  const ctx = {
    clearRect() {}, fillText() {},
    fillRect(x, y, w, h) {
      if (x === 50 && w === 1) bins.push([y, h, this.fillStyle]);
    },
  };
  const canvas = {
    dataset: { plot: 'log-audio' }, getContext: () => ctx, width: 100, height: 160,
    parentElement: { style: { setProperty() {} } },
  };
  api.drawCapture(canvas, state, { accent: '#ffffff' });
  assert.deepEqual(bins[7], [112, 2, 'hsl(19,92%,70%)']);
  assert.notEqual(bins[3][2], bins[7][2]);
  assert.deepEqual(bins.at(-1), [0, 128, '#ffffff']);
});
