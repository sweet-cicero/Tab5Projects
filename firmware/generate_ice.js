'use strict';

// Use Node.js, Playwright and Chromium to bake the shared vector art for the Tab5.
const { chromium } = require('playwright');
const { existsSync, writeFileSync } = require('node:fs');
const { join } = require('node:path');
const { pathToFileURL } = require('node:url');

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
    await page.goto(pathToFileURL(join(__dirname, '..', 'mockups', 'boots.html')).href);
    const artwork = await page.evaluate(async () => {
      await Promise.all(['600 40px Barlow', '500 31px Plex'].map(font => document.fonts.load(font)));
      const { iceCut, blade } = window.GhostBootArt;
      const canvas = document.createElement('canvas');
      const ctx = canvas.getContext('2d', { willReadFrequently: true });
      const data = [];
      const put = value => data.push(value & 255, value >>> 8);
      // Each line contains the start, length and RGB565 pixels for each visible span.
      function spans(pixels, background) {
        const visible = i => background
          ? Math.max(...[0, 1, 2].map(k => Math.abs(pixels[i + k] - background[i + k]))) > 4
          : pixels[i + 3] >= 8;
        for (let y = 0; y < canvas.height; ++y) {
          const start = y * canvas.width;
          for (let x = 0; x < canvas.width;) {
            if (!visible(4 * (start + x))) { ++x; continue; }
            const left = x;
            while (x < canvas.width && visible(4 * (start + x))) ++x;
            put(y); put(left); put(x - left);
            for (let n = left; n < x; ++n) {
              const i = 4 * (start + n);
              put(((pixels[i] & 248) << 8) | ((pixels[i + 1] & 252) << 3) | (pixels[i + 2] >>> 3));
              if (!background) put(pixels[i + 3]);
            }
          }
        }
        put(65535);
      }
      // The first two words give the byte offsets of the two title layouts.
      const offsets = [];
      canvas.width = 352;
      canvas.height = 420;
      blade(ctx, 176, 210);
      spans(ctx.getImageData(0, 0, 352, 420).data);
      for (const portrait of [false, true]) {
        offsets.push(data.length + 8);
        const w = canvas.width = portrait ? 720 : 1280;
        const h = canvas.height = portrait ? 1280 : 720;
        iceCut(ctx, 3000, portrait, true);
        const bg = ctx.getImageData(0, 0, w, h).data;
        // Save one RGB sample per 4 by 4 block of the smooth background.
        for (let y = 2; y < h; y += 4) {
          for (let x = 2; x < w; x += 4) {
            const i = (y * w + x) * 4;
            data.push(bg[i], bg[i + 1], bg[i + 2]);
          }
        }
        iceCut(ctx, 3000, portrait);
        spans(ctx.getImageData(0, 0, w, h).data, bg);
      }
      let encoded = '';
      for (let n = 0; n < data.length; n += 8192) encoded += String.fromCharCode(...data.slice(n, n + 8192));
      return { offsets, pixels: btoa(encoded) };
    });
    const header = Buffer.alloc(8);
    artwork.offsets.forEach((offset, i) => header.writeUInt32LE(offset, i * 4));
    const image = Buffer.concat([header, Buffer.from(artwork.pixels, 'base64')]);
    writeFileSync(join(__dirname, 'src', 'ui', 'ice.rgb'), image);
    console.log('Ice Cut uses ' + image.length + ' bytes.');
  } finally {
    await browser.close();
  }
}

generate().catch(error => { console.error(error); process.exitCode = 1; });
