'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

function simulation() {
  const cues = [];
  const clips = [];
  const scope = vm.createContext({
    GhostSound: {
      cue: name => cues.push(name),
      playClip: (seconds, mode) => clips.push([seconds, mode]),
      stop() {},
    },
  });
  scope.window = scope;
  for (const name of ['icons', 'views', 'session']) {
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
  return { s: session.s, press, advance, cues, clips, tools: scope.Ghost.tools };
}

test('Manual tuning stops the automatic sweep. A spike adds a word.', () => {
  const { s, press, advance, cues } = simulation();
  press('up');
  assert.equal(s.freq, 103.8);
  press('sweep');
  advance(525);
  assert.equal(s.word, 'Footsteps');
  assert.equal(s.words[0].freq, s.freq);
  press('down');
  assert.equal(s.sweep, false);
  press('spike');
  assert.equal(s.rank, 5);
  advance(525);
  assert.equal(s.words.length, 4);
  assert.equal(s.word, 'Attic');
  press('zero');
  assert.equal(s.rank, 1);
  assert.deepEqual(cues, []);
});

test('Each tool has a two-part radio call. Closing a call cancels the response.', () => {
  const { s, press, advance, cues, tools } = simulation();
  s.sound = true;
  assert.equal(tools.length, 6);
  for (const { id } of tools) {
    press('tool', id);
    press('call');
    assert.equal(cues.at(-1), 'calling');
    advance(1079);
    assert.ok(s.callAt);
    advance(1);
    assert.equal(s.callAt, 0);
    assert.equal(cues.at(-1), 'received');
    press('continue');
    assert.equal(s.page, 1);
    press('call');
    assert.equal(s.page, 0);
    press('close');
    advance(1100);
    assert.equal(cues.at(-1), 'back');
    assert.equal(s.panel, '');
    assert.equal(s.tool, id);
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
  assert.equal(s.wavs, 3);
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
  press('baseline');
  assert.equal(s.rfState, 'Locked');
  press('spike');
  assert.equal(s.rfState, 'RF change');
  press('antenna');
  assert.equal(s.baseline, false);
  const count = s.wifi;
  press('rescan');
  assert.equal(s.rfState, 'Scanning');
  advance(1600);
  assert.notEqual(s.wifi, count);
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
