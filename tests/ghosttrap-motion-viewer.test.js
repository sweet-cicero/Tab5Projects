'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

const file = join(__dirname, '..', 'tools', 'motion-viewer.html');
const html = readFileSync(file, 'utf8');
const code = html.match(/<script id="decoder">([\s\S]*?)<\/script>/)[1];
const Motion = vm.runInNewContext(code + '\nMotion', {}, { filename: file });
const full = (1n << 60n) - 1n;
const frameBytes = 28800;
const image = () => new Uint8ClampedArray(160 * 90 * 4);

function seal(data) {
  // Use a separate CRC implementation to check the table in the viewer.
  let crc = -1;
  for (const byte of data.subarray(0, -4)) {
    crc ^= byte;
    for (let i = 0; i < 8; ++i) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  data.writeUInt32LE(~crc >>> 0, data.length - 4);
  return data;
}

function recording(mask, grid) {
  const count = mask.toString(2).replaceAll('0', '').length;
  const data = Buffer.alloc(36 + count * frameBytes);
  data.write('RGB1');
  data.writeUInt32LE(128, 4);
  data.writeUInt32LE(513, 8);
  if (grid) data.writeUInt32LE(grid.readUInt32LE(20288), 12);
  [160, 90, 15, 60].forEach((value, i) => data.writeUInt16LE(value, 16 + i * 2));
  data.writeBigUInt64LE(mask, 24);
  return seal(data);
}

function gridFile(mask) {
  const grid = Buffer.alloc(20292);
  grid.writeBigUInt64LE(mask, 20280);
  grid[0] = 255;
  grid[336] = 24;
  grid[337] = 55;
  return seal(grid);
}

test('The viewer reads all 60 frames in four seconds. The trigger occurs at two seconds.', () => {
  const data = recording(full);
  assert.equal(data.length, Motion.maxRGB);
  const clip = Motion.readRGB(data.buffer);
  assert.equal(clip.session, 128);
  assert.equal(clip.second, 513);
  assert.equal(clip.count, 60);
  assert.equal(clip.frames.length / Motion.fps, 4);
  assert.equal(Motion.trigger / Motion.fps, 2);
  assert.equal(clip.frames.at(-1), 32 + 59 * frameBytes);
});

test('Sparse RGB565 frames keep their times, colors and row order. A gap clears the previous frame.', () => {
  const data = recording(1n | (1n << 30n) | (1n << 59n));
  data.writeUInt16LE(0xf800, 32);
  data.writeUInt16LE(0x07e0, 34);
  data.writeUInt16LE(0x001f, 32 + 160 * 2);
  data.writeUInt16LE(0xffff, 32 + frameBytes);
  data.writeUInt16LE(0x8410, data.length - 6);
  const clip = Motion.readRGB(seal(data).buffer);
  const pixels = image();
  assert.equal(clip.count, 3);
  assert.equal(Motion.draw(clip, 0, pixels), true);
  assert.deepEqual([...pixels.slice(0, 8)], [255, 0, 0, 255, 0, 255, 0, 255]);
  assert.deepEqual([...pixels.slice(640, 644)], [0, 0, 255, 255]);
  assert.equal(Motion.draw(clip, 1, pixels), false);
  assert.ok(pixels.every(value => !value));
  assert.equal(Motion.draw(clip, 30, pixels), true);
  assert.deepEqual([...pixels.slice(0, 4)], [255, 255, 255, 255]);
  assert.equal(Motion.draw(clip, 59, pixels), true);
  assert.deepEqual([...pixels.slice(-4)], [132, 130, 132, 255]);
});

test('The viewer rejects invalid RGB headers, sizes, frame lists and checksums.', () => {
  const data = recording(1n);
  const read = bytes => Motion.readRGB(bytes.buffer);
  for (const index of [0, 16, 18, 20, 22, 32, data.length - 1]) {
    const changed = Buffer.alloc(data.length);
    changed.set(data);
    changed[index] ^= 1;
    assert.throws(() => read(changed), index === 0 ? /RGB1/ : index < 32 ? /160 × 90/ : /checksum/);
  }
  assert.throws(() => read(Buffer.alloc(0)), /RGB1/);
  assert.throws(() => read(Buffer.alloc(Motion.maxRGB + 1)), /RGB1/);
  assert.throws(() => Motion.readRGB(data.buffer.slice(0, -1)), /size/);
  const padded = Buffer.alloc(data.length + 1);
  padded.set(data);
  assert.throws(() => read(padded), /size/);
  assert.throws(() => read(recording(0n)), /frame list/);
  assert.throws(() => read(recording(1n << 60n)), /frame list/);
});

test('Trails show current and earlier changes. A time jump rebuilds the trail from the grid.', () => {
  const data = gridFile(full);
  const clip = Motion.readRGB(recording(1n | 2n | (1n << 13n), data).buffer);
  const grid = Motion.readGRD(data.buffer, clip);
  const pixels = image();
  assert.equal(grid[0].motion, 24);
  assert.equal(grid[0].light, 55);
  Motion.draw(clip, 1, pixels, grid);
  const past = pixels.slice();
  assert.ok(pixels[2] > pixels[1] && pixels[1] > pixels[0]);
  Motion.draw(clip, 13, pixels, grid);
  assert.deepEqual([...pixels.slice(0, 4)], [0, 0, 0, 255]);
  Motion.draw(clip, 0, pixels, grid);
  assert.ok(pixels[0] > pixels[1] && pixels[1] > pixels[2]);
  assert.deepEqual([...pixels.slice(-4)], [0, 0, 0, 255]);
  Motion.draw(clip, 1, pixels, grid);
  assert.deepEqual(pixels, past);
  Motion.draw(clip, 1, pixels);
  assert.deepEqual([...pixels.slice(0, 4)], [0, 0, 0, 255]);
});

test('The grid must pass its checksum and match the recording. It must cover each camera frame.', () => {
  const pair = grid => Motion.readGRD(grid.buffer, Motion.readRGB(recording(1n, grid).buffer));
  const grid = gridFile(1n);
  assert.equal(pair(grid)[1], null);
  const clip = Motion.readRGB(recording(1n, grid).buffer);
  assert.throws(() => Motion.readGRD(grid.buffer.slice(0, -1), clip), /GRD/);
  assert.throws(() => pair(gridFile(2n)), /does not match/);
  assert.throws(() => pair(gridFile(1n << 60n)), /frame list/);
  assert.throws(() => pair(gridFile(0n)), /frame list/);
  grid[1] = 1;
  assert.throws(() => Motion.readGRD(grid.buffer, clip), /checksum/);
  assert.throws(() => Motion.readGRD(seal(grid).buffer, clip), /does not match/);
  for (const index of [336, 337]) {
    const invalid = gridFile(1n);
    invalid[index] = 101;
    assert.throws(() => pair(seal(invalid)), /invalid readings/);
  }
});
