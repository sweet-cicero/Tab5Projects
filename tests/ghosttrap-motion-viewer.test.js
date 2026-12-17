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

const partSteps = 54000;
const recordSize = 29184;

// Model a multi-hour clip without allocating the whole recording.
function part(number, steps, change = () => {}, extra = 0) {
  const header = Buffer.alloc(512);
  header.write('GTC2');
  header.writeUInt32LE(41, 4);
  header.writeUInt32LE(231, 8);
  header.writeUInt32LE(0x99887766, 12);
  [160, 90, 15, 9].forEach((v, i) => header.writeUInt16LE(v, 16 + i * 2));
  header.writeUInt32LE(number * partSteps, 24);
  seal(header);
  const slices = [];
  return {
    header, slices, name: '00231.RG' + (number || 'B'), size: 512 + recordSize * steps + extra,
    slice(start, end) {
      slices.push([start, end]);
      assert.ok(end - start <= header.readUInt16LE(20) * recordSize);
      if (!start) return new Blob([header]);
      const first = number * partSteps + (start - 512) / recordSize;
      const batch = Buffer.alloc(end - start);
      for (let offset = 0; offset < batch.length; offset += recordSize) {
        const frame = batch.subarray(offset, offset + recordSize);
        const index = first + offset / recordSize;
        frame.writeUInt32LE(index);
        frame.writeUInt32LE(3, 4);
        frame[8] = 255;
        frame[344] = 12;
        frame[345] = 43;
        frame.writeUInt16LE(0x07e0, 380);
        frame.writeUInt16LE(index & 0xffff, 380 + frameBytes - 2);
        seal(frame);
        change(frame, index);
      }
      return new Blob([batch]);
    },
  };
}

test('The viewer reads 30 fps clips across a second boundary.', async () => {
  const file = part(0, 90);
  file.header.writeUInt16LE(30, 20);
  file.header.writeUInt16LE(60, 22);
  seal(file.header);
  const clip = await Motion.open([file]);
  assert.equal(clip.fps, 30);
  assert.equal(clip.trigger, 60);
  assert.equal((await clip.read(31)).view.getUint16(28798, true), 31);
});

test('The viewer buffers GTC2 records, checks their absolute times and reads embedded trails.', async () => {
  const file = part(0, 77);
  const clip = await Motion.open([file]);
  assert.equal(clip.steps, 77);
  assert.equal(clip.trigger, 9);
  assert.equal(clip.second, 231);
  assert.equal(clip.session, 41);
  assert.deepEqual(file.slices, [[0, 512]]);
  const frame = await clip.read(0, true);
  assert.equal(frame.grid.motion, 12);
  assert.equal(frame.grid.light, 43);
  const pixels = image();
  assert.equal(Motion.drawFrame(frame, pixels, true), true);
  assert.ok(pixels[0] > 0 && pixels[1] > 200);
  Motion.drawFrame(frame, pixels, false);
  assert.deepEqual([...pixels.slice(0, 4)], [0, 255, 0, 255]);
  assert.equal(file.slices.length, 3);
  await clip.read(15);
  assert.equal(file.slices.length, 3);
  assert.equal((await clip.read(76)).view.getUint16(28798, true), 76);
  await assert.rejects(clip.read(77), /frame number/);
  await assert.rejects(clip.read(-1), /frame number/);
});

test('GTC2 gaps never replace a camera image with a grid. Damaged records do not affect later frames.', async () => {
  const file = part(0, 42, (record, i) => {
    if (i === 1) record[4] = 1;
    if (i === 2) record[4] = 2;
    if (i >= 3 && i <= 16) record[4] = 0;
    if (i === 17) record[0] = 1;
    if (i === 18) record[4] = 4;
    if (i === 19) record[344] = 101;
    seal(record);
    if (i === 20) record[380] ^= 1;
  });
  const clip = await Motion.open([file]);
  const pixels = image();
  const color = await clip.read(1);
  assert.equal(color.grid, null);
  assert.ok(Motion.drawFrame(color, pixels, true));
  const gap = await clip.read(2);
  assert.equal(gap.view, null);
  assert.equal(gap.grid.motion, 12);
  assert.equal(Motion.drawFrame(gap, pixels, true), false);
  assert.deepEqual([...pixels.slice(0, 4)], [0, 255, 0, 255]);
  assert.equal((await clip.read(15)).previous.getUint16(28798, true), 1);
  assert.match((await clip.read(17)).error, /header/);
  assert.match((await clip.read(18)).error, /header/);
  assert.match((await clip.read(19)).error, /readings/);
  const damaged = await clip.read(20);
  assert.match(damaged.error, /checksum/);
  assert.equal(Motion.drawFrame(damaged, pixels, true), false);
  assert.ok(pixels.every(v => !v));
  assert.equal(Motion.drawFrame(await clip.read(21), pixels, true), true);
});

test('One-hour parts join in order. Missing parts leave the earlier recording available.', async () => {
  const parts = Array.from({length: 9}, (_, i) => part(i, i === 8 ? 5 : partSteps));
  const first = await Motion.open([parts[0]]);
  assert.equal(first.steps, partSteps);
  assert.match(first.notice, /RG1/);
  const partial = await Motion.open([parts[0], parts[2]]);
  assert.equal(partial.steps, partSteps);
  assert.match(partial.notice, /missing/);
  const clip = await Motion.open([...parts].reverse());
  assert.equal(clip.steps, 8 * partSteps + 5);
  assert.equal((await clip.read(partSteps)).view.getUint16(28798, true), partSteps);
  assert.equal((await clip.read(clip.steps - 1)).view.getUint16(28798, true), (clip.steps - 1) & 0xffff);
  assert.equal(parts[4].slices.length, 1);
  const interrupted = await Motion.open([part(0, 25, undefined, 53)]);
  assert.equal(interrupted.steps, 25);
  assert.match(interrupted.notice, /incomplete/);
});

test('The viewer rejects damaged headers, invalid parts and different recording IDs.', async () => {
  const base = part(0, partSteps);
  await assert.rejects(Motion.open([part(1, 3)]), /one .RGB/);
  await assert.rejects(Motion.open([base, part(1, 3), part(1, 3)]), /same name/);
  await assert.rejects(Motion.open([part(0, 0)]), /invalid size/);
  await assert.rejects(Motion.open([part(0, partSteps + 1)]), /invalid size/);
  const damaged = part(0, 2);
  damaged.header[22] = 31;
  await assert.rejects(Motion.open([damaged]), /checksum/);
  for (const offset of [16, 18, 20, 22, 24, 28, 507]) {
    const file = part(0, 2);
    file.header[offset] = 31;
    seal(file.header);
    await assert.rejects(Motion.open([file]), /header/);
  }
  for (const offset of [4, 8, 12, 22]) {
    const other = part(1, 5);
    other.header[offset] ^= 1;
    seal(other.header);
    await assert.rejects(Motion.open([base, other]), /does not match/);
  }
});

function sealCsvLine(body) {
  let crc = -1;
  for (const byte of Buffer.from(body, 'utf8')) {
    crc ^= byte;
    for (let i = 0; i < 8; i++) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  return body + ',' + (~crc >>> 0).toString(16).padStart(8, '0') + '\n';
}

test('Standalone .GRD files (60-step 15 fps and legacy GT1 15-step 4 fps) open and render without an RGB file.', async () => {
  const grd60 = gridFile(full);
  const file60 = {
    name: '00610.GRD',
    webkitRelativePath: 'GT/00000007/M01/00610.GRD',
    size: grd60.length,
    async arrayBuffer() { return grd60.buffer.slice(grd60.byteOffset, grd60.byteOffset + grd60.byteLength); },
  };
  const clip60 = await Motion.open([file60]);
  assert.equal(clip60.gridOnly, true);
  assert.equal(clip60.session, 7);
  assert.equal(clip60.second, 610);
  assert.equal(clip60.steps, 60);
  assert.equal(clip60.fps, 15);
  assert.equal(clip60.trigger, 30);
  const pixels = image();
  assert.equal(Motion.draw(clip60, 0, pixels, clip60.grid), true);
  assert.ok(pixels.some((v, idx) => idx % 4 < 3 && v > 40));

  // Legacy GT1 15-step 4 fps .GRD (5,076 bytes).
  const legacy = Buffer.alloc(15 * 338 + 6);
  legacy[7 * 338] = 200;
  legacy[7 * 338 + 336] = 29;
  legacy[7 * 338 + 337] = 48;
  legacy.writeUInt16LE(1 << 7, 15 * 338);
  seal(legacy);
  const clip15 = Motion.openGRD(legacy.buffer.slice(legacy.byteOffset, legacy.byteOffset + legacy.byteLength), {
    name: '00042.GRD', path: '00000001/00042.GRD',
  });
  assert.equal(clip15.steps, 15);
  assert.equal(clip15.fps, 4);
  assert.equal(clip15.trigger, 7);
  assert.equal(clip15.session, 1);
  assert.equal(clip15.second, 42);
  assert.equal(Motion.draw(clip15, 0, pixels, clip15.grid), false);
  assert.equal(Motion.draw(clip15, 7, pixels, clip15.grid), true);
});

test('GTC2 reader evicts rejected slice promises from cache and holds camera frame + trail across > 1.0 s pauses.', async () => {
  let failSecondZero = true;
  const basePart = part(0, 60, (rec, i) => {
    // Step 2 has a red pixel and active trail; steps 3..50 (3.2 s pause!) have no camera image (flags = 0).
    if (i === 2) {
      rec.writeUInt32LE(3, 4);
      rec[8] = 240;
      rec[344] = 35;
      rec[345] = 60;
      rec.writeUInt16LE(0xf800, 380);
    } else if (i >= 3 && i <= 50) {
      rec.writeUInt32LE(0, 4);
    }
    seal(rec);
  });
  const flakyFile = {
    ...basePart,
    slice(start, end) {
      if (start > 0 && failSecondZero) {
        return { arrayBuffer: () => Promise.reject(new Error('Transient SD read glitch')) };
      }
      return basePart.slice(start, end);
    },
  };
  const clip = await Motion.open([flakyFile]);
  await assert.rejects(clip.read(2), /Transient SD read glitch/);
  // Cache must not be poisoned by the rejected promise!
  failSecondZero = false;
  const frame2 = await clip.read(2);
  assert.ok(frame2.view);

  // Jump directly to step 45 (2.87 s after step 2 -> > 1.0 s pause!) and verify frame + trail + previousStep hold.
  const held45 = await clip.read(45);
  assert.equal(held45.view, null);
  assert.ok(held45.previous);
  assert.equal(held45.previousStep, 2);
  assert.ok(held45.previousGrids?.at(-1));
  const withTrails = image();
  const withoutTrails = image();
  assert.equal(Motion.drawFrame(held45, withTrails, true), false);
  assert.equal(Motion.drawFrame(held45, withoutTrails, false), false);
  // Base pixel is red (255, 0, 0), and held trail tints green/blue channels > 0 when trails=true.
  assert.deepEqual([...withoutTrails.slice(0, 4)], [255, 0, 0, 255]);
  assert.ok(withTrails[1] > 20);
});

test('Motion viewer UI controller awaits concurrent show()/load() reads and navigates GT3 hunt folders.', async () => {
  const controllerCode = html.match(/<script id="controller">([\s\S]*?)<\/script>/)[1];

  function makeElement(id = '') {
    const listeners = new Map();
    const classes = new Set();
    const attrs = new Map();
    return {
      id,
      hidden: false,
      disabled: false,
      checked: false,
      value: '0',
      min: '0',
      max: '1',
      textContent: '',
      className: '',
      children: [],
      parentElement: { classList: { add() {}, remove() {}, toggle() {} } },
      style: { setProperty() {} },
      classList: {
        add: c => classes.add(c),
        remove: c => classes.delete(c),
        toggle: (c, force) => {
          const on = force === undefined ? !classes.has(c) : Boolean(force);
          if (on) classes.add(c); else classes.delete(c);
          return on;
        },
        contains: c => classes.has(c),
      },
      setAttribute: (k, v) => attrs.set(k, String(v)),
      getAttribute: k => attrs.get(k) ?? null,
      addEventListener: (ev, fn) => {
        if (!listeners.has(ev)) listeners.set(ev, []);
        listeners.get(ev).push(fn);
      },
      dispatch(ev, detail = {}) {
        for (const fn of (listeners.get(ev) || [])) fn({ target: this, ...detail });
      },
      append(...nodes) { this.children.push(...nodes); },
      replaceChildren(...nodes) { this.children = [...nodes]; },
      focus() {},
      click() { this.dispatch('click'); },
      getContext: () => ({
        createImageData: (w, h) => ({ data: new Uint8ClampedArray(w * h * 4) }),
        putImageData(img) { this.lastPixels = Uint8ClampedArray.from(img.data); },
      }),
    };
  }

  const elements = new Map();
  const getEl = id => {
    if (!elements.has(id)) elements.set(id, makeElement(id));
    return elements.get(id);
  };
  for (const id of [
    'picture', 'prompt', 'message', 'hint', 'file', 'time', 'slots', 'slider', 'mark', 'end',
    'play', 'stop', 'trigger', 'gaps', 'notice', 'hunt', 'hunt-count', 'hunt-session', 'hunt-meta',
    'prev-finding', 'next-finding', 'finding-list', 'session', 'second', 'frameLabel', 'frames',
    'offset', 'motion', 'light', 'add', 'trails', 'grid', 'error', 'open-folder', 'open', 'folder', 'rgb', 'grd',
  ]) getEl(id);

  const doc = {
    hidden: false,
    body: {},
    activeElement: {},
    getElementById: getEl,
    createElement: tag => makeElement(tag),
    addEventListener() {},
  };
  const uiScope = vm.createContext({
    Motion,
    document: doc,
    DOMException: class DOMException extends Error {},
    performance: { now: () => 0 },
    requestAnimationFrame: () => 1,
    cancelAnimationFrame() {},
  });
  vm.runInContext(controllerCode + '\nthis.__ui = { load, show, selectHuntFinding };', uiScope, { filename: file });

  // 1. Test show() / load() concurrency when an earlier slow slice read is still in flight.
  let releaseSlow;
  const slowGate = new Promise(resolve => { releaseSlow = resolve; });
  const slowClip = part(0, 30);
  const origSlice = slowClip.slice.bind(slowClip);
  let delayReads = false;
  slowClip.slice = (start, end) => {
    const blob = origSlice(start, end);
    if (start > 0 && delayReads) {
      return { arrayBuffer: async () => { await slowGate; return blob.arrayBuffer(); } };
    }
    return blob;
  };
  await uiScope.__ui.load([slowClip], 'rgb');
  delayReads = true;
  const inFlightSeek = uiScope.__ui.show(1.2); // Starts reading second 1 while gated!

  // Open a standalone .GRD while reading === true! load() MUST wait until the .GRD's frame 0 is painted.
  const grdBytes = gridFile(full);
  const grdObj = {
    name: '00120.GRD',
    webkitRelativePath: 'GT/00000009/M00/00120.GRD',
    size: grdBytes.length,
    async arrayBuffer() { return grdBytes.buffer.slice(grdBytes.byteOffset, grdBytes.byteOffset + grdBytes.byteLength); },
  };
  let loadFinished = false;
  const loadPromise = uiScope.__ui.load([grdObj], 'rgb').then(() => { loadFinished = true; });
  await Promise.resolve();
  assert.equal(loadFinished, false);
  releaseSlow();
  await Promise.all([inFlightSeek, loadPromise]);
  assert.equal(loadFinished, true);
  assert.equal(getEl('file').textContent, '00120.GRD');
  assert.equal(getEl('session').textContent, '00000009');
  assert.equal(getEl('second').textContent, 120);
  assert.equal(getEl('play').disabled, false);

  // 2. Test opening a Tab5 GT3 22-column (with emf_mG) hunt folder and stepping through findings.
  const cols22 = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n';
  const csvText =
    sealCsvLine('GT3,12,60,2026-10-31 22:00:00,15,45,10,6,8') +
    cols22 +
    sealCsvLine('0,260,260,0,0,24,55,0,0,0,0,50,1,0,0,1,0,0,0,0,85') +
    sealCsvLine('1,4,4,0,0,31,52,0,0,0,0,62,1,0,0,2,0,0,0,0,0') +
    'END\n';
  const logFile = {
    name: 'LOG.CSV',
    webkitRelativePath: 'GT/00000012/LOG.CSV',
    size: csvText.length,
    async text() { return csvText; },
  };
  const grd0 = { ...grdObj, name: '00000.GRD', webkitRelativePath: 'GT/00000012/M00/00000.GRD' };
  const rgb1 = { ...part(0, 35), name: '00001.RGB', webkitRelativePath: 'GT/00000012/M00/00001.RGB' };
  await uiScope.__ui.load([logFile, grd0, rgb1], 'folder');
  assert.equal(getEl('hunt').hidden, false);
  assert.equal(getEl('finding-list').children.length, 2);
  assert.equal(getEl('second').textContent, 0);
  getEl('next-finding').click();
  // Wait for async selectHuntFinding to complete.
  await new Promise(r => setTimeout(r, 20));
  assert.equal(getEl('file').textContent, '00001.RGB');
  assert.equal(getEl('prev-finding').disabled, false);
});
