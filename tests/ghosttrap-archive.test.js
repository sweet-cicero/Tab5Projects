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
  assert.equal(bmp.length, 54 + 640 * 360 * 3);
  assert.equal(bmp.readUInt32LE(10), 54);
  assert.equal(bmp.readUInt32LE(18), 640);
  assert.equal(bmp.readUInt32LE(22), 360);
  assert.equal(bmp.readUInt16LE(28), 24);
  for (const [x, y] of [[0, 0], [31, 28], [639, 359]]) {
    const pixel = Ghost.framePixel(x, y, event);
    const offset = 54 + ((359 - y) * 640 + x) * 3;
    assert.deepEqual([bmp[offset], bmp[offset + 1], bmp[offset + 2]], [pixel, pixel, pixel]);
  }
  const grdName = [...files.keys()].find(k => k.endsWith('.grd'));
  assert.ok(grdName);
  const grd = files.get(grdName);
  assert.equal(grd.length, 20292);
  const decodedGrd = Ghost.decodeGrd(grd.buffer.slice(grd.byteOffset, grd.byteOffset + grd.byteLength));
  assert.equal(decodedGrd.steps, 60);
  assert.equal(decodedGrd.fps, 15);
  assert.equal(decodedGrd.trigger, 30);
  assert.equal(decodedGrd.trail[30][0], trail[7][0]);
  assert.equal(decodedGrd.trail[30][2], trail[7][2]);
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
  assert.equal(second.slice(3)[1],'61');
  assert.equal(files.size,4);
});

function sealCsv(body) {
  let crc = -1;
  for (const byte of Buffer.from(body, 'utf8')) {
    crc ^= byte;
    for (let i = 0; i < 8; i++) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  return body + ',' + (~crc >>> 0).toString(16).padStart(8, '0') + '\n';
}

function sealBin(buf) {
  let crc = -1;
  for (const byte of buf.subarray(0, -4)) {
    crc ^= byte;
    for (let i = 0; i < 8; i++) crc = crc & 1 ? (crc >>> 1) ^ 0xedb88320 : crc >>> 1;
  }
  buf.writeUInt32LE(~crc >>> 0, buf.length - 4);
  return buf;
}

function mockFile(relPath, bytes) {
  const buf = typeof bytes === 'string' ? Buffer.from(bytes, 'utf8') : Buffer.from(bytes);
  return {
    name: relPath.split('/').pop(),
    webkitRelativePath: relPath,
    size: buf.length,
    slice(start = 0, end = buf.length) {
      const sub = buf.subarray(start, end);
      return {
        async arrayBuffer() { return sub.buffer.slice(sub.byteOffset, sub.byteOffset + sub.byteLength); },
        async text() { return sub.toString('utf8'); },
      };
    },
    async arrayBuffer() { return buf.buffer.slice(buf.byteOffset, buf.byteOffset + buf.byteLength); },
    async text() { return buf.toString('utf8'); },
  };
}

test('Tab5 LOG.CSV parser decodes 21-col GT3, 22-col GT3 with emf_mG, interrupted logs, and STARS.TXT.', () => {
  const cols21 = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,cool_C10,warm_C10,spot_C10,distance_mm,crc32\n';
  const cols22 = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n';

  const gt3Legacy =
    sealCsv('GT3,7,60,2026-10-31 22:00:00,15,45,10,6,8') +
    cols21 +
    sealCsv('0,133,133,685,0,24,52,0,0,0,0,76,1,1,1,1,0,0,0,550') +
    'END\n';
  const parsed21 = Ghost.parseTab5Log(gt3Legacy, { expectedId: 7, stars: new Set([0]) });
  assert.equal(parsed21.status, 'complete');
  assert.equal(parsed21.elapsed, 1);
  assert.equal(parsed21.events.length, 1);
  assert.equal(parsed21.events[0].saved, true);
  assert.deepEqual(Array.from(parsed21.events[0].tab5Labels), ['Sound', 'Motion', 'Doorway tripwire']);
  assert.equal(parsed21.tab5Rows[0].distanceMm, 550);

  // 22-col GT3 with Emf = 256 and interrupted missing END + corrupt partial trailing line.
  const gt3Emf =
    sealCsv('GT3,8,0,2026-10-31 23:15:00,15,45,10,6,8') +
    cols22 +
    sealCsv('0,7,0,410,4,2,48,0,0,0,0,5,0,0,0,0,0,0,0,0,0') +
    sealCsv('1,260,260,0,0,31,50,0,0,0,0,64,1,0,0,1,0,0,0,0,145') +
    '2,260,0,0,0,broken_power_loss_row';
  const parsed22 = Ghost.parseTab5Log(gt3Emf);
  assert.equal(parsed22.status, 'interrupted');
  assert.equal(parsed22.elapsed, 2);
  assert.equal(parsed22.port, 'magnetic');
  assert.equal(parsed22.events.length, 1);
  assert.equal(parsed22.events[0].at, 1);
  assert.deepEqual(Array.from(parsed22.events[0].tab5Labels), ['Motion', 'EMF meter']);
  assert.equal(parsed22.tab5Rows[1].emfMg, 145);
});

test('Tab5 microSD folder import links M00..M47 BMP, WAV, 60-step GRD, GTC2 RGB, and root EVP/EVID files.', async () => {
  const cols22 = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n';
  const logRows = [sealCsv('GT3,7,1200,2026-10-31 22:00:00,15,45,10,6,8'), cols22];
  for (let s = 0; s <= 610; s++) {
    const hit = s === 610;
    logRows.push(sealCsv(`${s},263,${hit ? 261 : 0},${hit ? 710 : 390},5,${hit ? 34 : 1},55,0,0,0,0,${hit ? 88 : 4},${hit ? 1 : 0},${hit ? 1 : 0},${hit ? 1 : 0},${hit ? 1 : 0},0,0,0,0,${hit ? 92 : 12}`));
  }
  logRows.push('END\n');

  const bmpBuf = Buffer.alloc(54 + 640 * 360 * 3);
  bmpBuf.write('BM');
  bmpBuf.writeUInt32LE(bmpBuf.length, 2);
  bmpBuf.writeUInt32LE(54, 10);
  bmpBuf.writeUInt32LE(40, 14);
  bmpBuf.writeInt32LE(640, 18);
  bmpBuf.writeInt32LE(360, 22);
  bmpBuf.writeUInt16LE(1, 26);
  bmpBuf.writeUInt16LE(24, 28);
  const topLeftBottomUp = 54 + 359 * 640 * 3;
  bmpBuf[topLeftBottomUp] = 30;
  bmpBuf[topLeftBottomUp + 1] = 140;
  bmpBuf[topLeftBottomUp + 2] = 250;

  const evidBuf = Buffer.from(bmpBuf);
  evidBuf.writeInt32LE(-360, 22);
  evidBuf[54] = 10; evidBuf[55] = 200; evidBuf[56] = 90;

  const wavSamples = 1600;
  const wavBuf = Buffer.alloc(44 + wavSamples * 2);
  wavBuf.write('RIFF', 0);
  wavBuf.writeUInt32LE(wavBuf.length - 8, 4);
  wavBuf.write('WAVEfmt ', 8);
  wavBuf.writeUInt32LE(16, 16);
  wavBuf.writeUInt16LE(1, 20);
  wavBuf.writeUInt16LE(1, 22);
  wavBuf.writeUInt32LE(16000, 24);
  wavBuf.writeUInt32LE(32000, 28);
  wavBuf.writeUInt16LE(2, 32);
  wavBuf.writeUInt16LE(16, 34);
  wavBuf.write('data', 36);
  wavBuf.writeUInt32LE(wavSamples * 2, 40);
  wavBuf.writeInt16LE(16384, 44);

  const grdBuf = Buffer.alloc(20292);
  grdBuf[30 * 338] = 220;
  grdBuf[30 * 338 + 336] = 34;
  grdBuf[30 * 338 + 337] = 55;
  grdBuf.writeBigUInt64LE((1n << 60n) - 1n, 20280);
  sealBin(grdBuf);
  const gridCrc = grdBuf.readUInt32LE(20288);

  const gtcHeader = Buffer.alloc(512);
  gtcHeader.write('GTC2', 0);
  gtcHeader.writeUInt32LE(7, 4);
  gtcHeader.writeUInt32LE(610, 8);
  gtcHeader.writeUInt32LE(gridCrc, 12);
  [160, 90, 15, 1].forEach((v, i) => gtcHeader.writeUInt16LE(v, 16 + i * 2));
  gtcHeader.writeUInt32LE(0, 24);
  sealBin(gtcHeader);
  const gtcBody = Buffer.alloc(3 * 29184);
  for (let i = 0; i < 3; i++) {
    const rec = gtcBody.subarray(i * 29184, (i + 1) * 29184);
    rec.writeUInt32LE(i, 0);
    rec.writeUInt32LE(3, 4);
    rec[8] = 180;
    rec[344] = 34;
    rec[345] = 55;
    rec.writeUInt16LE(0xf800, 380);
    sealBin(rec);
  }
  const gtcBuf = Buffer.concat([gtcHeader, gtcBody]);

  const folder = [
    mockFile('sdcard/GT/00000007/LOG.CSV', logRows.join('')),
    mockFile('sdcard/GT/00000007/STARS.TXT', '610\n'),
    mockFile('sdcard/GT/00000007/M01/00610.BMP', bmpBuf),
    mockFile('sdcard/GT/00000007/M01/00610.WAV', wavBuf),
    mockFile('sdcard/GT/00000007/M01/00610.GRD', grdBuf),
    mockFile('sdcard/GT/00000007/M01/00610.RGB', gtcBuf),
    mockFile('sdcard/EVP_0001.WAV', wavBuf),
    mockFile('sdcard/EVID_0001.BMP', evidBuf),
  ];

  const imported = await Ghost.openTab5Folder(folder);
  assert.equal(imported.sessions.length, 1);
  assert.equal(imported.rootEvp.length, 1);
  assert.equal(imported.rootEvid.length, 1);
  const session = imported.sessions[0];
  assert.equal(session.events.length, 1);
  const ev = session.events[0];
  assert.equal(ev.at, 610);
  assert.equal(ev.saved, true);
  assert.equal(ev.frame, true);
  assert.equal(ev.clip, true);
  assert.equal(ev.trail.length, 60);
  assert.equal(ev.trail[30][0], 34);
  assert.ok(ev.gtc2);
  assert.equal(ev.gtc2.steps, 3);
  const stepFrame = await ev.gtc2.readStep(1);
  assert.equal(stepFrame.image[0], 0xf800);

  const decodedPhoto = Ghost.decodeBmp(await ev.bmpFile.arrayBuffer());
  assert.deepEqual([...decodedPhoto.rgba.slice(0, 4)], [250, 140, 30, 255]);
  const decodedEvid = Ghost.decodeBmp(await imported.rootEvid[0].file.arrayBuffer());
  assert.deepEqual([...decodedEvid.rgba.slice(0, 4)], [90, 200, 10, 255]);
  const decodedAudio = Ghost.decodeWav(await ev.wavFile.arrayBuffer());
  assert.equal(decodedAudio.rate, 16000);
  assert.equal(decodedAudio.samples.length, 1600);
  assert.ok(Math.abs(decodedAudio.samples[0] - 0.5) < 1e-4);

  // Verify 90-step (6 s) GTC2 clip with trigger=30 pre-warms steps 0..44 immediately and evicts image pixels on trim().
  const longHeader = Buffer.alloc(512);
  longHeader.write('GTC2', 0);
  longHeader.writeUInt32LE(7, 4);
  longHeader.writeUInt32LE(620, 8);
  longHeader.writeUInt32LE(gridCrc, 12);
  [160, 90, 15, 30].forEach((v, i) => longHeader.writeUInt16LE(v, 16 + i * 2));
  longHeader.writeUInt32LE(0, 24);
  sealBin(longHeader);
  const longBody = Buffer.alloc(90 * 29184);
  for (let i = 0; i < 90; i++) {
    const rec = longBody.subarray(i * 29184, (i + 1) * 29184);
    rec.writeUInt32LE(i, 0);
    rec.writeUInt32LE(3, 4);
    rec[8] = 200;
    rec[344] = 28;
    rec[345] = 52;
    rec.writeUInt16LE(0x07e0 + (i & 15), 380);
    sealBin(rec);
  }
  const longClip = await Ghost.openTab5Clip([mockFile('00620.RGB', Buffer.concat([longHeader, longBody]))]);
  assert.equal(longClip.steps, 90);
  assert.equal(longClip.trigger, 30);
  // Steps 0..44 (sec 0, 1, 2) must ALL be hydrated immediately on open so playback from -2.00 s never shows empty 0% grids!
  for (let i = 0; i < 45; i++) {
    assert.equal(longClip.frames[i].hydrated, true, 'step ' + i + ' not pre-warmed');
    assert.ok(longClip.frames[i].image, 'step ' + i + ' missing image');
    assert.equal(longClip.frames[i].reading.level, 28);
  }
  // Seeking to sec 5 (step 75) hydrates all 15 steps 75..89 and evicts sec 0..2 images!
  await longClip.readStep(75);
  for (let i = 75; i < 90; i++) {
    assert.equal(longClip.frames[i].hydrated, true, 'step ' + i + ' not hydrated with block');
    assert.ok(longClip.frames[i].image);
  }
  for (let i = 0; i < 45; i++) {
    assert.equal(longClip.frames[i].hydrated, false, 'step ' + i + ' not evicted');
    assert.equal(longClip.frames[i].image, null, 'step ' + i + ' leaked image after trim');
  }
});
