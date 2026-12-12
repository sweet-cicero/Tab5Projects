'use strict';

(() => {
  const { maker, owner, title, impact, sweep, chords, phase, ease, label, shade, light, ground, glyph, machine, iceCut } = window.GhostBootArt;

  // The T crosses the open side of the G. The stem stays clear of the crossbar.
  const monogramG = new Path2D('M160 -99L93 -166H-92L-168 -90V90L-92 166H92L168 90V8H68V55H115V70L70 115H-70L-115 70V-70L-70 -115H71L87 -99Z');
  const monogramT = new Path2D('M-81 -76H169V-18H40V89H-19V-18H-81Z');
  function mark(ctx, ms) {
    ctx.save();
    ctx.translate(982, 357);
    const open = ease(phase(ms, 0, 620));
    const progress = phase(ms, impact, sweep);
    const lock = phase(ms, chords[0], 310);
    const flash = Math.sin(Math.PI * lock);
    const size = .84 + .34 * open + .03 * flash;
    ctx.scale(size, size);
    ctx.globalAlpha = open;
    light(ctx, 0, 0, 303, 303, '#19ffb332');
    for (const [i, path] of [monogramG, monogramT].entries()) {
      ctx.save();
      const t = i ? phase(progress, .54, .46) : phase(progress, 0, .82);
      ctx.translate(0, (i ? -64 : 64) * (1 - open));
      ctx.strokeStyle = '#70ffd656';
      ctx.lineWidth = 2;
      ctx.stroke(path);
      const fill = i ? ['#fff', '#bef9e9', '#77dcc8'] : ['#beffea', '#69ffd7', '#12cfa6', '#168f87'];
      ctx.globalAlpha *= ease(phase(t, .26, .74));
      machine(ctx, path, shade(ctx, -166, 332, fill), '#99ffe4', 5);
      ctx.globalAlpha = open;
      ctx.strokeStyle = '#ddfff7';
      ctx.lineWidth = 3.4;
      if (t < 1) ctx.setLineDash([1 + (i ? 928 : 2120) * t, 2300]);
      ctx.stroke(path);
      ctx.restore();
    }
    if (flash) {
      ctx.globalAlpha = flash;
      light(ctx, 0, -50, 334, 40, '#e2fffba6');
    }
    ctx.restore();
  }

  function monogram(ctx, ms) {
    ground(ctx, '#0a2229');
    light(ctx, 986, 360, 530, 524, '#11645952');
    mark(ctx, ms);
    const open = ease(phase(ms, 0, 395));
    ctx.save();
    ctx.globalAlpha = open;
    label(ctx, maker, 76, 115, '500 34px Plex', '#81fbd4', 1, 'left');
    ctx.fillStyle = '#5df1c8';
    ctx.fillRect(449, 114, 244 * open, 2);
    ctx.restore();

    for (const [i, letter] of [...title].entries()) {
      const first = i < 5;
      const t = phase(ms, impact + i * 162, 419);
      if (!t) continue;
      ctx.save();
      ctx.translate(76 + (i % 5) * (first ? 127 : 161), first ? 190 : 360);
      ctx.scale(first ? 1.18 : 1.45, first ? 1.18 : 1.43);
      ctx.translate(0, (first ? -22 : 22) * (1 - ease(t)));
      const path = glyph[letter];
      const colors = first ? ['#f8ffff', '#d9f4f6', '#b7d7df'] : ['#92ffdd', '#62f4c4', '#3cc4a4'];
      ctx.lineWidth = 2.2;
      ctx.strokeStyle = '#bdffeb';
      if (t < 1) ctx.setLineDash([710 * ease(t), 720]);
      ctx.stroke(path);
      ctx.clip(path, 'evenodd');
      ctx.fillStyle = shade(ctx, 0, 120, colors);
      const height = 120 * ease(phase(t, .32, .68));
      ctx.fillRect(0, first ? 120 - height : 0, 95, height);
      if (height && height < 120) light(ctx, 46, first ? 120 - height : height, 125, 26, '#ffffff');
      ctx.restore();
    }

    const appear = ease(phase(ms, 1470, 580));
    ctx.save();
    ctx.globalAlpha = appear;
    label(ctx, owner, 76, 612 + 18 * (1 - appear), '600 36px Barlow', '#d7e9ed', .8, 'left');
    ctx.restore();
  }

  // Each path gives the beam one continuous route through the letter.
  const wire = {
    G: 'M89 15Q81 0 62 0H33Q0 0 0 34V86Q0 120 33 120H59Q92 120 92 86V65H50',
    H: 'M0 120V0V60H92V0V120',
    O: 'M46 0H56Q92 0 92 36V84Q92 120 56 120H36Q0 120 0 84V36Q0 0 36 0H46',
    S: 'M92 0H30Q0 0 0 30Q0 60 30 60H62Q92 60 92 90Q92 120 62 120H0',
    T: 'M0 0H92H46V120',
    R: 'M0 120V0H61Q92 0 92 32Q92 65 61 65H0H50L92 120',
    A: 'M0 120L41 5Q46 -6 51 5L92 120L77 79H15',
    P: 'M0 120V0H60Q92 0 92 34Q92 68 60 68H0'
  };
  const tracks = {};
  for (const [letter, data] of Object.entries(wire)) {
    const curve = document.createElementNS('http://www.w3.org/2000/svg', 'path');
    curve.setAttribute('d', data);
    tracks[letter] = { curve, path: new Path2D(data), length: curve.getTotalLength() };
  }

  function glow(ctx, path, width, core, edge) {
    ctx.save();
    ctx.lineWidth = width;
    ctx.strokeStyle = edge;
    ctx.shadowColor = edge;
    // Canvas uses device pixels for shadow blur, including in the filmstrip.
    ctx.shadowBlur = width * 2.2 * ctx.canvas.width / 1280;
    ctx.stroke(path);
    ctx.strokeStyle = core;
    ctx.lineWidth = width * .52;
    ctx.shadowBlur *= .28;
    ctx.stroke(path);
    ctx.restore();
  }

  function pulse(ctx, ms) {
    ground(ctx, '#0a292e');
    const wake = ease(phase(ms, 0, impact));
    const progress = phase(ms, impact, sweep);
    const power = ease(phase(ms, 100, 380));
    ctx.save();
    ctx.globalAlpha = power;
    label(ctx, maker, 640, 116, '500 34px Plex', '#9bf9db', 2);
    ctx.restore();
    ctx.lineJoin = 'round';
    ctx.lineCap = 'round';
    for (const [i, letter] of [...title].entries()) {
      const t = phase(progress * title.length, i, 1);
      if (!t) continue;
      const { path, length, curve } = tracks[letter];
      ctx.save();
      ctx.translate(79 + 123 * i + (i >= 5 ? 50 : 0), 215);
      if (t < 1) ctx.setLineDash([t * length, length + 2]);
      glow(ctx, path, 13, '#ecfff6', '#4cfbcc');
      if (t < 1) {
        const { x, y } = curve.getPointAtLength(t * length);
        light(ctx, x, y, 61, 61, '#55ffc7b0');
        light(ctx, x, y, 19, 19, '#ffffff');
      }
      ctx.restore();
    }
    const signal = new Path2D();
    const end = ms < impact ? 640 * (1 - wake) : 1280 * progress;
    const attack = phase(ms, chords[0], 520);
    const energy = 1 + .35 * Math.sin(attack * Math.PI);
    const amplitude = (x, t) => Math.exp(-(((x - t) / 97) ** 2));
    let spot = 458;
    for (let x = 0; x <= 1280; x += 2) {
      const gain = .08 + .34 * amplitude(x, 301) + amplitude(x, 643) + .45 * amplitude(x, 933);
      const offset = (x - 640) * .075 + 2 * (1 - attack);
      const y = 458 + wake * gain * energy * (44 * Math.sin(offset) + 19 * Math.sin(offset * 2.11));
      if (x <= end) spot = y;
      if (x === 0) signal.moveTo(x, y);
      else signal.lineTo(x, y);
    }
    ctx.save();
    ctx.globalAlpha = .22;
    glow(ctx, signal, 2.5, '#64ffe5', '#19b395');
    ctx.globalAlpha = 1;
    ctx.beginPath();
    ctx.rect(0, 340, end, 222);
    ctx.clip();
    glow(ctx, signal, 4, '#fff8e0', '#ffbc62');
    ctx.restore();
    if (end < 1280) {
      light(ctx, end, spot, 48, 48, '#ffd49386');
      light(ctx, end, spot, 13, 13, '#ffffff');
    }
    const settle = ease(phase(ms, 1430, 590));
    ctx.save();
    ctx.globalAlpha = settle;
    label(ctx, owner, 640, 599 + 12 * (1 - settle), '500 32px Plex', '#d7f4ed', 0);
    ctx.restore();
  }

  window.primaryBoots = [
    { name: 'Ice Cut', draw: iceCut },
    { name: 'Monogram', draw: monogram },
    { name: 'Pulse', draw: pulse }
  ];
})();
