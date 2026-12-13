'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

const file = join(__dirname, '..', 'mockups', 'ghosttrap', 'motion.js');
const code = readFileSync(file, 'utf8');
const frame = light => new Uint8Array(320 * 180).fill(light);

function load(browser = {}) {
  const Ghost = {};
  vm.runInNewContext(code, { Ghost, ...browser }, { filename: file });
  return Ghost.motion;
}

const { analyze, demo } = load();

test('The reading counts the changed area. The trail fades without another motion event.', () => {
  const background = frame(100), current = frame(100);
  for (let y = 90; y < 180; y++) current.fill(200, y * 320 + 160, (y+1) * 320);
  const reading = analyze(current, background);
  assert.equal(reading.kind, 'motion');
  assert.equal(reading.level, 25);
  assert.equal(reading.light, 49);
  assert.ok(reading.cells.every((v, i) => v === (i >= 168 && i % 24 >= 12 ? 255 : 0)));
  const next = analyze(current, current, reading.cells);
  assert.equal(next.kind, 'still');
  assert.equal(next.level, 0);
  assert.equal(next.cells.at(-1), 171);
  assert.equal(reading.cells.at(-1), 255);
});

test('The first frame, noise, exposure changes and low light do not cause motion events.', () => {
  const base = frame(100);
  for (const [reading, kind] of [
    [analyze(base), 'still'], [analyze(frame(114), base), 'still'],
    [analyze(frame(200), base), 'light'], [analyze(frame(50), base), 'light'],
    [analyze(frame(8), base), 'dark'],
  ]) {
    assert.equal(reading.level, 0);
    assert.equal(reading.kind, kind);
    assert.ok(reading.cells.every(v => v < 36));
  }
});

test('The test pattern moves to the right. The peak occurs near the middle of the cycle.', () => {
  const middle = demo(1.75, 'motion');
  const center = r => r.cells.reduce((sum, v, i) => sum + i%24 * v, 0) / r.cells.reduce((a,b) => a+b);
  assert.ok(center(demo(1)) < center(middle));
  assert.ok(center(middle) < center(demo(2.5)));
  assert.ok(middle.level >= 25 && middle.level <= 40);
  assert.equal(demo(0).level, 0);
  assert.deepEqual(middle, demo(5.25));
  for (const kind of ['motion', 'light', 'dark', 'still']) {
    const reading = JSON.parse(JSON.stringify(demo(1.75, kind)));
    assert.deepEqual(Object.keys(reading).sort(), ['cells', 'kind', 'level', 'light']);
    assert.equal(reading.kind, kind);
    assert.equal(reading.cells.length, 336);
    assert.ok(reading.cells.every(v => Number.isInteger(v) && v >= 0 && v <= 255));
    if (kind !== 'motion') assert.equal(reading.level, 0);
  }
});

function browser() {
  const track = new EventTarget();
  let stops = 0, timer, options;
  track.stop = () => stops++;
  const stream = { getVideoTracks: () => [track], getTracks: () => [track] };
  const video = { async play() {} };
  const data = new Uint8ClampedArray(320 * 180 * 4).fill(100);
  const ctx = {
    drawImage() {}, clearRect() {}, fillRect() {}, getImageData: () => ({ data }),
    canvas: { getContext: () => ctx },
  };
  const mediaDevices = { getUserMedia(input) { options = input; return stream; } };
  const motion = load({
    navigator: { mediaDevices },
    document: { createElement: tag => tag === 'video' ? video : ctx.canvas },
    setInterval(fn, ms) { timer = { fn, ms }; return 1; },
    clearInterval() { timer = null; },
  });
  return { motion, video, data, stream, track, mediaDevices, stops: () => stops, timer: () => timer, options: () => options };
}

test('Only start requests the camera. A disconnect stops the camera and clears the preview.', async () => {
  const b = browser();
  const { motion, video } = b;
  const ctx = {
    frames: 0, overlays: 0, clears: 0, save() {}, restore() {}, resetTransform() {}, fillRect() {},
    createRadialGradient: () => ({ addColorStop() {} }),
    drawImage(source) {
      if (source === video) this.frames++;
      else {
        assert.equal(this.imageSmoothingEnabled, true);
        assert.equal(source.width, 24);
        assert.equal(source.height, 14);
        this.overlays++;
      }
    },
    clearRect() { this.clears++; },
  };
  const canvas = { width: 480, height: 270, getContext: () => ctx };
  for (const mode of ['trail', 'mask', 'red', 'live', 'raw']) motion.draw(canvas, demo(1), mode);
  assert.equal(ctx.frames, 0);
  assert.equal(b.options(), undefined);
  let ends = 0;
  assert.equal(await motion.start(() => ends++), true);
  assert.equal(b.options().audio, false);
  assert.ok(b.options().video);
  assert.equal(motion.active(), true);
  assert.equal(b.timer().ms, 1000 / 15);
  assert.equal(motion.sample().level, 0);
  b.data.fill(200, 0, b.data.length / 2);
  b.timer().fn();
  assert.equal(motion.sample().level, 50);
  for (const mode of ['trail', 'mask', 'red', 'live', 'raw']) motion.draw(canvas, motion.sample(), mode);
  assert.equal(ctx.frames, 2);
  assert.equal(ctx.overlays, 1);
  b.track.dispatchEvent(new Event('ended'));
  assert.equal(ends, 1);
  assert.equal(ctx.clears, 1);
  assert.equal(motion.active(), false);
  assert.equal(motion.sample(), null);
  assert.equal(video.srcObject, null);
  assert.equal(b.timer(), null);
  assert.equal(b.stops(), 1);
});

test('Only an active color capture can keep the current frame. A grid or stale reading returns no image.', async () => {
  const b = browser();
  const { motion } = b;
  assert(await motion.start());
  const preview = motion.sample();
  assert.equal(motion.snapshot(preview), null);
  motion.recordFrames(true);
  assert.equal(motion.snapshot(preview), null);
  b.timer().fn();
  const reading = motion.sample();
  const pixels = motion.snapshot(reading);
  assert.equal(pixels.byteLength, 160 * 90 * 2);
  assert.equal(pixels[0], (12 << 11) | (25 << 5) | 12);
  assert(!JSON.stringify(reading).includes('data'));
  b.timer().fn();
  assert.equal(motion.snapshot(reading), null);
  motion.recordFrames(false);
  b.timer().fn();
  assert.equal(motion.snapshot(motion.sample()), null);
  motion.stop();
  assert.equal(motion.snapshot(reading), null);
});

test('A late permission grant cannot restart the camera after a stop.', async () => {
  const b = browser();
  let grant;
  b.mediaDevices.getUserMedia = () => new Promise(resolve => { grant = resolve; });
  const pending = b.motion.start();
  b.motion.stop();
  grant(b.stream);
  assert.equal(await pending, false);
  assert.equal(b.stops(), 1);
  assert.equal(b.motion.active(), false);
  assert.equal(b.video.srcObject, undefined);
});

test('An old request cannot stop a new stream. A manual stop does not report a disconnect.', async () => {
  const b = browser(), old = browser();
  let grant, ends = 0;
  b.mediaDevices.getUserMedia = () => new Promise(resolve => { grant = resolve; });
  const pending = b.motion.start();
  b.mediaDevices.getUserMedia = () => b.stream;
  assert.equal(await b.motion.start(() => ends++), true);
  grant(old.stream);
  assert.equal(await pending, false);
  assert.equal(old.stops(), 1);
  assert.equal(b.motion.active(), true);
  b.motion.stop();
  b.motion.stop();
  b.track.dispatchEvent(new Event('ended'));
  assert.equal(ends, 0);
  assert.equal(b.stops(), 1);
});

test('Permission denial and a playback failure leave the camera off.', async () => {
  assert.equal(await load().start(), false);
  const denied = browser();
  denied.mediaDevices.getUserMedia = () => Promise.reject(Error());
  assert.equal(await denied.motion.start(), false);
  const b = browser();
  b.video.play = () => Promise.reject(Error());
  assert.equal(await b.motion.start(), false);
  assert.equal(b.stops(), 1);
  assert.equal(b.video.srcObject, null);
  assert.equal(b.motion.active(), false);
});
