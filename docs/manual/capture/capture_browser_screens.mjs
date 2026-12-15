#!/usr/bin/env node
/**
 * @file capture_browser_screens.mjs
 * @brief Drives headless Chromium via `--remote-debugging-pipe` (zero TCP ports needed)
 *        against `mockups/dist/GhostTrap.html` and `tools/motion-viewer.html`,
 *        injecting a realistic synthetic Tab5 microSD hunt folder (22-col GT3 LOG.CSV,
 *        STARS.TXT, 24-bit 640x360 BMP photo, 16 kHz WAV clip, 60-step GRD, 60-frame
 *        GTC2 color motion clip, and root EVP/EVID files) to capture crisp 1440x900
 *        illustrations (`pc_sd_review.png` & `pc_motion_viewer.png`) and exact DOM boxes.
 */

import { spawn } from 'node:child_process';
import { mkdtempSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { dirname, join, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const __dirname = dirname(fileURLToPath(import.meta.url));
const repoRoot = resolve(__dirname, '..', '..', '..');
const outDir = resolve(repoRoot, 'docs', 'manual', 'screens');

/* ==========================================================================
 * 1. Build Realistic Synthetic Tab5 microSD Hunt Files
 * ========================================================================== */

function crc32Bytes(buf) {
  let crc = -1;
  for (let i = 0; i < buf.length; i++) {
    crc ^= buf[i];
    for (let b = 0; b < 8; b++) {
      crc = (crc & 1) ? ((crc >>> 1) ^ 0xedb88320) : (crc >>> 1);
    }
  }
  return (~crc) >>> 0;
}

function sealCsv(line) {
  const crc = crc32Bytes(Buffer.from(line, 'utf8'));
  return `${line},${crc.toString(16).padStart(8, '0')}\n`;
}

function sealBin(buf) {
  const crc = crc32Bytes(buf.subarray(0, buf.length - 4));
  buf.writeUInt32LE(crc, buf.length - 4);
  return buf;
}

function clampU8(v) {
  return v < 0 ? 0 : v > 255 ? 255 : Math.round(v);
}

function rgb565(r, g, b) {
  return ((r & 0xf8) << 8) | ((g & 0xfc) << 3) | (b >> 3);
}

function hallwayRgb(nx, ny, motionStep = -1) {
  const backL = 0.32, backR = 0.68, backT = 0.16, backB = 0.72;
  const tlY = backT * (nx / backL);
  const trY = backT * ((1 - nx) / (1 - backR));
  const blY = 1 - (1 - backB) * (nx / backL);
  const brY = 1 - (1 - backB) * ((1 - nx) / (1 - backR));

  const isCeil = (nx < backL && ny < tlY) || (nx > backR && ny < trY) || (nx >= backL && nx <= backR && ny < backT);
  const isFloor = (nx < backL && ny > blY) || (nx > backR && ny > brY) || (nx >= backL && nx <= backR && ny > backB);
  const isLeft = !isCeil && !isFloor && nx < backL;
  const isRight = !isCeil && !isFloor && nx > backR;

  let r = 22, g = 34, b = 48;
  if (isCeil) {
    const depth = (backT - ny) / backT;
    r = 22 + 16 * depth; g = 34 + 22 * depth; b = 48 + 28 * depth;
    const dx = (nx - 0.5) * 3.0, dy = (ny - 0.08) * 7.5;
    const lamp = Math.exp(-(dx * dx + dy * dy));
    r += 130 * lamp; g += 150 * lamp; b += 160 * lamp;
  } else if (isFloor) {
    const t = Math.max(0.03, (ny - backB) / (1 - backB));
    r = 46 + 38 * t; g = 36 + 27 * t; b = 30 + 18 * t;
    const perspX = (nx - 0.5) / (0.35 + 0.75 * t);
    const plank = Math.abs(((perspX * 10 + 20) % 1) - 0.5);
    if (plank < 0.045) { r *= 0.68; g *= 0.68; b *= 0.70; }
  } else if (isLeft || isRight) {
    const u = isLeft ? (nx / backL) : ((1 - nx) / (1 - backR));
    const topE = backT * u, botE = 1 - (1 - backB) * u;
    const v = (ny - topE) / Math.max(0.01, botE - topE);
    if (v < 0.62) {
      r = 34 + 24 * (1 - u); g = 48 + 30 * (1 - u); b = 64 + 34 * (1 - u);
    } else if (v < 0.65) {
      r = 88; g = 96; b = 108;
    } else if (v > 0.93) {
      r = 72; g = 62; b = 56;
    } else {
      r = 28 + 18 * (1 - u); g = 38 + 22 * (1 - u); b = 52 + 26 * (1 - u);
    }
    if (isLeft && u > 0.34 && u < 0.64 && v > 0.22 && v < 0.52) {
      const frame = (u < 0.38 || u > 0.60 || v < 0.26 || v > 0.48);
      r = frame ? 112 : 44; g = frame ? 88 : 68; b = frame ? 58 : 88;
    }
  } else {
    r = 32; g = 45; b = 60;
    if (ny > 0.69) { r = 68; g = 60; b = 54; }
    if (nx >= 0.41 && nx <= 0.59 && ny >= 0.23 && ny <= 0.72) {
      const trim = (nx < 0.425 || nx > 0.575 || ny < 0.25);
      if (trim) {
        r = 96; g = 92; b = 86;
      } else {
        r = 72; g = 50; b = 38;
        const inCol = (nx > 0.442 && nx < 0.492) || (nx > 0.508 && nx < 0.558);
        const inRow = (ny > 0.28 && ny < 0.45) || (ny > 0.49 && ny < 0.67);
        if (inCol && inRow) { r = 56; g = 39; b = 30; }
      }
    }
  }

  // Wall sconce glow on right wall
  {
    const dx = (nx - 0.77) * 2.4, dy = (ny - 0.35) * 1.9;
    const glow = Math.exp(-(dx * dx + dy * dy) * 3.4);
    r += 130 * glow; g += 95 * glow; b += 42 * glow;
    if (Math.abs(nx - 0.77) < 0.015 && ny > 0.31 && ny < 0.38) {
      r = 250; g = 224; b = 154;
    }
  }

  if (motionStep >= 0) {
    const cx = (15.0 + 0.65 * (motionStep - 30)) / 24.0;
    const cy = 0.49;
    const dx = (nx - cx) / 0.065, dy = (ny - cy) / 0.20;
    const s = Math.exp(-(dx * dx + dy * dy));
    r += 85 * s; g += 150 * s; b += 170 * s;
  }

  const vx = nx - 0.5, vy = ny - 0.5;
  const vig = Math.max(0.60, 1 - 0.65 * (vx * vx + vy * vy));
  return [clampU8(r * vig), clampU8(g * vig), clampU8(b * vig)];
}

function makeBmp640x360() {
  const w = 640, h = 360;
  const buf = Buffer.alloc(54 + w * h * 3);
  buf.write('BM', 0);
  buf.writeUInt32LE(buf.length, 2);
  buf.writeUInt32LE(54, 10);
  buf.writeUInt32LE(40, 14);
  buf.writeInt32LE(w, 18);
  buf.writeInt32LE(h, 22); // bottom-up 24-bit BMP
  buf.writeUInt16LE(1, 26);
  buf.writeUInt16LE(24, 28);
  for (let y = 0; y < h; y++) {
    const dstRow = 54 + (h - 1 - y) * w * 3;
    for (let x = 0; x < w; x++) {
      const [r, g, b] = hallwayRgb(x / w, y / h, 30);
      const off = dstRow + x * 3;
      buf[off] = b;
      buf[off + 1] = g;
      buf[off + 2] = r;
    }
  }
  return buf;
}

function makeWav5s() {
  const rate = 16000, samples = rate * 5;
  const buf = Buffer.alloc(44 + samples * 2);
  buf.write('RIFF', 0);
  buf.writeUInt32LE(buf.length - 8, 4);
  buf.write('WAVEfmt ', 8);
  buf.writeUInt32LE(16, 16);
  buf.writeUInt16LE(1, 20);
  buf.writeUInt16LE(1, 22);
  buf.writeUInt32LE(rate, 24);
  buf.writeUInt32LE(rate * 2, 28);
  buf.writeUInt16LE(2, 32);
  buf.writeUInt16LE(16, 34);
  buf.write('data', 36);
  buf.writeUInt32LE(samples * 2, 40);
  for (let i = 0; i < samples; i++) {
    const t = i / rate;
    // Ambient room tone + 3 dramatic EVP knock/whisper bursts around 1.2s, 2.5s, 3.7s
    const b1 = Math.exp(-(((t - 1.25) / 0.14) ** 2));
    const b2 = Math.exp(-(((t - 2.52) / 0.22) ** 2));
    const b3 = Math.exp(-(((t - 3.68) / 0.18) ** 2));
    const carrier = Math.sin(2 * Math.PI * 220 * t) * 0.55 +
                    Math.sin(2 * Math.PI * 485 * t) * 0.30 +
                    Math.sin(2 * Math.PI * 910 * t) * 0.15;
    const noise = Math.sin(i * 1.73) * Math.cos(i * 0.61) * 0.05;
    const v = Math.max(-0.95, Math.min(0.95, noise + (0.55 * b1 + 0.88 * b2 + 0.62 * b3) * carrier));
    buf.writeInt16LE(Math.round(v * 32767), 44 + i * 2);
  }
  return buf;
}

function makeStepGrid(step) {
  const cells = new Uint8Array(336);
  const centerCol = 15.2 + 0.68 * (step - 30);
  const centerRow = 6.8 - 0.12 * Math.sin(step * 0.35);
  const act = (step >= 16 && step <= 44) ? 1.0 : 0.2;
  for (let r = 0; r < 14; r++) {
    for (let c = 0; c < 24; c++) {
      const dx = (c - centerCol) / 1.55, dy = (r - centerRow) / 3.1;
      const hdx = (c - centerCol) / 1.15, hdy = (r - (centerRow - 3.2)) / 1.4;
      const val = 1.35 * Math.exp(-(dx * dx + dy * dy)) + 1.15 * Math.exp(-(hdx * hdx + hdy * hdy));
      let v = clampU8(val * act * 255);
      if (v < 26) v = 0;
      cells[r * 24 + c] = v;
    }
  }
  const motion = step === 30 ? 34 : Math.max(4, Math.round(34 * Math.exp(-(((step - 30) / 10) ** 2))));
  return { cells, motion, light: 58 };
}

function makeGrdAndGtc2(sessionId, second) {
  const steps = 60;
  const grd = Buffer.alloc(20292);
  for (let s = 0; s < steps; s++) {
    const { cells, motion, light } = makeStepGrid(s);
    const off = s * 338;
    grd.set(cells, off);
    grd[off + 336] = motion;
    grd[off + 337] = light;
  }
  grd.writeBigUInt64LE((1n << 60n) - 1n, 20280);
  sealBin(grd);
  const gridCrc = grd.readUInt32LE(20288);

  const header = Buffer.alloc(512);
  header.write('GTC2', 0);
  header.writeUInt32LE(sessionId, 4);
  header.writeUInt32LE(second, 8);
  header.writeUInt32LE(gridCrc, 12);
  header.writeUInt16LE(160, 16);
  header.writeUInt16LE(90, 18);
  header.writeUInt16LE(15, 20);
  header.writeUInt16LE(30, 22); // trigger = step 30
  header.writeUInt32LE(0, 24);
  sealBin(header);

  const body = Buffer.alloc(steps * 29184);
  // Precompute clean base 160x90 hallway to keep generation fast (<80ms)
  const base160 = new Uint16Array(160 * 90);
  for (let y = 0; y < 90; y++) {
    for (let x = 0; x < 160; x++) {
      const [r, g, b] = hallwayRgb(x / 160, y / 90, -1);
      base160[y * 160 + x] = rgb565(Math.round(r * 0.76), Math.round(g * 0.76), Math.round(b * 0.76));
    }
  }

  for (let s = 0; s < steps; s++) {
    const rec = body.subarray(s * 29184, (s + 1) * 29184);
    const { cells, motion, light } = makeStepGrid(s);
    rec.writeUInt32LE(s, 0);
    rec.writeUInt32LE(3, 4); // grid + camera RGB565 frame
    rec.set(cells, 8);
    rec[344] = motion;
    rec[345] = light;
    const cx = (15.2 + 0.68 * (s - 30)) / 24 * 160;
    for (let y = 0; y < 90; y++) {
      for (let x = 0; x < 160; x++) {
        let px = base160[y * 160 + x];
        const dx = (x - cx) / 8.0, dy = (y - 45) / 18;
        const glow = Math.exp(-(dx * dx + dy * dy));
        if (glow > 0.18 && s >= 16 && s <= 44) {
          const r0 = ((px >> 11) & 0x1f) << 3;
          const g0 = ((px >> 5) & 0x3f) << 2;
          const b0 = (px & 0x1f) << 3;
          const a = 0.28 * glow;
          px = rgb565(
            clampU8(r0 * (1 - a) + 185 * a),
            clampU8(g0 * (1 - a) + 215 * a),
            clampU8(b0 * (1 - a) + 235 * a),
          );
        }
        rec.writeUInt16LE(px, 380 + (y * 160 + x) * 2);
      }
    }
    sealBin(rec);
  }
  return { grd, gtc2: Buffer.concat([header, body]) };
}

function buildSyntheticTab5Bundle() {
  const cols22 = 'elapsed_s,available,sources,sound_dB10,vibration_mg,motion_pct,light_pct,wifi_dB,ble_dB,wifi_count,ble_count,peak,grid,bmp,wav,findings,cool_C10,warm_C10,spot_C10,distance_mm,emf_mG,crc32\n';
  const rows = [
    sealCsv('GT3,7,1800,2026-10-31 21:00:00,15,45,10,6,8'),
    cols22,
  ];
  // 4 rich built-in sensor findings (no Port A add-on needed!) at t=252 (04:12), t=408 (06:48), t=695 (11:35), t=980 (16:20) over 1200 s (20 min)
  const hits = new Map([
    [252, { src: 1 | 4, db10: 684, mg: 18, mot: 34, wf: 4, bl: 3, pk: 88, grd: 1, bmp: 1, wav: 1 }],
    [408, { src: 1 | 2, db10: 625, mg: 74, mot: 6,  wf: 2, bl: 2, pk: 76, grd: 0, bmp: 0, wav: 1 }],
    [695, { src: 4,     db10: 410, mg: 11, mot: 28, wf: 3, bl: 2, pk: 64, grd: 1, bmp: 1, wav: 0 }],
    [980, { src: 4 | 8, db10: 495, mg: 22, mot: 31, wf: 8, bl: 5, pk: 91, grd: 1, bmp: 0, wav: 0 }],
  ]);
  let fCount = 0;
  for (let s = 0; s <= 1200; s++) {
    const h = hits.get(s);
    if (h) fCount++;
    const db10 = h ? h.db10 : Math.round(385 + 25 * Math.sin(s * 0.21));
    const mg   = h ? h.mg   : Math.round(9 + 4 * Math.abs(Math.cos(s * 0.17)));
    const mot  = h ? h.mot  : Math.round(3 + 2 * Math.abs(Math.sin(s * 0.13)));
    const wf   = h ? h.wf   : Math.round(2 + Math.abs(Math.sin(s * 0.11)));
    const bl   = h ? h.bl   : Math.round(1 + Math.abs(Math.cos(s * 0.09)));
    const pk   = h ? h.pk   : Math.round(10 + 8 * Math.abs(Math.sin(s * 0.08)));
    rows.push(sealCsv(`${s},31,${h ? h.src : 0},${db10},${mg},${mot},58,${wf},${bl},6,4,${pk},${h ? h.grd : 0},${h ? h.bmp : 0},${h ? h.wav : 0},${fCount},0,0,0,0,0`));
  }
  rows.push('END\n');

  const bmp = makeBmp640x360();
  const wav = makeWav5s();
  const clip252 = makeGrdAndGtc2(7, 252);
  const clip695 = makeGrdAndGtc2(7, 695);
  const clip980 = makeGrdAndGtc2(7, 980);

  return [
    { path: 'sdcard/GT/00000007/LOG.CSV',   b64: Buffer.from(rows.join(''), 'utf8').toString('base64') },
    { path: 'sdcard/GT/00000007/STARS.TXT', b64: Buffer.from('252\n980\n', 'utf8').toString('base64') },
    { path: 'sdcard/GT/00000007/M00/00252.BMP', b64: bmp.toString('base64') },
    { path: 'sdcard/GT/00000007/M00/00252.WAV', b64: wav.toString('base64') },
    { path: 'sdcard/GT/00000007/M00/00252.GRD', b64: clip252.grd.toString('base64') },
    { path: 'sdcard/GT/00000007/M00/00252.RGB', b64: clip252.gtc2.toString('base64') },
    { path: 'sdcard/GT/00000007/M01/00695.BMP', b64: bmp.toString('base64') },
    { path: 'sdcard/GT/00000007/M01/00695.GRD', b64: clip695.grd.toString('base64') },
    { path: 'sdcard/GT/00000007/M01/00695.RGB', b64: clip695.gtc2.toString('base64') },
    { path: 'sdcard/GT/00000007/M01/00980.GRD', b64: clip980.grd.toString('base64') },
    { path: 'sdcard/EVP_0001.WAV',  b64: wav.toString('base64') },
    { path: 'sdcard/EVID_0001.BMP', b64: bmp.toString('base64') },
  ];
}

/* ==========================================================================
 * 2. Minimal Zero-Dependency CDP Pipe Client (`--remote-debugging-pipe`)
 * ========================================================================== */

function launchChromiumPipe(userDataDir) {
  const proc = spawn('/usr/bin/chromium', [
    '--headless=new',
    '--no-sandbox',
    '--no-zygote',
    '--disable-gpu',
    '--disable-dev-shm-usage',
    '--disable-crash-reporter',
    '--disable-breakpad',
    '--no-first-run',
    '--hide-scrollbars',
    '--force-device-scale-factor=1',
    '--window-size=1440,900',
    `--user-data-dir=${userDataDir}`,
    '--remote-debugging-pipe',
    'about:blank',
  ], {
    stdio: ['ignore', 'ignore', 'pipe', 'pipe', 'pipe'],
    env: {
      ...process.env,
      HOME: userDataDir,
      XDG_CONFIG_HOME: userDataDir,
      XDG_CACHE_HOME: userDataDir,
    },
  });

  const pipeOut = proc.stdio[3]; // Node writes -> Chromium reads (fd 3)
  const pipeIn  = proc.stdio[4]; // Chromium writes -> Node reads (fd 4)
  pipeOut.on('error', () => {});
  pipeIn.on('error', () => {});

  let nextId = 1;
  const pending = new Map();
  let buf = Buffer.alloc(0);

  pipeIn.on('data', chunk => {
    buf = Buffer.concat([buf, chunk]);
    let nul;
    while ((nul = buf.indexOf(0)) !== -1) {
      const msgStr = buf.subarray(0, nul).toString('utf8');
      buf = buf.subarray(nul + 1);
      if (!msgStr) continue;
      const msg = JSON.parse(msgStr);
      if (msg.id && pending.has(msg.id)) {
        const { resolve: res, reject: rej } = pending.get(msg.id);
        pending.delete(msg.id);
        if (msg.error) rej(new Error(msg.error.message));
        else res(msg.result);
      }
    }
  });

  function send(method, params = {}, sessionId = undefined) {
    const id = nextId++;
    const payload = { id, method, params };
    if (sessionId) payload.sessionId = sessionId;
    return new Promise((res, rej) => {
      pending.set(id, { resolve: res, reject: rej });
      pipeOut.write(JSON.stringify(payload) + '\0');
    });
  }

  return { proc, send };
}

const delay = ms => new Promise(r => setTimeout(r, ms));

async function main() {
  const bundle = buildSyntheticTab5Bundle();
  const profileDir = mkdtempSync(join(tmpdir(), 'gt-manual-chrome-'));
  const { proc, send } = launchChromiumPipe(profileDir);

  try {
    const { targetInfos } = await send('Target.getTargets');
    const pageTarget = targetInfos.find(t => t.type === 'page');
    if (!pageTarget) throw new Error('No page target found in headless Chromium');
    const { sessionId } = await send('Target.attachToTarget', {
      targetId: pageTarget.targetId,
      flatten: true,
    });

    await send('Page.enable', {}, sessionId);
    await send('Runtime.enable', {}, sessionId);
    await send('Emulation.setDeviceMetricsOverride', {
      width: 1440,
      height: 900,
      deviceScaleFactor: 1,
      mobile: false,
    }, sessionId);

    // ----------------------------------------------------------------------
    // A. Capture `pc_sd_review.png` (`mockups/dist/GhostTrap.html`)
    // ----------------------------------------------------------------------
    const ghostTrapUrl = pathToFileURL(resolve(repoRoot, 'mockups/dist/GhostTrap.html')).href;
    await send('Page.navigate', { url: ghostTrapUrl }, sessionId);
    await delay(900);

    const sdEval = await send('Runtime.evaluate', {
      awaitPromise: true,
      returnByValue: true,
      expression: `(async () => {
        // End boot splash immediately via hashchange + hidden toggle
        const boot = document.getElementById('boot');
        const tablet = document.getElementById('tablet');
        if (boot && !boot.hidden) {
          boot.hidden = true;
          if (tablet) tablet.hidden = false;
          window.dispatchEvent(new HashChangeEvent('hashchange'));
          await new Promise(r => setTimeout(r, 150));
        }
        const entries = ${JSON.stringify(bundle)};
        const dt = new DataTransfer();
        for (const item of entries) {
          const bin = Uint8Array.from(atob(item.b64), c => c.charCodeAt(0));
          const name = item.path.split('/').pop();
          const f = new File([bin], name);
          Object.defineProperty(f, 'webkitRelativePath', { value: item.path, configurable: true });
          dt.items.add(f);
        }
        const picker = document.getElementById('sd-picker');
        Object.defineProperty(picker, 'files', { value: dt.files, configurable: true });
        picker.dispatchEvent(new Event('change', { bubbles: true }));
        await new Promise(r => setTimeout(r, 450));
        // Dismiss transient toast so View photo & Motion replay buttons underneath are 100% visible!
        document.querySelectorAll('.feedback, #notice').forEach(el => { el.hidden = true; });
        await new Promise(r => setTimeout(r, 60));

        const rectOf = sel => {
          const el = document.querySelector(sel);
          if (!el) return null;
          const r = el.getBoundingClientRect();
          return { x: Math.round(r.left), y: Math.round(r.top), w: Math.round(r.width), h: Math.round(r.height) };
        };
        return {
          title: document.title,
          openSdBtn: rectOf('[data-review="open-sd"]'),
          openLogBtn: rectOf('[data-review="open-log"]'),
          tabletFrame: rectOf('#tablet'),
          filterBar: rectOf('.filter-bar'),
          timeline: rectOf('.timeline'),
          findingsList: rectOf('.findings-list'),
          wavGraph: rectOf('.event-media'),
          playSoundBtn: rectOf('[data-act="listen"]'),
          viewPhotoBtn: rectOf('[data-act="image"]'),
          motionReplayBtn: rectOf('[data-act="frame"]'),
          starBtn: rectOf('[data-act="bookmark"]'),
          exportBtn: rectOf('[data-act="download"]'),
        };
      })()`,
    }, sessionId);

    if (sdEval.exceptionDetails) {
      throw new Error('GhostTrap.html eval failed: ' + JSON.stringify(sdEval.exceptionDetails));
    }
    const sdShot = await send('Page.captureScreenshot', { format: 'png' }, sessionId);
    const sdOutPath = join(outDir, 'pc_sd_review.png');
    writeFileSync(sdOutPath, Buffer.from(sdShot.data, 'base64'));
    console.log('[OK]', sdOutPath, '(1440x900)');

    // ----------------------------------------------------------------------
    // B. Capture `pc_motion_viewer.png` (`tools/motion-viewer.html`)
    // ----------------------------------------------------------------------
    await send('Emulation.setDeviceMetricsOverride', {
      width: 1440,
      height: 1040,
      deviceScaleFactor: 1,
      mobile: false,
    }, sessionId);
    const motionViewerUrl = pathToFileURL(resolve(repoRoot, 'tools/motion-viewer.html')).href;
    await send('Page.navigate', { url: motionViewerUrl }, sessionId);
    await delay(700);

    const mvEval = await send('Runtime.evaluate', {
      awaitPromise: true,
      returnByValue: true,
      expression: `(async () => {
        const entries = ${JSON.stringify(bundle)};
        const dt = new DataTransfer();
        for (const item of entries) {
          const bin = Uint8Array.from(atob(item.b64), c => c.charCodeAt(0));
          const name = item.path.split('/').pop();
          const f = new File([bin], name);
          Object.defineProperty(f, 'webkitRelativePath', { value: item.path, configurable: true });
          dt.items.add(f);
        }
        const picker = document.getElementById('folder');
        Object.defineProperty(picker, 'files', { value: dt.files, configurable: true });
        picker.dispatchEvent(new Event('change', { bubbles: true }));
        await new Promise(r => setTimeout(r, 450));
        // Dismiss transient toast so View photo & Motion replay buttons underneath are 100% visible!
        document.querySelectorAll('.feedback, #notice').forEach(el => { el.hidden = true; });
        await new Promise(r => setTimeout(r, 60));

        // Ensure we are positioned right at trigger (+0.00 s, step 30) with trails enabled!
        const trails = document.getElementById('trails');
        if (trails && !trails.checked) trails.click();
        const triggerBtn = document.getElementById('trigger');
        if (triggerBtn && !triggerBtn.disabled) triggerBtn.click();
        await new Promise(r => setTimeout(r, 250));

        const rectOf = sel => {
          const el = document.querySelector(sel);
          if (!el) return null;
          const r = el.getBoundingClientRect();
          return { x: Math.round(r.left), y: Math.round(r.top), w: Math.round(r.width), h: Math.round(r.height) };
        };
        return {
          error: document.getElementById('error')?.textContent || '',
          openFolderBtn: rectOf('#open-folder'),
          openClipBtn: rectOf('#open'),
          screenCanvas: rectOf('.screen'),
          sliderTrack: rectOf('.track'),
          playBtn: rectOf('#play'),
          triggerBtn: rectOf('#trigger'),
          huntPanel: rectOf('#hunt'),
          findingList: rectOf('#finding-list'),
          trailsToggle: rectOf('label:has(#trails)'),
        };
      })()`,
    }, sessionId);

    if (mvEval.exceptionDetails) {
      throw new Error('motion-viewer.html eval failed: ' + JSON.stringify(mvEval.exceptionDetails));
    }
    if (mvEval.result?.value?.error) {
      throw new Error('motion-viewer.html error banner: ' + mvEval.result.value.error);
    }

    const mvShot = await send('Page.captureScreenshot', { format: 'png' }, sessionId);
    const mvOutPath = join(outDir, 'pc_motion_viewer.png');
    writeFileSync(mvOutPath, Buffer.from(mvShot.data, 'base64'));
    console.log('[OK]', mvOutPath, '(1440x1040)');

    const domBoxesPath = join(__dirname, 'browser_dom_boxes.json');
    writeFileSync(domBoxesPath, JSON.stringify({
      pc_sd_review: sdEval.result.value,
      pc_motion_viewer: mvEval.result.value,
    }, null, 2) + '\n');
    console.log('[OK] Saved DOM bounding boxes to', domBoxesPath);
  } finally {
    if (proc.exitCode === null) {
      const exited = new Promise(r => proc.once('exit', r));
      proc.kill('SIGKILL');
      await exited;
    }
    rmSync(profileDir, { recursive: true, force: true, maxRetries: 5, retryDelay: 80 });
  }
}

main().catch(err => {
  console.error(err);
  process.exit(1);
});
