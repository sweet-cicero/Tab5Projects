'use strict';

(() => {
  const { abs, cos, exp, floor, max, min, PI, round, sin } = Math;
  const width = 320, height = 180, pixels = width * height;
  const cols = 24, rows = 14, size = cols * rows;
  const threshold = 36;
  const grid = new Uint16Array(pixels), counts = new Uint8Array(size);
  for (let i = 0; i < pixels; i++) {
    grid[i] = floor(floor(i / width) * rows / height) * cols + floor(i % width * cols / width);
    counts[grid[i]]++;
  }

  // Use the Tab5 noise limit and fade rate. Count only the current change for the area.
  function analyze(frame, background = frame, trail = []) {
    const sums = new Uint16Array(size);
    let total = 0, up = 0, down = 0, moved = 0;
    for (let i = 0; i < pixels; i++) {
      total += frame[i];
      const delta = frame[i] - background[i];
      if (delta > 15) up++;
      if (delta < -15) down++;
      const change = min(255, max(0, abs(delta) - 15) * 4);
      if (change >= threshold) moved++;
      sums[grid[i]] += change;
    }
    const light = round(100 * total / (pixels * 255));
    if (light < 8) return { kind: 'dark', light, level: 0, cells: Array(size).fill(0) };
    // A change in the same direction across most of the image usually indicates a change in exposure.
    if (max(up, down) > .75 * pixels) {
      return { kind: 'light', light, level: 0, cells: Array(size).fill(28) };
    }
    const level = round(100 * moved / pixels);
    const cells = Array.from(sums, (sum, i) => max(round(sum / counts[i]), (trail[i] * 172) >> 8));
    return { kind: level ? 'motion' : 'still', light, level, cells };
  }

  // The test pattern crosses the grid in 3.5 seconds. Each time gives the same reading for replay.
  function demo(t, kind = 'motion') {
    const p = t / 3.5 - floor(t / 3.5), pulse = sin(PI * p);
    const light = kind === 'dark' ? 3 : kind === 'light' ? round(68 + 24 * pulse) : 47;
    const scale = .64 + .36 * pulse * pulse;
    const peak = (x, y) => exp(-(x*x + y*y) / (scale*scale));
    let moved = 0;
    const cells = Array.from({ length: size }, (_, i) => {
      if (kind === 'dark') return 0;
      if (kind === 'light') return round(20 + 12 * pulse);
      const x = i % cols + .5, y = floor(i / cols) + .5;
      const wave = cos(1.01*x - .76*y + 17*p) + sin(1.3*y + 5*p);
      if (kind === 'still') return round(5 + 2.5 * wave);
      const u = x + 4 - 32*p, v = y - 7 - 1.1*sin(2*PI*p + .4);
      const signal = peak((u - .6*v)/2.8, (v + .25)/3.1) +
        .57 * peak((u + 4.5)/3.8, (v + 1.9 - .2*u)/2.15) +
        .61 * peak((u + 3.1)/3.2, (v - 2.3 + .12*u)/2.1);
      const value = min(255, round(252 * pulse * signal * (.91 + .09 * wave)));
      if (value >= threshold) moved++;
      return value;
    });
    return { kind, light, level: round(100 * moved / size), cells };
  }

  let camera = null;
  const active = () => camera?.timer != null;
  const sample = () => camera?.reading ?? null;
  const snapshot = reading => camera && camera.reading === reading ? camera.image : null;

  function recordFrames(enabled) {
    if (!camera) return;
    // Do not use a preview frame from before the user started Capture.
    camera.reading = camera.image = null;
    camera.record = enabled;
  }

  // Use the tablet's RGB565 frame size. Keep the full resolution for motion detection.
  function pack(rgba) {
    const data = new Uint16Array(pixels / 4);
    let i = 0;
    for (let y = 0; y < height; y += 2) {
      for (let x = 0; x < width; x += 2) {
        const p = (y * width + x) * 4;
        data[i++] = ((rgba[p] & 248) << 8) | ((rgba[p+1] & 252) << 3) | (rgba[p+2] >> 3);
      }
    }
    return data;
  }

  function clearPreviews(run, all = false) {
    for (const canvas of run.previews) {
      if (!all && canvas.isConnected) continue;
      canvas.getContext('2d').clearRect(0, 0, canvas.width, canvas.height);
      run.previews.delete(canvas);
    }
  }

  function stop() {
    const run = camera;
    camera = null;
    if (!run) return;
    if (run.timer != null) clearInterval(run.timer);
    run.stream?.getTracks().forEach(track => track.stop());
    if (run.video) run.video.srcObject = null;
    if (run.ctx) run.ctx.canvas.width = 0;
    run.image = null;
    run.background?.fill(0);
    clearPreviews(run, true);
  }

  function measure(run) {
    const { ctx, video, background } = run;
    clearPreviews(run);
    ctx.drawImage(video, 0, 0, width, height);
    const image = ctx.getImageData(0, 0, width, height);
    const rgba = image.data;
    ctx.clearRect(0, 0, width, height);
    const frame = new Uint8Array(pixels);
    for (let i = 0, j = 0; i < pixels; i++, j += 4) {
      frame[i] = (77 * rgba[j] + 150 * rgba[j+1] + 29 * rgba[j+2]) >> 8;
    }
    const reading = analyze(frame, background, run.reading?.cells);
    run.reading = reading;
    run.image = run.record ? pack(rgba) : null;
    // Reset the background after an exposure change so the change cannot trigger a motion event.
    if (!background || reading.kind === 'light' || reading.kind === 'dark') run.background = frame;
    else for (let i = 0; i < pixels; i++) background[i] = (3 * background[i] + frame[i] + 2) >> 2;
  }

  async function start(onEnd) {
    stop();
    const run = camera = { previews: new Set() };
    function end() {
      if (camera !== run) return;
      stop();
      onEnd?.();
    }
    try {
      const stream = await navigator.mediaDevices.getUserMedia({
        video: { width: { ideal: 640 }, height: { ideal: 360 }, facingMode: 'environment' }, audio: false,
      });
      // The user can leave the camera screen before the browser grants permission.
      if (camera !== run) {
        stream.getTracks().forEach(track => track.stop());
        return false;
      }
      run.stream = stream;
      const track = stream.getVideoTracks()[0];
      if (!track || track.readyState === 'ended') { stop(); return false; }
      track.addEventListener('ended', end, { once: true });
      const video = run.video = document.createElement('video');
      video.playsInline = video.muted = true;
      video.srcObject = stream;
      await video.play();
      if (camera !== run) return false;
      const canvas = document.createElement('canvas');
      canvas.width = width;
      canvas.height = height;
      run.ctx = canvas.getContext('2d', { willReadFrequently: true });
      measure(run);
      run.timer = setInterval(() => {
        try { measure(run); } catch { end(); }
      }, 1000 / 15);
      return true;
    } catch {
      if (camera === run) stop();
      return false;
    }
  }
  globalThis.addEventListener?.('pagehide', stop);

  let overlay, scratch, unpacked;
  function surface(w,h) {
    const canvas = document.createElement('canvas');
    canvas.width = w;
    canvas.height = h;
    return canvas.getContext('2d');
  }

  function trails(ctx, cells, w, h) {
    // Interpolate the small grid to keep the camera detail visible under the trail.
    overlay ??= surface(cols, rows);
    overlay.clearRect(0, 0, cols, rows);
    cells.forEach((value, i) => {
      if (value < 16) return;
      overlay.fillStyle = value > 195 ? '#ffbd52' : value > 116 ? '#b7ff9c' : '#2bfbd8';
      overlay.globalAlpha = min(.65, value / 320);
      overlay.fillRect(i % cols, floor(i / cols), 1, 1);
    });
    ctx.imageSmoothingEnabled = true;
    ctx.drawImage(overlay.canvas, 0, 0, w, h);
  }

  function draw(canvas, reading, mode = 'trail', image = null) {
    const { width: w, height: h } = canvas;
    const ctx = canvas.getContext('2d');
    if (!w || !h || !ctx) return;
    const dx = w / cols, dy = h / rows, unit = min(dx, dy);
    const red = mode === 'red', mask = mode === 'mask';
    const preview = active() && (mode === 'live' || mode === 'raw');
    ctx.save();
    ctx.resetTransform();
    if (preview || image) {
      if (image) {
        scratch ??= surface(width / 2, height / 2);
        unpacked ??= scratch.createImageData(width / 2, height / 2);
        const rgba = unpacked.data;
        for (let i = 0, j = 0; i < image.length; i++) {
          const pixel = image[i];
          rgba[j++] = (pixel >> 11) * 255 / 31;
          rgba[j++] = ((pixel >> 5) & 63) * 255 / 63;
          rgba[j++] = (pixel & 31) * 255 / 31;
          rgba[j++] = 255;
        }
        scratch.putImageData(unpacked, 0, 0);
        rgba.fill(0);
        ctx.drawImage(scratch.canvas, 0, 0, w, h);
        scratch.clearRect(0, 0, width / 2, height / 2);
      } else {
        camera.previews.add(canvas);
        ctx.drawImage(camera.video, 0, 0, w, h);
      }
      if (mode !== 'raw') trails(ctx, reading.cells, w, h);
      ctx.restore();
      return;
    }
    camera?.previews.delete(canvas);
    ctx.fillStyle = red ? '#11080a' : mask ? '#070809' : '#071114';
    ctx.fillRect(0, 0, w, h);

    const line = max(1, round(unit / 23));
    const tint = red ? '#ff654d' : mask ? '#ffffff' : '#86e3d3';
    for (let axis = 0; axis < 2; axis++) {
      const count = axis ? rows : cols, span = axis ? w : h;
      for (let i = 1; i < count; i++) {
        const at = round(i * (axis ? dy : dx));
        const major = i % (axis ? 7 : 4) === 0;
        const tick = round(unit * (major ? .42 : .2));
        ctx.fillStyle = tint + (major ? '2c' : '15');
        if (axis) ctx.fillRect(0, at, span, line);
        else ctx.fillRect(at, 0, line, span);
        ctx.fillStyle = tint + (major ? 'b0' : '63');
        for (const edge of [0, span - tick]) {
          if (axis) ctx.fillRect(edge, at, tick, line);
          else ctx.fillRect(at, edge, line, tick);
        }
      }
    }

    const cells = reading?.cells || [];
    const gap = max(1, round(unit * .075));
    cells.forEach((value, i) => {
      if (!value || (mask && value < threshold)) return;
      const x = (i % cols + .5) * dx, y = (floor(i / cols) + .5) * dy;
      const color = mask ? '#ffffff' : red ? (value > 190 ? '#ff8055' : '#ff3423') :
        value > 208 ? '#ffc45b' : value > 162 ? '#bcffc4' : value > 98 ? '#66ffca' : '#21dbba';
      if (!mask && value > 110) {
        const r = unit * 1.85;
        const glow = ctx.createRadialGradient(x, y, 0, x, y, r);
        glow.addColorStop(0, color + '50');
        glow.addColorStop(1, color + '00');
        ctx.fillStyle = glow;
        ctx.fillRect(x-r, y-r, 2*r, 2*r);
      }
      ctx.fillStyle = color;
      ctx.globalAlpha = mask ? 1 : min(1, value / 210);
      ctx.fillRect(x - dx/2 + gap, y - dy/2 + gap, dx - 2*gap, dy - 2*gap);
      ctx.globalAlpha = 1;
    });
    ctx.restore();
  }

  Ghost.motion = { start, stop, active, sample, recordFrames, snapshot, draw, demo, analyze };
})();
