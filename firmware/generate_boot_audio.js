'use strict';

// Run with Node.js, Playwright, and Chromium after a change to the boot sound.
const { chromium } = require('playwright');
const { existsSync, writeFileSync, mkdirSync } = require('node:fs');
const { join } = require('node:path');
const assert = require('node:assert/strict');

function browserOptions() {
  const executablePath = process.env.CHROMIUM_PATH ||
    ['/usr/bin/chromium', '/usr/bin/chromium-browser', '/usr/bin/google-chrome-stable', '/usr/bin/google-chrome']
      .find(p => existsSync(p));
  return executablePath ? { executablePath } : {};
}

async function generate() {
  const browser = await chromium.launch(browserOptions());
  try {
    const page = await browser.newPage();
    for (const file of ['icons.js', 'loss.js', 'sound.js']) {
      await page.addScriptTag({ path: join(__dirname, '..', 'mockups', 'ghosttrap', file) });
    }
    const rate = 24000;
    const samples = await page.evaluate(async rate => {
      // A fixed seed keeps the noise in the PCM file reproducible.
      let seed = 12345;
      Math.random = () => (seed = (Math.imul(1664525, seed) + 1013904223) >>> 0) / 4294967296;

      // Render the same cue as the browser without opening a speaker.
      let output;
      window.AudioContext = class extends OfflineAudioContext {
        constructor() {
          super(1, 3 * rate, rate);
          output = this;
        }
        get state() { return 'running'; }
        async resume() {}
      };
      if (!await GhostSound.enable()) throw new Error('Cannot initialize the boot sound.');
      GhostSound.cue('boot', 3);
      const clip = await output.startRendering();
      return Array.from(clip.getChannelData(0));
    }, rate);
    assert.equal(samples.length, 3 * rate);
    const peak = samples.reduce((p, s) => Math.max(p, Math.abs(s)), 0);
    assert(peak > 0 && Number.isFinite(peak));
    const pcm = Buffer.alloc(samples.length * 2);
    samples.forEach((s, i) => pcm.writeInt16LE(Math.round(s * 28000 / peak), 2 * i));
    writeFileSync(join(__dirname, 'src', 'hal', 'boot.pcm'), pcm);
    // A local HTML page can play WAV files without access to the file system API.
    const header = Buffer.alloc(44);
    header.write('RIFF');
    header.writeUInt32LE(36 + pcm.length, 4);
    header.write('WAVEfmt ', 8);
    header.writeUInt32LE(16, 16);
    header.writeUInt16LE(1, 20);
    header.writeUInt16LE(1, 22);
    header.writeUInt32LE(rate, 24);
    header.writeUInt32LE(rate * 2, 28);
    header.writeUInt16LE(2, 32);
    header.writeUInt16LE(16, 34);
    header.write('data', 36);
    header.writeUInt32LE(pcm.length, 40);
    const dir = join(__dirname, '..', 'mockups', 'boots');
    mkdirSync(dir, {recursive: true});
    writeFileSync(join(dir, 'entry.wav'), Buffer.concat([header, pcm]));
  } finally {
    await browser.close();
  }
}

generate().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
