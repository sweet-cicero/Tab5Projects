'use strict';

const assert = require('node:assert/strict');
const { readFileSync } = require('node:fs');
const { join } = require('node:path');
const { test } = require('node:test');
const vm = require('node:vm');

const Ghost = {};
const scope = vm.createContext({ Ghost, Blob, TextEncoder, TextDecoder });
for (const name of ['readings', 'archive']) {
  const file = join(__dirname, '..', 'mockups', 'ghosttrap', name + '.js');
  vm.runInContext(readFileSync(file, 'utf8'), scope, { filename: file });
}

const start = Date.parse('2026-12-31T23:59:58.123-03:30');
const trail = Array.from({length:15}, (_,i)=>[i,40,...Array.from({length:336},(_,cell)=>(cell+i)%256)]);
const event = { trail, at: 2, sources: ['sound', 'motion'], peak: 90, saved: true, test: false, clip: true, frame: true };
const run = {
  id: start, start, offset: -210, duration: 3600, elapsed: 3, status: 'interrupted',
  demo: true, audio: true, frames: true, port: 'distance',
  rows: [Ghost.sample(0, 1, false, 'distance'), null, Ghost.sample(2, 1, true, 'distance')],
  events: [event],
};

async function unpack(session) {
  const blob = Ghost.archive(session);
  assert.equal(blob.type, 'application/zip');
  const data = Buffer.from(await blob.arrayBuffer());
  const end = data.length - 22;
  assert.equal(data.readUInt32LE(end), 0x06054b50);
  let at = data.readUInt32LE(end + 16);
  assert.equal(at + data.readUInt32LE(end + 12), end);
  const files = new Map();
  while (at < end) {
    assert.equal(data.readUInt32LE(at), 0x02014b50);
    assert.equal(data.readUInt16LE(at + 10), 0);
    const length = data.readUInt32LE(at + 24);
    const nameSize = data.readUInt16LE(at + 28);
    const name = data.toString('utf8', at + 46, at + 46 + nameSize);
    const local = data.readUInt32LE(at + 42);
    assert.equal(data.readUInt32LE(local), 0x04034b50);
    assert.equal(data.toString('utf8', local + 30, local + 30 + nameSize), name);
    const offset = local + 30 + nameSize + data.readUInt16LE(local + 28);
    files.set(name, data.subarray(offset, offset + length));
    at += 46 + nameSize + data.readUInt16LE(at + 30) + data.readUInt16LE(at + 32);
  }
  assert.equal(at, end);
  assert.equal(files.size, data.readUInt16LE(end + 10));
  return files;
}

function csv(files, name) {
  return files.get(name).toString().trimEnd().split('\r\n').map(line => line.split(','));
}

test('The session keeps local timestamps across midnight. Gaps have no readings.', async () => {
  const files = await unpack(run);
  assert.equal(files.get('session.json').toString(), JSON.stringify(run));
  assert.match(files.get('README.txt').toString(), /simulator/);
  const [fields, first, gap, last] = csv(files, 'readings.csv');
  assert.equal(fields.at(-1), 'port_a_distance_m');
  assert.equal(first[0], '2026-12-31T23:59:58.123-03:30');
  assert.deepEqual(gap.slice(0, 3), ['2026-12-31T23:59:59.123-03:30', '1', 'gap']);
  assert.deepEqual(gap.slice(3), Array(10).fill(''));
  assert.deepEqual(last.slice(0, 3), ['2027-01-01T00:00:00.123-03:30', '2', 'ok']);
  assert.deepEqual(last.slice(3).map(Number), Array.from(run.rows[2]));
  const [, hit] = csv(files, 'events.csv');
  assert.deepEqual(hit.slice(0, 6), [last[0], '2', 'sound|motion', '90', 'true', 'false']);
});

test('The media files use the event samples and the motion test chart.', async () => {
  const files = await unpack(run);
  const [, hit] = csv(files, 'events.csv');
  const wav = files.get(hit[6]);
  assert.equal(wav.toString('ascii', 0, 4), 'RIFF');
  assert.equal(wav.toString('ascii', 8, 12), 'WAVE');
  assert.equal(wav.readUInt16LE(22), 1);
  assert.equal(wav.readUInt32LE(24), 16000);
  assert.equal(wav.readUInt16LE(34), 16);
  assert.equal(wav.length, 44 + 5 * 16000 * 2);
  for (const i of [0, 300, 31111, 32345, 79999]) {
    const sample = Ghost.clipSample(i / 16000, event);
    assert.ok(Math.abs(wav.readInt16LE(44 + i * 2) / 32768 - sample) < 1 / 32768);
  }
  const bmp = files.get(hit[7]);
  assert.equal(bmp.toString('ascii', 0, 2), 'BM');
  assert.equal(bmp.readUInt32LE(18), 640);
  assert.equal(bmp.readUInt32LE(22), 360);
  assert.equal(bmp.readUInt16LE(28), 8);
  for (const [x, y] of [[0, 0], [31, 28], [639, 359]]) {
    const pixel = bmp[bmp.readUInt32LE(10) + (359 - y) * 640 + x];
    assert.equal(pixel, Ghost.framePixel(x, y, event));
    assert.equal(bmp.readUInt32LE(54 + 4 * pixel), pixel * 0x010101);
  }
});

test('A session without media or Port A omits the corresponding files and readings.', async () => {
  const files = await unpack({
    ...run, offset: 345, port: 'none', audio: false, frames: false,
    rows: [Ghost.sample(0)], elapsed: 1, events: [],
  });
  assert.equal(files.size, 4);
  assert.equal(csv(files, 'events.csv').length, 1);
  const [fields, first] = csv(files, 'readings.csv');
  assert.equal(first[0], '2027-01-01T09:14:58.123+05:45');
  assert.equal(fields.at(-1), 'ble_count');
  assert.equal(first.length, fields.length);
});

test('Open log reads the ZIP file or a plain JSON file. It rejects a damaged ZIP record.', async () => {
  const bytes = new Uint8Array(await Ghost.archive(run).arrayBuffer());
  assert.equal(await Ghost.openLog(new Blob([bytes])), JSON.stringify(run));
  assert.equal(await Ghost.openLog(new Blob([JSON.stringify(run)])), JSON.stringify(run));
  const at = Buffer.from(bytes).indexOf('{"id"');
  assert(at > 0);
  bytes[at+2] ^= 1;
  await assert.rejects(Ghost.openLog(new Blob([bytes])));
  await assert.rejects(Ghost.openLog(new Blob([bytes.slice(0,24)])));
});

test('The local camera CSV contains only measured motion and brightness.', async () => {
  const files = await unpack({...run,camera:true,frames:false,audio:false,port:'none',demo:false,
    rows:[[0,61],[22,61],null],events:[]});
  const [fields,first,second] = csv(files,'readings.csv');
  assert.deepEqual(fields.slice(3),['motion_percent','brightness_percent']);
  assert.deepEqual(first.slice(3),['0','61']);
  assert.deepEqual(second.slice(3),['22','61']);
  assert.equal(files.size,4);
});
