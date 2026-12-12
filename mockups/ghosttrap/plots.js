(function () {
  'use strict';

  const turn = 2 * Math.PI;
  const alertColor = '#ff7758';
  const clamp = (x, low = 0, high = 1) => Math.max(low, Math.min(high, x));
  const cycle = (x) => x - Math.floor(x);
  const fade = (color, alpha) => color + Math.round(255 * clamp(alpha)).toString(16).padStart(2, '0');

  // Use a repeatable noise level for each sample so the trace can scroll without flicker.
  function noise(index) {
    let n = Math.imul(index ^ (index >>> 16), 0x45d9f3b);
    n = Math.imul(n ^ (n >>> 16), 0x45d9f3b);
    return ((n ^ (n >>> 16)) >>> 0) / 4294967296;
  }

  function stroke(ctx, color, width = 1) {
    ctx.strokeStyle = color;
    ctx.lineWidth = width;
    ctx.stroke();
  }

  function line(ctx, x1, y1, x2, y2) {
    ctx.moveTo(x1, y1);
    ctx.lineTo(x2, y2);
  }

  function disk(ctx, x, y, radius, fill, edge, width) {
    ctx.beginPath();
    ctx.arc(x, y, radius, 0, turn);
    if (fill) {
      ctx.fillStyle = fill;
      ctx.fill();
    }
    if (edge) stroke(ctx, edge, width);
  }

  function glow(ctx, x, y, radius, color, strength) {
    const light = ctx.createRadialGradient(x, y, 0, x, y, radius);
    light.addColorStop(0, fade(color, strength));
    light.addColorStop(1, fade(color, 0));
    disk(ctx, x, y, radius, light);
  }

  function grid({ ctx, w, h, accent }, columns, rows) {
    const dx = w / columns;
    const dy = h / rows;
    ctx.beginPath();
    for (let i = 1; i < columns; i++) {
      const x = Math.floor(i * dx) + 0.5;
      line(ctx, x, 0, x, h);
    }
    for (let i = 1; i < rows; i++) {
      const y = Math.floor(i * dy) + 0.5;
      line(ctx, 0, y, w, y);
    }
    stroke(ctx, fade(accent, 0.16));
    ctx.beginPath();
    for (let i = 1; i < columns * 5; i++) {
      const x = Math.floor(i * dx / 5) + 0.5;
      const d = i % 5 ? 3 : 7;
      line(ctx, x, h - d, x, h);
      line(ctx, x, 0, x, d);
    }
    for (let i = 1; i < rows * 5; i++) {
      const y = Math.floor(i * dy / 5) + 0.5;
      const d = i % 5 ? 3 : 7;
      line(ctx, 0, y, d, y);
      line(ctx, w - d, y, w, y);
    }
    stroke(ctx, fade(accent, 0.5));
  }

  // Sample at fixed times so a slow frame cannot move a peak between samples.
  function trace({ ctx, w, h, time }, color, sample, shade = true) {
    const length = Math.max(w - 6, 1);
    const steps = Math.max(160, Math.ceil(length));
    const now = Math.floor(time * steps / 8);
    let y;
    ctx.beginPath();
    for (let i = 0; i <= steps; i++) {
      const u = i / steps;
      const n = now + i - steps;
      y = h * (1 - clamp(sample(n * 8 / steps, u, n), 0.03, 0.97));
      ctx.lineTo(u * length, y);
    }
    stroke(ctx, fade(color, 0.13), 5);
    stroke(ctx, color, shade ? 1.75 : 1.45);
    if (shade) {
      ctx.lineTo(length, h);
      ctx.lineTo(0, h);
      const fill = ctx.createLinearGradient(0, 0, 0, h);
      fill.addColorStop(0, fade(color, 0.34));
      fill.addColorStop(1, fade(color, 0.025));
      ctx.fillStyle = fill;
      ctx.fill();
    }
    glow(ctx, length, y, 12, color, 0.55);
    disk(ctx, length, y, 3.2, color);
    disk(ctx, length, y, 1.5, '#ffffff');
  }

  function emf(p) {
    grid(p, 8, 6);
    [p.accent, p.ink, '#ffa968'].forEach((color, axis) => {
      trace(p, color, (t, u, n) => {
        const wave = Math.sin((2.2 + axis) * t + axis);
        const ripple = Math.sin(t * 15 + axis) * 0.017 + 0.028 * noise(n + axis);
        const pulse = p.spike ? Math.exp(-130 * (u - 0.76) ** 2) : 0;
        return 0.72 - axis * 0.23 + 0.082 * wave + ripple + pulse * (0.19 * wave + 3 * ripple);
      }, false);
    });
  }

  // Use the same event times as the five-second recording in sound.js.
  const knocks = [0.058, 0.48, 0.69, 2.82, 4.53];
  const creaks = [0.99, 3.29];

  function sound(t) {
    let knock = 0;
    let creak = 0;
    let pitch = 0;
    for (const at of knocks) {
      const dt = t - at;
      if (dt >= 0 && dt < 0.21) knock = Math.exp(-18 * dt);
    }
    for (const at of creaks) {
      const dt = t - at;
      if (dt < 0 || dt >= 0.88) continue;
      const u = dt / 0.88;
      const flutter = Math.sin(72 * u + 18 * u * u);
      creak = clamp(dt / 0.085) * Math.exp(-u) * (0.7 + 0.3 * flutter);
      pitch = 315 + 135 * u + 23 * flutter;
    }
    const hiss = clamp((t - 1.71) / 0.28) * clamp((2.69 - t) / 0.28);
    const chirp = (t >= 2.08 && t < 2.29) || (t >= 2.37 && t < 2.49);
    return { knock, creak, pitch, hiss, chirp };
  }

  function clip(p) {
    const { ctx, w, h, mode, progress, accent, ink, duration = 5 } = p;
    grid(p, 5, 4);
    if (!duration && mode !== 'record') return;
    const reverse = mode === 'reverse';
    const cursor = w * (reverse ? 1 - progress : progress);
    const color = mode === 'record' ? alertColor : ink;
    const start = reverse ? cursor : 0;
    const end = reverse ? w : cursor;
    ctx.fillStyle = fade(color, 0.07);
    ctx.fillRect(start, 0, end - start, h);
    const bars = Math.max(120, Math.floor(w / 2));
    for (let i = 0; i < bars; i++) {
      const x = w * i / bars;
      const played = x >= start && x <= end;
      if (!played && mode === 'record') continue;
      const s = sound(i / bars * (mode === 'record' ? 5 : duration));
      const level = 0.09 + s.knock + 0.56 * s.creak + 0.31 * s.hiss + 0.29 * s.chirp;
      const a = h * 0.46 * clamp(level * (0.53 + 0.6 * noise(i)));
      const b = a * (0.7 + 0.42 * noise(i + bars));
      ctx.fillStyle = played ? color : accent;
      ctx.fillRect(x, h / 2 - a, w / bars * 0.74, a + b);
    }
    ctx.fillStyle = accent;
    ctx.fillRect(0, Math.floor(h / 2), w, 1);
    ctx.fillStyle = color;
    ctx.fillRect(cursor - 1, 0, 2, h);
    for (const side of [0, h]) {
      ctx.beginPath();
      line(ctx, cursor - 7, side, cursor + 7, side);
      ctx.lineTo(cursor, side ? h - 9 : 9);
      ctx.fill();
    }
  }

  const bins = 384;
  const maxHz = 8000;
  const rows = 180;
  let spectrum;

  function rgb(color) {
    return [1, 3, 5].map((i) => parseInt(color.slice(i, i + 2), 16));
  }

  // Two copies of each channel let one drawImage call scroll across the loop boundary.
  function buildSpectrum(accent) {
    const canvas = document.createElement('canvas');
    canvas.width = bins;
    canvas.height = 4 * rows;
    const ctx = canvas.getContext('2d');
    const image = ctx.createImageData(bins, rows);
    const color = rgb(accent);
    const energy = new Float32Array(bins);
    function band(hz, width, gain) {
      const center = hz * bins / maxHz;
      const start = Math.max(0, Math.floor(center - 4 * width));
      const end = Math.min(bins, center + 4 * width);
      for (let x = start; x < end; x++) {
        energy[x] += gain / (1 + ((x - center) / width) ** 2);
      }
    }
    for (let channel = 0; channel < 2; channel++) {
      for (let row = 0; row < rows; row++) {
        const t = (1 - row / rows) * 5;
        const s = sound(t);
        const seed = (row + rows * channel) * bins;
        energy.fill(0);
        band(205, 1.8, 0.73 + s.knock);
        band(496, 1.6, 0.52 + s.knock * 0.6);
        band(550 + 130 * t, 13, 0.22);
        band(1140, 4, 0.47 + 0.19 * Math.sin(12 * t));
        band(2880, 1.6, 0.25);
        band(4960, 0.9, 0.3);
        band(6480, 2, 0.17);
        if (s.creak) {
          for (let n = 1; n * s.pitch < maxHz; n++) {
            band(s.pitch * n, 1.4 + n * 0.2, 4.8 * s.creak / Math.sqrt(n));
          }
        }
        if (s.hiss) band(1200 - 570 * (t - 1.71) / 0.98, 19, s.hiss * 0.68);
        if (s.chirp) {
          const hz = t < 2.3 ? 780 + 830 * (t - 2.08) / 0.21 : 960 + 360 * (t - 2.37) / 0.12;
          for (let n = 1; n <= 5; n++) band(n * hz, 2, 2.3 / n);
        }
        const floor = 0.02 + 0.05 * noise(seed) + 0.7 * s.knock;
        for (let x = 0; x < bins; x++) {
          const grain = noise(seed + x);
          const signal = (floor + energy[x] + 0.09 * grain) * (0.32 + grain);
          const hot = clamp((signal - 0.78) * 1.6);
          const pixel = (row * bins + x) * 4;
          for (let i = 0; i < 3; i++) image.data[pixel + i] = color[i] + (255 - color[i]) * hot;
          image.data[pixel + 3] = 255 * signal;
        }
      }
      ctx.putImageData(image, 0, 2 * channel * rows);
      ctx.putImageData(image, 0, (2 * channel + 1) * rows);
    }
    return { canvas, accent };
  }

  function waterfall(p) {
    const { ctx, w, h, accent, balance, base, time, progress, mode, duration = 5 } = p;
    if (spectrum?.accent !== accent) spectrum = buildSpectrum(accent);
    const phase = mode === 'reverse' ? 1 - progress : progress;
    const now = mode === 'idle' ? time : (mode === 'record' ? 5 : duration) * phase;
    const offset = Math.floor(rows * cycle(-now / 5));
    const half = Math.floor(h / 2);
    const gap = Math.min(4, Math.floor(h / 20));
    ctx.imageSmoothingEnabled = false;
    for (let i = 0; i < 2; i++) {
      ctx.globalAlpha = clamp(0.9 + (i ? balance : -balance) * 0.55);
      const y = i ? half + gap : 0;
      ctx.drawImage(spectrum.canvas, 0, 2 * i * rows + offset, bins, rows, 0, y, w, half - gap);
    }
    ctx.globalAlpha = 1;
    const shade = ctx.createLinearGradient(0, 0, 0, half);
    shade.addColorStop(0, fade(base, 0));
    shade.addColorStop(1, fade(base, 0.22));
    ctx.fillStyle = shade;
    ctx.fillRect(0, 0, w, half);
    ctx.translate(0, half);
    ctx.fillRect(0, 0, w, half);
    ctx.translate(0, -half);
    grid(p, 8, 6);
    ctx.fillStyle = fade(accent, 0.65);
    for (let i = 0; i <= 40; i++) {
      const tick = i % 5 ? 2 : gap * 2;
      ctx.fillRect(Math.floor(i * w / 40), half - tick / 2, 1, tick);
    }
    ctx.fillRect(0, 0, w, 1);
    ctx.fillRect(0, half + gap, w, 1);
  }

  let ir;

  function thermal({ ctx, w, h, time, accent, ink, spike }) {
    if (!ir) {
      const canvas = document.createElement('canvas');
      canvas.width = 32;
      canvas.height = 24;
      ir = canvas.getContext('2d');
    }
    const frame = ir.createImageData(32, 24);
    const palette = ['#151339', '#354aa5', '#4ecde5', accent, '#fbc56f', '#d6504c'].map(rgb);
    const cx = 18 + 2.8 * Math.sin(time * 0.36);
    const cy = 11 + 1.8 * Math.cos(time * 0.51);
    const dx = w / 32;
    const dy = h / 24;
    let min = Infinity;
    let tx, ty;
    for (let y = 0; y < 24; y++) {
      for (let x = 0; x < 32; x++) {
        const grain = noise(y * 32 + x) * 0.058;
        const wall = 0.57 + 0.071 * Math.sin(x * 0.54 + y * 0.16) + 0.065 * Math.cos(0.47 * y - x * 0.23);
        const warm = 0.31 * Math.exp(-((x - 4) ** 2 + (y - 16) ** 2) / 38);
        const drift = 1.2 * Math.sin(0.58 * y + time * 0.32);
        const d = (x - cx + drift) ** 2 + (y - cy) ** 2 * 0.48;
        const cold = (spike ? 0.86 : 0.64) * Math.exp(-d / (spike ? 38 : 22));
        const value = grain + wall + warm - cold;
        if (value < min) {
          min = value;
          tx = (x + 0.5) * dx;
          ty = (y + 0.5) * dy;
        }
        const pixel = (y * 32 + x) * 4;
        const level = clamp(value) * (palette.length - 1);
        const band = Math.min(Math.floor(level), palette.length - 2);
        const fraction = level - band;
        for (let i = 0; i < 3; i++) {
          frame.data[pixel + i] = palette[band][i] * (1 - fraction) + palette[band + 1][i] * fraction;
        }
        frame.data[pixel + 3] = 255;
      }
    }
    ir.putImageData(frame, 0, 0);
    ctx.imageSmoothingEnabled = false;
    ctx.drawImage(ir.canvas, 0, 0, w, h);
    const r = clamp(Math.min(dx, dy) * 1.5, 9, 22);
    ctx.beginPath();
    ctx.arc(tx, ty, r, 0, turn);
    for (const side of [-1, 1]) {
      line(ctx, tx + side * r * 0.53, ty, tx + side * r * 1.8, ty);
      line(ctx, tx, ty + side * r * 0.53, tx, ty + side * r * 1.8);
    }
    stroke(ctx, '#071333cc', 4);
    stroke(ctx, ink, 1.6);
    disk(ctx, tx, ty, 2, ink);
  }

  const plots = { waterfall, thermal, emf, clip };

  function draw(canvas, type, options = {}) {
    const w = canvas.width;
    const h = canvas.height;
    if (!w || !h || !Object.hasOwn(plots, type)) return;
    const ctx = canvas.getContext('2d');
    if (!ctx) return;
    const p = {
      time: 0, accent: '#78fbc2', ink: '#f0fff7', base: '#04100c', balance: 0,
      scanning: true, connected: true, progress: 0, mode: 'idle', ...options, ctx, type, w, h
    };
    for (const key of ['accent', 'ink', 'base']) {
      if (p[key].length === 4) p[key] = p[key].replace(/[0-9a-f]/gi, '$&$&');
    }
    ctx.save();
    ctx.resetTransform();
    ctx.lineJoin = 'round';
    ctx.fillStyle = p.base;
    ctx.fillRect(0, 0, w, h);
    if (!p.connected && (type === 'thermal' || type === 'emf')) grid(p, 8, 6);
    else plots[type](p);
    ctx.restore();
  }

  window.GhostPlots = { draw };
})();
