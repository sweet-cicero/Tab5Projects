'use strict';

window.GhostBootArt = (() => {
  const maker = 'Official DON-tech';
  const owner = 'Property of Donald Lloyd Massey III';
  const title = 'GHOSTTRAP';
  // The impact, the sweep, and the three chords follow the three-second boot sound.
  const impact = 225;
  const sweep = 1715;
  const chords = [1971, 2079, 2154];

  function phase(ms, start, length) {
    return Math.min(1, Math.max(0, (ms - start) / length));
  }

  function ease(t) {
    return 1 - (1 - t) ** 3;
  }

  function label(ctx, text, x, y, font, color, spacing, align = 'center') {
    ctx.save();
    ctx.font = font;
    ctx.letterSpacing = spacing + 'px';
    ctx.textBaseline = 'middle';
    ctx.textAlign = align;
    ctx.fillStyle = color;
    ctx.fillText(text, x, y);
    ctx.restore();
  }

  function shade(ctx, y, height, colors) {
    const fill = ctx.createLinearGradient(0, y, 0, y + height);
    colors.forEach((color, i) => fill.addColorStop(i / (colors.length - 1), color));
    return fill;
  }

  function light(ctx, x, y, width, height, color) {
    ctx.save();
    ctx.translate(x, y);
    ctx.scale(width, height);
    const fill = ctx.createRadialGradient(0, 0, 0, 0, 0, 1);
    fill.addColorStop(0, color);
    fill.addColorStop(1, color.slice(0, 7) + '00');
    ctx.fillStyle = fill;
    ctx.fillRect(-1, -1, 2, 2);
    ctx.restore();
  }

  function ground(ctx, color, portrait = false) {
    ctx.fillStyle = '#030810';
    ctx.fillRect(0, 0, portrait ? 720 : 1280, portrait ? 1280 : 720);
    if (portrait) light(ctx, 360, 640, 488, 840, color);
    else light(ctx, 640, 360, 840, 488, color);
  }

  // A 92 by 120 grid keeps the counters and chamfers aligned under shear.
  const forms = {
    G: 'M92 0H20L0 20V100L20 120H92V51H43V73H66V97H34L26 89V31L34 23H92Z',
    H: 'M0 0H26V47H66V0H92V120H66V71H26V120H0Z',
    O: 'M20 0H72L92 20V100L72 120H20L0 100V20ZM34 23L26 31V89L34 97H58L66 89V31L58 23Z',
    S: 'M92 0H19L0 19V54L17 71H66V91L60 97H0V120H73L92 101V65L75 48H26V29L32 23H92Z',
    T: 'M0 0H92V24H59V120H33V24H0Z',
    R: 'M0 0H73L92 19V58L74 76H68L94 120H64L39 76H26V120H0ZM26 23V53H60L66 47V29L60 23Z',
    A: 'M0 120V20L20 0H72L92 20V120H66V82H26V120ZM26 59H66V31L58 23H34L26 31Z',
    P: 'M0 0H73L92 19V61L73 80H26V120H0ZM26 23V57H60L66 51V29L60 23Z'
  };
  const glyph = {};
  for (const [letter, data] of Object.entries(forms)) glyph[letter] = new Path2D(data);

  function machine(ctx, path, fill, border, depth) {
    ctx.save();
    ctx.translate(0, depth);
    ctx.lineWidth = 4;
    ctx.strokeStyle = '#020711';
    ctx.stroke(path);
    ctx.fillStyle = '#11394d';
    ctx.fill(path, 'evenodd');
    ctx.restore();
    ctx.fillStyle = fill;
    ctx.fill(path, 'evenodd');
    ctx.strokeStyle = border;
    ctx.lineWidth = 2.6;
    ctx.stroke(path);
  }

  function blade(ctx, x, y) {
    ctx.save();
    ctx.translate(x, y);
    ctx.transform(1, 0, -.16, 1, 0, 0);
    light(ctx, 0, 0, 86, 210, '#2d9aff75');
    light(ctx, 0, 0, 18, 156, '#70ebffc4');
    ctx.fillStyle = shade(ctx, -137, 274, ['#93faff00', '#ffffff', '#ffffff', '#93faff00']);
    ctx.fillRect(-1.5, -137, 3, 274);
    light(ctx, 0, -70, 154, 4, '#baefffff');
    light(ctx, 0, 70, 154, 4, '#baefffff');
    ctx.restore();
  }

  function row(ctx, ms, left, top, first, last, head, active) {
    const finish = phase(ms, chords[0], 360);
    const shine = phase(ms, chords[0], 780);
    const burst = Math.sin(Math.PI * finish);
    // The second row starts at the T in the single-line title.
    const offset = first ? 5 * 105 + 44 : 0;
    const edge = (head - left - 11) / 1.18;
    ctx.save();
    ctx.translate(left, top);
    ctx.transform(1.18, 0, -.189, 1.18, 22.68, 0);
    const silver = shade(ctx, 0, 120, ['#c3f4ff', '#4da6da', '#1c5888', '#103b61', '#195381', '#478fc7']);
    const blue = shade(ctx, 0, 120, ['#1175aa', '#0b416b', '#061b34', '#0d335a', '#155f99']);
    const rim = shade(ctx, 0, 120, ['#f9ffff', '#9aeeff', '#50bdfa', '#d5fbff']);
    const blueRim = shade(ctx, 0, 120, ['#b7faff', '#68e4ff', '#2daaff', '#70e5ff']);

    for (let i = first; i < last; i++) {
      const x = i * 105 + (i >= 5 ? 44 : 0) - offset;
      const path = glyph[title[i]];
      const distance = edge - x;
      if (distance < -100) continue;
      ctx.save();
      ctx.translate(x, 0);
      if (distance < 180) {
        ctx.save();
        ctx.setLineDash([.01 + 650 * phase(distance, -100, 182), 660]);
        ctx.lineWidth = 1.6;
        ctx.strokeStyle = '#79dcff99';
        ctx.stroke(path);
        ctx.restore();
      }
      if (distance > 0) {
        ctx.beginPath();
        ctx.rect(-5, -4, distance + 5, 135);
        ctx.clip();
        machine(ctx, path, i < 5 ? silver : blue, i < 5 ? rim : blueRim, 5);
        ctx.clip(path, 'evenodd');
        ctx.fillStyle = '#081b3926';
        for (let y = 3; y < 120; y += 3) ctx.fillRect(-2, y, 100, .9);
        if (distance < 220 && finish < 1) {
          ctx.globalAlpha = 1 - finish;
          light(ctx, distance, 60, 115, 250, '#93efffff');
          ctx.globalAlpha = 1;
        }
        if (burst) {
          ctx.globalAlpha = burst * .34;
          ctx.fillStyle = '#dbfcff';
          ctx.fillRect(-2, 0, 100, 120);
          ctx.globalAlpha = 1;
        }
        if (shine > 0 && shine < 1) {
          ctx.transform(1, 0, -.39, 1, 0, 0);
          light(ctx, shine * 1350 - 140 - x - offset, 60, 120, 200, '#cbffffa6');
        }
      }
      ctx.restore();
    }
    ctx.restore();
    if (active) blade(ctx, head, top + 71);
  }

  function iceCut(ctx, ms, portrait = false, backgroundOnly = false) {
    const center = portrait ? 360 : 640;
    const makerY = portrait ? 340 : 180;
    const power = ease(phase(ms, 0, impact));
    const progress = phase(ms, impact, sweep);
    const rise = ease(phase(ms, 40, 420));
    ground(ctx, '#0d263e', portrait);
    ctx.save();
    ctx.globalAlpha = power;
    for (const y of portrait ? [527, 737] : [348]) {
      light(ctx, center, y, portrait ? 510 : 830, 196, '#126caf48');
      light(ctx, center, y, portrait ? 480 : 810, 28, '#349ed645');
    }
    if (backgroundOnly) {
      ctx.restore();
      return;
    }
    for (const side of [-1, 1]) {
      ctx.save();
      ctx.translate(center, makerY);
      ctx.scale(side, 1);
      const rule = ctx.createLinearGradient(222, 0, portrait ? 344 : 544, 0);
      rule.addColorStop(0, '#6dcff9');
      rule.addColorStop(1, '#21689600');
      ctx.fillStyle = rule;
      ctx.fillRect(222, -1, (portrait ? 122 : 322) * rise, 2);
      ctx.transform(1, 0, -.4, 1, 0, 0);
      for (let i = 0; i < 3; i++) {
        const flash = phase(ms, chords[i], 340);
        ctx.fillStyle = !flash ? '#305a76' : ['#81e8ff', '#46bcf0', '#247dba'][i];
        ctx.fillRect(185 + i * 12, -8, 6, 16);
        if (flash > 0 && flash < 1) light(ctx, 188 + i * 12, 0, 25, 35, '#a2ffffbb');
      }
      ctx.restore();
    }
    label(ctx, maker, center, makerY - 20 * (1 - rise), '500 31px Plex', '#9aeaff', 1.6);
    ctx.restore();

    const active = ms >= impact && progress < 1;
    if (portrait) {
      const first = progress / .55;
      const second = (progress - .55) / .45;
      row(ctx, ms, 47, 455, 0, 5, 17 + 686 * first, active && first < 1);
      if (second >= 0) row(ctx, ms, 109, 665, 5, 9, 79 + 562 * second, active);
    } else {
      row(ctx, ms, 52, 276, 0, 9, 22 + 1236 * progress, active);
    }
    if (ms < impact) {
      const x = center - (portrait ? 343 : 618) * power;
      const y = portrait ? 526 : 347;
      light(ctx, x, y, 264, 7, '#88f7ff');
      light(ctx, x, y, 118, 62, '#43bdff88');
    }
    const ownerIn = ease(phase(ms, 1440, 620));
    ctx.save();
    ctx.globalAlpha = ownerIn;
    label(ctx, owner, center, (portrait ? 925 : 521) + 17 * (1 - ownerIn), '600 40px Barlow', '#e2f3ff', 2);
    ctx.restore();
  }

  return { maker, owner, title, impact, sweep, chords, phase, ease, label, shade, light, ground, glyph, machine, blade, iceCut };
})();
