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

  const tau = Math.PI * 2;
  const clamp = n => Math.max(0, Math.min(1, n));
  function strip(ctx, x, y, dx, dy, color) {
    ctx.fillStyle = color;
    ctx.fillRect(Math.round(x), Math.round(y), dx, dy);
  }

  function trace(canvas, s, type, { accent, ink, base }) {
    const ctx = canvas.getContext('2d');
    const {width:w, height:h} = canvas;
    const scope = type === 'scope';
    const full = scope && w > 500;
    const bars = type.startsWith('bar');
    const channel = type.startsWith('channel');
    const small = type.startsWith('spark');
    const ble = type === 'ble';
    const index = scope ? 0 : ({seismo:2,rf:4,ble:4,temperature:5,power:6}[type] || Number(type.slice(-1)) + 1);
    const c = Ghost.channels[index - 1];
    const color = ble ? (s.night ? '#ff7024' : '#62ebc6') : channel && !s.night ? c.color : accent;
    const low = [0,30,0,0,0,26,2350][index];
    const ceiling = [100,90,150,100,12,29,3000][index];
    const series = ble ? (s.bleTrace || Array(s.trace.length).fill(0)) : null;
    const sampleAt = (row, i) => ble ? (series[i] ?? 0) : row[index];
    const range = (small || channel) ? [0,36,52,25,6][index] : ceiling - low;
    const ceilingNow = small || channel ? Math.max(range, ...s.trace.map(r => r[index] - low)) : range;
    const norm = v => clamp((v-low) / ceilingNow);
    const right = w - (full ? 22 : small ? 5 : 10);
    const left = full ? 51 : 1;
    const top = full ? 12 : small ? 3 : 6;
    const bottom = h - (full ? 36 : small ? 3 : 6);
    const y = v => bottom - (bottom-top) * norm(v);
    const x = i => left + i / (s.trace.length-1) * (right-left);
    const last = sampleAt(s.trace[s.trace.length-1], s.trace.length-1);
    ctx.clearRect(0,0,w,h);
    if (bars) {
      for (let j=0; j<40; j++) {
        strip(ctx,j*w/40,5,w/40-1,41, j < norm(last) * 40 ? color : color+'31');
      }
      strip(ctx, norm(c.threshold)*w, 0,2,h,ink);
      return;
    }
    if (!small) {
      ctx.font = '500 16px Plex, monospace';
      ctx.fillStyle = base + '60';
      ctx.fillRect(left,top,right-left,bottom-top);
      for (let i=0; i<=32; i++) {
        const px = left + i/32*(right-left);
        strip(ctx,px,top,1,bottom-top+1,color+(i%4 ? '14' : '37'));
        if (full && i%8 === 0) {
          ctx.fillStyle = ink+'ac';
          ctx.textAlign = i ? i===32 ? 'right' : 'center' : 'left';
          ctx.fillText(i===32 ? 'NOW' : '−'+(8-i/4)+' s',px,h-6);
        }
      }
      for (let i=0; i<=10; i++) {
        const py = bottom - (bottom-top)*i/10;
        strip(ctx,left,py,right-left,1,color+(i%2 ? '10' : '34'));
        if (full && i%2===0) {
          ctx.textAlign = 'right';
          ctx.fillStyle = ink+'ac';
          ctx.fillText(String(i*10),left-13,py+6);
        }
      }
      if (full || type === 'seismo' || type === 'rf' || type === 'ble') {
        const limit = full ? 80 : (type === 'rf' || type === 'ble') ? c.threshold : s.threshold;
        for (let k=left; k<right-4; k+=11) strip(ctx,k,y(limit),6,1,'#fdb871cc');
        if (type === 'seismo') {
          ctx.fillStyle = '#ffbc7e';
          ctx.textAlign = 'right';
          ctx.fillText(limit + ' mg',right-6, y(limit) - 7);
        }
      }
    }
    ctx.beginPath();
    s.trace.forEach((row,i) => {
      const py = y(sampleAt(row, i));
      if (i) ctx.lineTo(x(i),py);
      else ctx.moveTo(x(i),py);
    });
    ctx.lineJoin = 'round';
    ctx.lineWidth = small ? 2.8 : channel ? 2.4 : 3;
    ctx.strokeStyle = color;
    ctx.shadowBlur = small ? 0 : 9;
    ctx.shadowColor = color+'a6';
    ctx.stroke();
    ctx.shadowBlur = 0;
    const fill = ctx.createLinearGradient(0,top,0,bottom);
    fill.addColorStop(0,color+'8b');
    fill.addColorStop(1,color+'04');
    ctx.lineTo(right,bottom);
    ctx.lineTo(left,bottom);
    ctx.closePath();
    ctx.fillStyle = fill;
    ctx.fill();
    if (small) return;
    const py = y(last);
    if (full) {
      strip(ctx,right,top,1,bottom-top,color+'ae');
      ctx.beginPath();
      ctx.arc(right,py,11,0,tau);
      ctx.fillStyle = color+'47';
      ctx.fill();
    }
    ctx.beginPath();
    ctx.arc(right,py,full ? 5 : 3,0,tau);
    ctx.fillStyle = ink;
    ctx.fill();
  }

  function dial(canvas, s, {accent, ink}) {
    const ctx = canvas.getContext('2d');
    ctx.clearRect(0,0,550,510);
    ctx.save();
    ctx.translate(275,251);
    const angle = n => (.38*n/100*2 + .37)*tau;
    const ring = (r,a,b,color,width) => {
      ctx.beginPath();
      ctx.arc(0,0,r,angle(a),angle(b));
      ctx.lineWidth = width;
      ctx.strokeStyle = color;
      ctx.stroke();
    };
    const line = (r,w,a,b,color) => {
      const t = angle(a);
      ctx.beginPath();
      ctx.moveTo(Math.cos(t)*r, Math.sin(t)*r);
      ctx.lineTo(Math.cos(t)*b, Math.sin(t)*b);
      ctx.strokeStyle = color;
      ctx.lineWidth = w;
      ctx.stroke();
    };
    ring(239,0,100,accent+'34',1);
    ring(143,0,100,accent+'45',1.5);
    for (let i=0; i<100; i++) {
      const color = i>=80 ? '#ff8255' : accent;
      ring(217,i,i+.78,i<s.pke ? color : color+'26',28);
    }
    ctx.textAlign='center';
    ctx.textBaseline='middle';
    ctx.font='500 21px Plex, monospace';
    for (let i=0; i<=100; i++) {
      line(197,i%5 ? 1 : 2,i,i%10 ? (i%5 ? 191 : 186) : 179,ink+(i%5 ? '69' : 'df'));
      if (i%10===0) {
        ctx.fillStyle=ink+'e0';
        ctx.fillText(String(i),Math.cos(angle(i))*162,Math.sin(angle(i))*162);
      }
    }
    if (s.pke > 0) {
      ctx.shadowBlur = 13;
      ctx.shadowColor = accent;
      ring(233,0,s.pke,accent,2.5);
      ctx.shadowBlur = 0;
    }
    line(201,5,s.pke,239,accent);
    line(200,5,s.maxPke,245,ink);
    ctx.restore();
  }

  function scale(canvas, s) {
    const ctx=canvas.getContext('2d');
    const color = s.night ? '#290907' : '#18251e';
    const width=canvas.width-34;
    ctx.clearRect(0,0,canvas.width,canvas.height);
    ctx.textAlign='center';
    ctx.font='500 19px Plex, monospace';
    for (let i=0; i<=50; i++) {
      const x=17+i*width/50;
      if (i<50) strip(ctx,x,4,width/50-2,40,i*2<s.pke ? color : color+'24');
      strip(ctx,x,49,1.5,i%5 ? 5 : 12,color);
      if (i%10===0) ctx.fillText(String(i*2),x,84);
    }
    strip(ctx,17+s.maxPke*width/100-2,0,4,49,'#bc520a');
  }

  function range(canvas, s, { accent,ink }) {
    const ctx=canvas.getContext('2d');
    const { width:w, height:h }=canvas;
    ctx.clearRect(0,0,w,h);
    const x=m => 40+m/4*(w-80);
    const width = +s.distance || 0;
    const mark = +s.range || 0;
    ctx.textAlign='center';
    ctx.font='500 19px Plex, monospace';
    for (let n=0;n<=40;n++) {
      strip(ctx,x(n/10),h*.33,1,h*.34,accent+'26');
      strip(ctx,x(n/10),h*.67,1,n%5?7:16,ink);
      if (n%10===0) ctx.fillText(n/10+' m',x(n/10),h*.67+43);
    }
    strip(ctx,x(0),h*.42,x(width)-40,h*.16,accent+'73');
    strip(ctx,x(width),h*.35,4,h*.3,accent);
    strip(ctx,x(mark),h*.25,3,h*.42,'#ffc17c');
    if (mark) ctx.fillText('BASE',x(mark),h*.25-12);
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
      if (type.startsWith('spark') && state.tool === 'home' && state.design === 0 && !state.captureView) continue;
      if (type === 'wave') wave(canvas, { ...options, value: state.pke });
      else if (/^(bar|channel|spark)\d$/.test(type) || ['scope','seismo','rf','ble','power','temperature'].includes(type)) trace(canvas, state, type, options);
      else if (type === 'dial') dial(canvas, state, options);
      else if (type === 'scale') scale(canvas, state);
      else if (type === 'tripwire') range(canvas, state, options);
      else if (type === 'motion') {
        const feed = canvas.closest('.camera-feed');
        const photo = state.photos[Number(feed.dataset.photo)];
        const mode = ['trail','mask','red','trail','raw'][photo?.filter ?? state.filter];
        const trail = photo?.trail;
        const frame = trail ? trail[Math.floor(time*5) % trail.length] : photo?.reading || state.cameraReading;
        // A saved grid must never display the current camera feed.
        const live = state.webcam && !photo && mode === 'trail';
        if (frame) Ghost.motion.draw(canvas,frame,live ? 'live' : photo && mode==='raw' ? 'trail' : mode);
      }
      else if (type.startsWith('log-')) Ghost.drawCapture(canvas, state, options);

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
