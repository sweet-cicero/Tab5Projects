'use strict';

(() => {
  const digits = ['abcdef', 'bc', 'abdeg', 'abcdg', 'bcfg', 'acdfg', 'acdefg', 'abc', 'abcdefg', 'abcdfg'];
  const segments = {
    a: '6,0 46,0 49,3 42,10 10,10 3,3',
    b: '50,5 52,7 52,40 47,45 42,40 42,13',
    c: '47,49 52,54 52,87 50,89 42,81 42,54',
    d: '6,94 46,94 49,91 42,84 10,84 3,91',
    e: '5,49 10,54 10,81 2,89 0,87 0,54',
    f: '0,7 2,5 10,13 10,40 5,45 0,40',
    g: '6,47 11,42 41,42 46,47 41,52 11,52',
  };

  function lcd(freq) {
    let x = 0;
    const body = [...freq].map(n => {
      if (n === '.') {
        x += 17;
        return '<rect x="' + (x - 19) + '" y="83" width="11" height="11" fill="currentColor"/>';
      }
      const parts = Object.entries(segments).map(([name, points]) =>
        '<polygon points="' + points + '" opacity="' + (digits[n].includes(name) ? 1 : 0.06) + '"/>'
      ).join('');
      const group = '<g transform="translate(' + x + ',0)">' + parts + '</g>';
      x += 61;
      return group;
    }).join('');
    return '<svg viewBox="0 0 ' + (x + 3) + ' 94" class="lcd" fill="currentColor" role="img" aria-label="' + freq +
      '"><g transform="translate(10 0) skewX(-6)">' + body + '</g></svg>';
  }

  function wave(canvas, { accent, time, spike, scanning, value }) {
    const ctx = canvas.getContext('2d');
    const { width: w, height: h } = canvas;
    const middle = h / 2;
    ctx.clearRect(0, 0, w, h);
    ctx.strokeStyle = accent;
    ctx.lineWidth = 1;
    ctx.globalAlpha = .115;
    ctx.beginPath();
    for (let x = 0; x <= w; x += 25) {
      ctx.moveTo(x + .5, 0);
      ctx.lineTo(x + .5, h);
    }
    for (let y = middle % 18; y < h; y += 18) {
      ctx.moveTo(0, y + .5);
      ctx.lineTo(w, y + .5);
    }
    ctx.stroke();
    ctx.globalAlpha = .55;
    ctx.fillStyle = accent;
    for (let x = 0; x < w; x += 10) ctx.fillRect(x, middle, 4, 1);
    ctx.fillRect(w / 2, 0, 1, h);
    const gain = spike || scanning ? 1.1 : .65 + value / 200;
    const t = time * 3.2;
    const sin = Math.sin;
    ctx.beginPath();
    for (let x = 0; x <= w; x++) {
      const u = x / w;
      const envelope = .06 + .96 * Math.exp(-Math.pow((u - .51) * 10, 2)) +
        .47 * Math.exp(-Math.pow((u - .31) * 18, 2)) + .48 * Math.exp(-Math.pow((u - .68) * 15, 2)) +
        .25 * Math.exp(-Math.pow((u - .17) * 30, 2)) + .2 * Math.exp(-Math.pow((u - .86) * 23, 2));
      const amp = (.43 * sin(153 * u - t * 2) + .36 * sin(259 * u + t * 3.1) +
        .25 * sin(446 * u - t * 4.3) + .16 * sin(781 * u + t * 4)) * envelope;
      const noise = .11 * sin(x * 37.233 + t * 4) * sin(x * 13.5 + .16 * t);
      const y = middle * (1 + gain * Math.max(-.87, Math.min(.87, amp + noise)));
      ctx.lineTo(x, y);
    }
    ctx.globalAlpha = .18;
    ctx.lineWidth = 5;
    ctx.stroke();
    ctx.globalAlpha = 1;
    ctx.lineWidth = 1.7;
    ctx.stroke();
  }

  // The plan is an illustration. The Tab5 does not measure the direction of an RF signal.
  const plan = new Path2D(
    'M-414 -220H-237V-298H70V-221H395V-72H455V180H311V248H56V281H-266V177H-414Z ' +
    'M-414 -122H-251V-219M-250 -122V-77M-250 -40V58H-414M-414 -18H-322V-119 ' +
    'M-235 -219H-158V-300M-158 -220V-193M-158 -160V-22H-215M-158 -50H-123M-92 -50H13V-217 ' +
    'M-79 -300V-144H13M-160 -115H-110M-76 -115H12M-157 -70H-86V-50 ' +
    'M70 -219V-43H241V-220M143 -218V-122H240M70 -81H7M7 -81V-51 ' +
    'M242 -143H291M325 -143H394M319 -142V-72H457M240 -86H275 ' +
    'M-414 133H-310V58M-249 58V135H-164M-128 135H-72V1H-218M-250 135V178H-267 ' +
    'M-155 1V82H-75M-69 136H30V67M30 33V-1M30 0H147V98H85M147 98H175 ' +
    'M-267 189H-100V283M-100 189V170M-100 189H60V249M-13 190V280 ' +
    'M60 247V157H245V249M109 157V98M244 157V5H206M172 5H146M244 5H455M312 180V79H454 ' +
    'M317 80H280M276 83V155H310M388 80V7M243 -37H359V6M-343 -220V-121 ' +
    'M-41 -290V-212H-2V-290M-33 -285V-216M-26 -285V-216M-19 -285V-216M-12 -285V-216'
  );

  function map(canvas, { time, accent, spike, scanning }) {
    const ctx = canvas.getContext('2d');
    const { width: w, height: h } = canvas;
    const circle = (r, x = 0, y = 0) => {
      ctx.beginPath();
      ctx.arc(x, y, r, 0, Math.PI * 2);
      ctx.stroke();
    };
    ctx.clearRect(0, 0, w, h);
    ctx.save();
    ctx.translate(w / 2, h / 2);
    ctx.scale(w / 610, h / 610);
    ctx.strokeStyle = accent;
    ctx.fillStyle = accent;
    ctx.save();
    ctx.rotate(-.22);
    ctx.fillStyle = accent + '0b';
    ctx.fill(plan);
    ctx.strokeStyle = accent + '4a';
    ctx.lineWidth = 4;
    ctx.stroke(plan);
    ctx.strokeStyle = '#170d04';
    ctx.lineWidth = 1;
    ctx.stroke(plan);
    ctx.strokeStyle = accent + '40';
    ctx.strokeRect(-368, -107, 32, 66);
    ctx.strokeRect(-212, 212, 81, 54);
    ctx.strokeRect(93, -201, 30, 57);
    for (let i = 0; i < 11; i++) ctx.strokeRect(260, 20 + 12 * i, 31, 10);
    for (let i = 0; i < 8; i++) ctx.strokeRect(-141, 10 + 8 * i, 45, 7);
    for (const [x, y, a] of [[-251, -77, 0], [-157, -160, 1.5], [172, 3, 3.1], [85, 98, 3.1], [31, 68, 4.7], [-92, -50, 1.6], [-129, 134, 1.6], [325, -144, 1.6]]) {
      ctx.beginPath();
      ctx.moveTo(x, y);
      ctx.arc(x, y, 34, a, a + Math.PI / 2);
      ctx.stroke();
    }
    ctx.restore();
    const rays = ctx.createRadialGradient(0, 0, 0, 0, 0, 259);
    rays.addColorStop(0, accent + '22');
    rays.addColorStop(.76, accent + '06');
    rays.addColorStop(1, accent + '1e');
    ctx.fillStyle = rays;
    ctx.beginPath();
    ctx.arc(0, 0, 254, 0, Math.PI * 2);
    ctx.fill();
    ctx.lineWidth = 1;
    ctx.strokeStyle = accent + '82';
    for (const r of [51, 109, 173, 235, 254, 258]) circle(r);
    ctx.setLineDash([4, 4]);
    ctx.strokeStyle = accent + '6a';
    for (const r of [81, 141, 205]) circle(r);
    ctx.beginPath();
    for (let i = 0; i < 8; i++) {
      ctx.moveTo(0, 0);
      ctx.lineTo(267 * Math.cos(i * Math.PI / 4), 267 * Math.sin(i * Math.PI / 4));
    }
    ctx.stroke();
    ctx.setLineDash([]);
    ctx.fillStyle = accent;
    for (let i = 0; i < 180; i++) {
      ctx.globalAlpha = i % 5 === 0 ? .98 : .57;
      ctx.fillRect(-.65, -237, 1.3, i % 5 === 0 ? -13 : -6);
      ctx.rotate(Math.PI / 90);
    }
    ctx.globalAlpha = 1;
    const head = time * (scanning ? 2.7 : .82) - .84;
    ctx.save();
    ctx.rotate(head);
    const arc = ctx.createConicGradient(-1.65, 0, 0);
    arc.addColorStop(0, accent + '00');
    arc.addColorStop(.2, accent + '1c');
    arc.addColorStop(1.65 / (Math.PI * 2), accent + '89');
    ctx.fillStyle = arc;
    ctx.beginPath();
    ctx.moveTo(0, 0);
    ctx.arc(0, 0, 234, -1.65, 0);
    ctx.fill();
    ctx.shadowBlur = 10;
    ctx.shadowColor = accent;
    ctx.fillStyle = '#ffe2a6';
    ctx.fillRect(1, -1, 241, 2);
    ctx.restore();
    ctx.fillStyle = '#211509';
    ctx.strokeStyle = accent;
    ctx.lineWidth = 2;
    circle(19);
    ctx.fill();
    ctx.fillStyle = accent;
    ctx.fill(new Path2D('M0 -11L9 10L0 6L-9 10Z'));
    for (const [x,y] of [[-71,-134],[152,57],[-122,88],[69,-176],[34,194],[201,-67],[-190,-28],[-92,17],[80,121]]) {
      const r = (time * .68 + x * .03 + 10) % 1;
      ctx.globalAlpha = 1 - r;
      ctx.strokeStyle = spike ? '#ff7545' : accent;
      ctx.lineWidth = 1.6;
      circle(r * (spike ? 39 : 17), x, y);
      ctx.globalAlpha = 1;
      ctx.fillStyle = spike ? '#ff8159' : '#ffe3ac';
      ctx.fillRect(x - 2.8, y - 2.8, 5.6, 5.6);
    }
    ctx.restore();
  }

  function drawPlots(root, state, time) {
    const { color, ink, base } = Ghost.concepts[state.design];
    const palette = state.night ? { accent: '#ff8780', ink: '#ffe1d9', base: '#1e0809' } : { accent: color, ink, base };
    const options = {
      ...palette, time, spike: state.spike > 0, threshold: state.threshold, balance: state.balance,
      scanning: !!(state.scan || state.rescan), mode: state.mode, progress: state.progress,
      duration: state.clip, count: state.wifi + state.ble, connected: state.source !== 'off',
    };
    for (const canvas of root.querySelectorAll('canvas[data-plot]')) {
      const type = canvas.dataset.plot;
      if (type === 'wave') wave(canvas, { ...options, value: state.pke });
      else if (type === 'map') map(canvas, options);
      else {
        const overlay = type === 'thermal' && canvas.closest('.camera-feed');
        // A thermal photo keeps the temperature pattern from the time of capture.
        if (overlay && overlay.hasAttribute('data-frame')) {
          if (!canvas.dataset.drawn) {
            GhostPlots.draw(canvas, type, {
              ...options, connected: true, time: Number(overlay.dataset.frame), spike: overlay.classList.contains('movement'),
            });
            canvas.dataset.drawn = 'true';
          }
          continue;
        }
        GhostPlots.draw(canvas, type, {
          ...options, value: Number(state.distance) || 0, connected: options.connected || !!overlay,
        });
      }
    }
  }

  Object.assign(Ghost, { lcd, drawPlots });
})();
