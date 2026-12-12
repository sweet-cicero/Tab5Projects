'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

function review() {
  const played = [];
  const scope = vm.createContext({
    localStorage: { length: 0, setItem() {} },
    GhostSound: { stop() {}, playEvent(event) { played.push(event.at); } },
    atob, btoa,
  });
  scope.window = scope;
  for (const name of ['icons', 'motion', 'readings', 'views', 'capture', 'capture-views']) {
    const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
    vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
  }
  const state = { source: 'off', sound: true };
  const capture = scope.Ghost.createCapture(state, () => {}, () => {});
  return {
    state, played, press: capture.action, tick: capture.tick,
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
