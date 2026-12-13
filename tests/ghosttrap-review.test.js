'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

function review(reduced = false) {
  const played = [];
  const scope = vm.createContext({
    localStorage: { length: 0, setItem() {}, removeItem() {} },
    matchMedia: () => ({ matches: reduced }),
    GhostSound: { stop() {}, playEvent(event) { played.push(event.at); } },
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

test('Review plays the selected clip. Stop, a new selection, and the five-second limit end playback.', () => {
  const { state, played, press, tick, screen } = review();
  press('sessions');
  press('demo');
  assert.match(screen(), /Simulated sound/);
  assert.match(screen(), /Play sound/);
  press('listen');
  assert.match(screen(), /Stop sound/);
  tick(2400);
  assert.equal(state.audioTime, 2400);
  press('listen');
  assert.equal(state.listen, false);
  press('listen');
  press('event', '1');
  assert.equal(state.listen, false);
  press('listen');
  assert.deepEqual(played, [0,0,1].map(i => state.run.events[i].at));
  tick(4999);
  assert.equal(state.listen, true);
  tick(1);
  assert.equal(state.listen, false);
  assert.match(screen(), /Play sound/);
});

test('A reading without a clip explains the Capture option. A motion grid alone cannot open an image.', () => {
  const { state, played, press, screen } = review();
  press('setup');
  assert.match(screen(), /Save sound clips/);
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
  press('frames');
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

test('Color replay keeps sixteen frames in memory. Saved logs and manual marks keep grids only.', () => {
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
  assert.equal(frames.length, 16);
  assert.equal(frames[7].pixels, 8);
  assert(frames.every((image,i) => image.pixels === event.trail[i][2]));
  assert.equal(api.motionFrames(mark), undefined);
  assert.equal(api.validateRun(state.run), true);
  const log = JSON.stringify(state.run);
  assert.doesNotMatch(log, /pixels/);
  assert.equal(api.motionFrames(JSON.parse(log).events[0]), undefined);
  press('frame');
  assert.equal(state.replayView, 'trails');
  assert.match(screen(), /replay-modes/);
  assert.equal(state.replay, false);
  assert.equal(state.frameIndex, 7);
  press('freeze');
  tick(750);
  assert.equal(state.replayMs, 750);
  press('position','7');
  tick(250);
  assert.equal(state.frameIndex, 7);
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
