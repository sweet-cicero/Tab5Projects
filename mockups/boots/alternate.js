'use strict';

(() => {
  const maker = 'Official DON-tech';
  const owner = 'Property of Donald Lloyd Massey III';
  const title = 'GHOSTTRAP';

  function phase(ms, start, duration) {
    return Math.min(1, Math.max(0, (ms - start) / duration));
  }

  function settle(t) {
    return 1 - (1 - t) ** 3;
  }

  function gradient(ctx, y, height, ...colors) {
    const fill = ctx.createLinearGradient(0, y, 0, y + height);
    colors.forEach((color, i) => fill.addColorStop(i / (colors.length - 1), color));
    return fill;
  }

  function light(ctx, x, y, rx, ry, color) {
    ctx.save();
    ctx.translate(x, y);
    ctx.scale(rx, ry);
    const fill = ctx.createRadialGradient(0, 0, 0, 0, 0, 1);
    fill.addColorStop(0, color);
    fill.addColorStop(1, color.slice(0, 7) + '00');
    ctx.fillStyle = fill;
    ctx.fillRect(-1, -1, 2, 2);
    ctx.restore();
  }

  function background(ctx, color) {
    ctx.fillStyle = '#07111e';
    ctx.fillRect(0, 0, 1280, 720);
    light(ctx, 640, 360, 824, 470, color);
  }

  function label(ctx, text, x, y, font, color, tracking = 0, align = 'center') {
    ctx.save();
    ctx.fillStyle = color;
    ctx.textAlign = align;
    ctx.textBaseline = 'middle';
    ctx.letterSpacing = tracking + 'px';
    ctx.font = font;
    ctx.fillText(text, x, y);
    ctx.restore();
  }

  // The open ends follow the circular scale. Draw each stroke from its first point.
  const face = {
    G: 'M80 24 A41 41 0 1 0 82 66 V47 H48',
    H: 'M7 0 V94 M7 47 H85 M85 0 V94',
    O: 'M46 6 A41 41 0 1 1 45.99 6 Z',
    S: 'M85 9 H27 C2 9 2 47 27 47 H65 C90 47 90 85 65 85 H7',
    T: 'M0 9 H92 M46 9 V94',
    R: 'M7 94 V10 H62 A21 21 0 0 1 62 52 H7 M49 52 L86 90',
    A: 'M7 94 V44 A39 39 0 0 1 85 44 V94 M7 60 H85',
    P: 'M10 94 V10 H59 A23 23 0 0 1 59 56 H10'
  };
  const strokes = [...title].map(letter => new Path2D(face[letter]));

  function arc(ctx, radius, start, end, width, color) {
    ctx.beginPath();
    ctx.arc(0, 0, radius, start, end);
    ctx.lineWidth = width;
    ctx.strokeStyle = color;
    ctx.stroke();
  }

  function scale(ctx, ms, side) {
    const start = settle(phase(ms, 0, 490));
    const angle = .925 * start;
    const turn = side * (1 - phase(ms, 225, 1715));
    ctx.save();
    ctx.translate(640, 360);
    if (side < 0) ctx.rotate(Math.PI);
    const up = -Math.PI / 2;
    arc(ctx, 309, up - angle, up + angle, 1.5, '#386674');
    arc(ctx, 273, up - angle, up + angle, 2, '#386674');
    arc(ctx, 264, up - angle * .7, up + angle * .7, 9, '#164253');
    for (let i = -70; i <= 70; i++) {
      const a = Math.PI * i / 96 + turn * 1.07;
      if (Math.abs(a) > angle) continue;
      const major = i % 6 === 0;
      ctx.save();
      ctx.rotate(a);
      ctx.fillStyle = major ? '#99dfed' : '#457c94';
      ctx.fillRect(major ? -1.6 : -1, -303, major ? 3.2 : 2, major ? 24 : 11);
      ctx.restore();
    }
    for (let i = -3; i <= 3; i++) {
      const a = i * .22 - turn * 1.4;
      if (Math.abs(a) > angle * .7) continue;
      const edge = Math.min(.085, angle * .7 - Math.abs(a));
      arc(ctx, 264, up + a - edge, up + a + edge, 9, i ? '#3098a3' : '#66fbe1');
    }

    ctx.rotate(turn * angle * .95);
    light(ctx, 0, -288, 68, 78, '#3ffce54d');
    ctx.fillStyle = '#6bfbdc';
    ctx.fillRect(-2, -311, 4, 64);
    ctx.fill(new Path2D('M-12 -327 H12 L0 -312 Z M-9 -238 H9 L0 -248 Z'));
    ctx.restore();
  }

  function phaseDial(ctx, ms) {
    background(ctx, '#123443');
    scale(ctx, ms, 1);
    scale(ctx, ms, -1);
    const appear = settle(phase(ms, 120, 610));
    ctx.save();
    ctx.globalAlpha = appear;
    label(ctx, maker, 640, 230, '700 38px Barlow', '#6bedd5', 2.5);
    label(ctx, owner, 640, 493, '600 36px Barlow', '#d2ecf4', .9);
    for (const side of [-1, 1]) {
      ctx.save();
      ctx.translate(640, 360);
      ctx.scale(side, 1);
      ctx.fillStyle = '#3e8190';
      ctx.fillRect(206, -130, 328 * appear, 2);
      ctx.fillRect(327, 133, 207 * appear, 2);
      ctx.fillStyle = '#78ead4';
      ctx.fillRect(202 + 328 * appear, -133, 8, 8);
      ctx.fillRect(323 + 207 * appear, 130, 8, 8);
      ctx.restore();
    }
    ctx.restore();

    for (const [i, path] of strokes.entries()) {
      const t = phase(ms, 225 + i * 162, 410);
      if (!t) continue;
      ctx.save();
      ctx.translate(640 + ((i - 4) * 117 + (i < 5 ? -24 : 24)) * 1.04, 360);
      ctx.scale(1.04, 1.04);
      ctx.rotate((i % 2 ? -1 : 1) * (1 - settle(t)) * 1.6);
      ctx.translate(-46, -47);
      ctx.lineWidth = 18;
      ctx.lineJoin = 'round';
      if (t < 1) {
        const radius = 116 * Math.sin(Math.PI * t);
        light(ctx, 46, 47, radius, radius, '#45eaf35e');
        ctx.setLineDash([280 * settle(t), 300]);
      }
      ctx.strokeStyle = i < 5 ? gradient(ctx, 0, 94, '#ffffff', '#c5e3f5')
        : gradient(ctx, 0, 94, '#93ffe9', '#36d6d4');
      ctx.stroke(path);
      ctx.restore();
    }
  }

  function plate(ctx, x, y, w, h, r, fill) {
    ctx.beginPath();
    ctx.roundRect(x, y, w, h, r);
    ctx.fillStyle = fill;
    ctx.fill();
  }

  function flap(ctx, letter, upper, depth) {
    if (depth <= 0) return;
    ctx.save();
    ctx.scale(1, depth);
    const y = upper ? -104 : 2;
    const enamel = upper ? ['#405268', '#243348', '#162230'] : ['#26364b', '#1e2b3b', '#192333'];
    plate(ctx, -57, y, 114, 102, 6, gradient(ctx, y, 102, ...enamel));
    ctx.clip();
    ctx.lineWidth = 2;
    ctx.strokeStyle = upper ? '#b1cded58' : '#bfd7f123';
    ctx.stroke();
    if (letter) {
      const ink = upper ? ['#ffecae', '#ffbd55'] : ['#ffd27a', '#ffac37'];
      ctx.font = '800 199px Barlow';
      const bounds = ctx.measureText(letter);
      const height = bounds.actualBoundingBoxAscent + bounds.actualBoundingBoxDescent;
      const w = Math.min(88, bounds.width * .86);
      ctx.scale(w / (bounds.actualBoundingBoxLeft + bounds.actualBoundingBoxRight), 148 / height);
      ctx.fillStyle = gradient(ctx, upper ? -height / 2 : 0, height / 2, ...ink);
      ctx.fillText(letter, (bounds.actualBoundingBoxLeft - bounds.actualBoundingBoxRight) / 2,
        (bounds.actualBoundingBoxAscent - bounds.actualBoundingBoxDescent) / 2);
    }
    ctx.restore();
  }

  function splitFlap(ctx, ms) {
    background(ctx, '#203148');
    const open = settle(phase(ms, 0, 310));
    ctx.save();
    ctx.translate(640, 358);
    ctx.scale(.96 + .04 * open, .96 + .04 * open);
    plate(ctx, -602, -122, 1204, 246, 16, gradient(ctx, -122, 246, '#56667b', '#101925', '#37475e'));
    plate(ctx, -600, -120, 1200, 242, 14, '#111c28');
    plate(ctx, -590, -110, 1180, 221, 11, '#030913');

    for (const [i, letter] of [...title].entries()) {
      const t = phase(ms, 225 + i * 175, 315);
      const depth = Math.cos(t * Math.PI);
      ctx.save();
      ctx.translate((i - 4) * 126 + (i < 5 ? -22 : 22), 0);
      // The front half hides the new letter until the flap turns past its axis.
      flap(ctx, t ? letter : '', true, 1);
      flap(ctx, t < 1 ? '' : letter, false, 1);
      if (t > 0 && t < 1) flap(ctx, depth > 0 ? '' : letter, depth > 0, Math.abs(depth));

      for (const x of [-59, 52]) {
        plate(ctx, x, -12, 7, 24, 2, gradient(ctx, -12, 24, '#070c15', '#648099', '#0c1622'));
      }
      if (t > 0 && t < 1) {
        ctx.globalAlpha = Math.sin(t * Math.PI);
        light(ctx, 0, 0, 102, 152, '#ffb63538');
      }
      ctx.restore();
    }

    ctx.globalAlpha = open;
    ctx.fillStyle = '#637b93';
    ctx.fillRect(-170, -184, 769, 2);
    ctx.fillRect(-600, 182, 442, 2);
    ctx.fillStyle = '#ffbf5f';
    ctx.fillRect(-600, 180, 114, 6);
    ctx.fillRect(485, -186, 114, 6);
    ctx.transform(1, 0, -.28, 1, -48, 0);
    for (let i = 0; i < 3; i++) ctx.fillRect(-592 + i * 19, -201, 12, 36);
    ctx.restore();

    ctx.save();
    ctx.globalAlpha = open;
    label(ctx, maker, 117, 175, '700 42px Barlow', '#ffca75', 2, 'left');
    label(ctx, owner, 1240, 541, '500 34px Plex', '#d8e9f7', .4, 'right');
    ctx.restore();
  }

  // Each trace starts at a solder pad. Reflect the traces across the center lines.
  const traces = [
    [407, 23, 648, 0],
    [444, 57, 648, 0],
    [450, 95, 512, 74],
    [380, 136, 481, 78],
    [397, 169, 469, 91],
    [360, 207, 443, 74],
    [255, 241, 365, 137],
    [211, 269, 344, 137]
  ];

  function tracks(ctx, ms, side, row) {
    ctx.save();
    ctx.translate(640, 360);
    ctx.scale(side, row);
    ctx.lineJoin = 'round';
    for (const [i, [pad, y, bend, rise]] of traces.entries()) {
      // The owner line needs more room than the maker line.
      const x = row > 0 ? Math.max(320, pad) : pad;
      const t = phase(ms, (row < 0 ? 0 : 850) + (side < 0 ? 0 : 470) + 26 * i, 440);
      const bright = i % 3 === 0;
      ctx.beginPath();
      ctx.moveTo(x, y);
      ctx.lineTo(bend, y);
      ctx.lineTo(bend + rise, y + rise);
      ctx.lineTo(648, y + rise);
      ctx.lineWidth = bright ? 4 : 2;
      ctx.strokeStyle = '#233e64';
      ctx.stroke();
      ctx.save();
      ctx.globalAlpha = t;
      ctx.strokeStyle = bright ? '#229fdc' : '#25618c';
      ctx.stroke();
      ctx.restore();
      if (t > 0 && t < 1) {
        // A short highlight travels from the left edge to the lettering and out to the right.
        const length = 648 - x + rise * (Math.SQRT2 - 1);
        ctx.setLineDash([64, length + 64]);
        ctx.lineDashOffset = 64 - (side < 0 ? 1 - t : t) * (length + 64);
        ctx.strokeStyle = '#b9faff';
        ctx.stroke();
        ctx.setLineDash([]);
      }
      ctx.beginPath();
      ctx.arc(x, y, bright ? 8 : 5, 0, Math.PI * 2);
      ctx.fillStyle = '#071528';
      ctx.fill();
      ctx.strokeStyle = t < .4 ? '#233e64' : bright ? '#77f1ff' : '#3f80b2';
      ctx.stroke();
      light(ctx, x, y, 38, 38, '#10afff' + (bright ? '47' : '18'));
    }
    ctx.restore();
  }

  function circuitWord(ctx, word, y, t, upper) {
    if (!t) return;
    ctx.save();
    ctx.translate(640, y);
    ctx.transform(1, 0, -.14, 1, 0, 0);
    ctx.font = '800 215px Barlow';
    ctx.letterSpacing = '6px';
    const box = ctx.measureText(word);
    const w = box.actualBoundingBoxRight + box.actualBoundingBoxLeft;
    const h = box.actualBoundingBoxAscent + box.actualBoundingBoxDescent;
    const x = (box.actualBoundingBoxLeft - box.actualBoundingBoxRight) / 2;
    const base = (box.actualBoundingBoxAscent - box.actualBoundingBoxDescent) / 2;
    ctx.scale(665 / w, 166 / h);

    // The bands advance at different speeds. The last band ends with the sound sweep.
    if (t < 1) {
      ctx.save();
      ctx.globalAlpha = Math.min(1, (1 - t) * 8, t * 8);
      light(ctx, (t * 1.25 - .625) * w, 0, 150, 178, '#28bfff99');
      ctx.restore();
    }
    ctx.beginPath();
    const bands = 12;
    for (let i = 0; i < bands; i++) {
      const front = Math.max(0, Math.min(1, t * 1.25 - (i * 5 % bands) / 44));
      ctx.rect(-w / 2 - 12, (i / bands - .5) * (h + 32), front * (w + 24), (h + 32) / bands + .5);
    }
    ctx.clip();
    ctx.fillStyle = '#183a74';
    ctx.fillText(word, x, base + 7);
    ctx.fillStyle = upper ? gradient(ctx, -h / 2, h, '#ffffff', '#e6f7ff', '#9cb9e5')
      : gradient(ctx, -h / 2, h, '#77f4ff', '#2ac1ff', '#237df3');
    ctx.fillText(word, x, base);
    ctx.lineWidth = 1.8;
    ctx.strokeStyle = upper ? '#eaffff' : '#76e9ff';
    ctx.strokeText(word, x, base);
    ctx.restore();
  }

  function circuit(ctx, ms) {
    background(ctx, '#102c53');
    for (const side of [-1, 1]) {
      tracks(ctx, ms, side, -1);
      tracks(ctx, ms, side, 1);
    }
    ctx.save();
    ctx.globalAlpha = settle(phase(ms, 0, 640));
    label(ctx, maker, 640, 91, '500 32px Plex', '#7feeff', 1.4);
    label(ctx, owner, 640, 629, '600 38px Barlow', '#c7defe', 1.2);
    ctx.restore();
    circuitWord(ctx, 'GHOST', 262, phase(ms, 225, 940), true);
    circuitWord(ctx, 'TRAP', 452, phase(ms, 1000, 940), false);
  }

  window.alternateBoots = [
    { name: 'Phase Dial', draw: phaseDial },
    { name: 'Split Flap', draw: splitFlap },
    { name: 'Circuit', draw: circuit }
  ];
})();
