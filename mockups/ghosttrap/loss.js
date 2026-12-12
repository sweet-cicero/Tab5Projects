'use strict';

(() => {
  // Scale the 5.6-second animation and its sound by the same factor.
  const duration = 3000;
  const timeScale = duration / 5600;

  // Each line travels along its own axis to form a letter.
  const letters = {
    G: [[81,0],[16,0],[0,16],[0,76],[16,92],[81,92],[81,38],[39,38],[39,56],[60,56],[60,73],[21,73],[21,19],[81,19]],
    H: [[0,0],[21,0],[21,36],[61,36],[61,0],[82,0],[82,92],[61,92],[61,55],[21,55],[21,92],[0,92]],
    O: [[0,16],[16,0],[66,0],[82,16],[82,76],[66,92],[16,92],[0,76]],
    S: [[80,0],[14,0],[0,14],[0,45],[12,56],[59,56],[59,73],[0,73],[0,92],[66,92],[80,78],[80,49],[68,37],[21,37],[21,19],[80,19]],
    T: [[0,0],[84,0],[84,19],[53,19],[53,92],[31,92],[31,19],[0,19]],
    R: [[0,0],[66,0],[82,16],[82,45],[68,59],[61,59],[84,92],[59,92],[37,60],[21,60],[21,92],[0,92]],
    A: [[0,92],[0,16],[16,0],[66,0],[82,16],[82,92],[61,92],[61,62],[21,62],[21,92]],
    P: [[0,0],[66,0],[82,16],[82,46],[66,62],[21,62],[21,92],[0,92]],
  };
  const holes = {
    O: [[22,19],[60,19],[60,73],[22,73]],
    R: [[21,19],[61,19],[61,41],[21,41]],
    A: [[21,19],[61,19],[61,44],[21,44]],
    P: [[21,19],[61,19],[61,43],[21,43]],
  };

  function compose(text, y) {
    const strokes = [];
    let x = 0;
    for (const letter of text) {
      if (letter === ' ') { x += 32; continue; }
      for (const points of [letters[letter], holes[letter]].filter(Boolean)) {
        const coords = points.map(([u, v]) => [x + u + (92 - v) * .16, v + y]);
        coords.forEach(([x1, y1], i) => {
          const [x2, y2] = coords[(i + 1) % coords.length];
          strokes.push({ x1, y1, x2, y2 });
        });
      }
      x += Math.max(...letters[letter].map(([u]) => u)) + 12;
    }
    return { strokes, width: x + 3, y };
  }

  const landscape = [compose('GHOST TRAP', -94)];
  const portrait = [compose('GHOST', -146), compose('TRAP', -27)];

  function drawLine(ctx, label, elapsed, color) {
    const { strokes, width } = label;
    const head = width * elapsed;
    ctx.save();
    ctx.translate(-width / 2, 0);
    ctx.lineJoin = 'bevel';
    ctx.lineCap = 'square';
    for (const [i, line] of strokes.entries()) {
      const { x1, y1, x2, y2 } = line;
      const dist = head - (x1 + x2) / 2;
      if (dist < -120) continue;
      const k = Math.max(0, -dist / 123);
      const len = Math.hypot(x2 - x1, y2 - y1);
      const slide = ((i % 3 === 0 ? -1 : 1) * (190 + i * 13 % 270) * k * k) / len;
      const dx = (x2 - x1) * slide;
      const dy = (y2 - y1) * slide;
      ctx.globalAlpha = Math.min(1, 1.08 - k);
      ctx.strokeStyle = dist < 38 ? '#eaffff' : color;
      ctx.beginPath();
      ctx.moveTo(x1 + dx, y1 + dy);
      ctx.lineTo(x2 + dx, y2 + dy);
      ctx.stroke();
      if (Math.abs(dist) < 48 && len > 20) {
        ctx.save();
        ctx.translate((x1 + x2) / 2 + dx, (y1 + y2) / 2 + dy);
        ctx.rotate(Math.atan2(y2 - y1, x2 - x1));
        ctx.globalAlpha = .58 * (1 - Math.abs(dist) / 48);
        const beam = ctx.createLinearGradient(-142, 0, 145, 0);
        beam.addColorStop(0, '#096cff00');
        beam.addColorStop(.5, '#378bff');
        beam.addColorStop(1, '#096cff00');
        ctx.fillStyle = beam;
        ctx.fillRect(-142, -4, 287, 8);
        ctx.restore();
      }
    }
    if (elapsed < 1.05 && elapsed > -.03) {
      ctx.globalAlpha = .95;
      ctx.translate(head, label.y + 46);
      ctx.scale(.32, 1);
      const light = ctx.createRadialGradient(0, 0, 0, 0, 0, 148);
      light.addColorStop(0, '#cbfeff');
      light.addColorStop(.26, '#298cff91');
      light.addColorStop(1, '#1360df00');
      ctx.fillStyle = light;
      ctx.fillRect(-148, -148, 296, 296);
      ctx.fillStyle = '#a6ffffb3';
      ctx.fillRect(-1.6, -75, 3.2, 150);
    }
    ctx.restore();
  }

  function draw(canvas, state, elapsed, reduced) {
    if (elapsed >= duration) return false;
    const tall = state.portrait;
    const w = tall ? 720 : 1280;
    const h = tall ? 1280 : 720;
    if (canvas.width !== w) {
      canvas.width = w;
      canvas.height = h;
    }
    const ctx = canvas.getContext('2d');
    const t = reduced ? 5.6 : Math.max(0, elapsed) / (1000 * timeScale);
    ctx.clearRect(0, 0, w, h);
    if (t < .42) {
      ctx.fillStyle = '#b8ffed';
      ctx.globalAlpha = .24 * (1 - t / .42);
      for (let i = 0; i < 70; i++) {
        ctx.fillRect(Math.random() * w, h / 2 + (Math.random() - .5) * h * (1 - t / .42), Math.random() * 265, 1 + Math.random() * 3);
      }
      ctx.fillRect(0, h / 2, w, 3);
      ctx.globalAlpha = 1;
    } else {
      const labels = tall ? portrait : landscape;
      const progress = (t - .42) / 3.2;
      ctx.save();
      ctx.translate(w / 2, h / 2);
      const scale = (w * (tall ? .74 : .66)) / labels[0].width;
      ctx.scale(scale, scale);
      // Keep thin outlines visible when the browser scales down the tablet.
      ctx.lineWidth = Math.max(1.9, 1.25 * w / (scale * (canvas.clientWidth || w)));
      for (const [i, label] of labels.entries()) {
        const phase = tall ? (i ? (progress - .58) / .42 : progress / .58) : progress;
        drawLine(ctx, label, phase * 1.12 - .06, Ghost.concepts[state.design].color);
      }
      ctx.restore();
    }
    return true;
  }

  Ghost.boot = { draw, timeScale };
})();
