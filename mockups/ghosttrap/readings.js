'use strict';

(() => {
  const { sin, cos, exp, round, max, min } = Math;
  const channels = [
    { id: 'sound', name: 'Sound', field: 'db', unit: 'dB', tool: 'evp', icon: 'radioWaves', max: 90, min: 30, threshold: 62, color: '#61eac1' },
    { id: 'vibration', name: 'Vibration', field: 'vibration', unit: 'mg', tool: 'music', icon: 'vibration', max: 150, min: 0, threshold: 45, color: '#f9c15f' },
    { id: 'motion', name: 'Motion', field: 'motion', unit: '%', tool: 'camera', icon: 'motion', max: 100, min: 0, threshold: 20, color: '#72beff' },
    { id: 'radio', name: 'Radio', field: 'rfChange', unit: 'dB', tool: 'rf', icon: 'rf', max: 12, min: 0, threshold: 5.5, color: '#c1a0fc' },
  ];
  const ports = {
    none: ['Port A', ''], magnetic: ['Magnetic field', 'mG'], thermal: ['Thermal map', '°C'], distance: ['Distance', 'm'],
  };
  const portKey = s => s.source === 'off' ? 'none' : ['magnetic', 'thermal', 'distance'][s.module];
  const tenth = value => round(value * 10) / 10;
  const limit = x => min(1, max(0, x));
  // Use the same weights and limits as hal_ghost.cpp. The sound level is relative.
  function score(row, port) {
    const drop = port === 'thermal' ? max(0, 17.4 - row[9]) : max(0, 28.3 - row[5]);
    const magnetic = port === 'magnetic' ? Math.abs(row[9] - 325) : 0;
    return min(100, 4.5 + max(0, magnetic - 1.8) * 1.2 + max(0, row[2] - 2.8) * .68 +
      max(0, row[4] - 2.6) * 3.4 + max(0, row[1] - 41) * 2.3 +
      max(0, row[3] - 7) * .6 + max(0, drop - 1.4) * 9);
  }

  function sample(t, scale = 1, spike = false, port = 'none') {
    const beat = (freq, offset, width) => exp(-width * (1 - cos(freq * t + offset)));
    const p = beat(2.16, .4, 5.2), q = beat(3.41, 2, 8);
    const ripple = .54 * sin(15.7 * t) + .25 * sin(45.2 * t + 5) + .21 * sin(78 * t);
    const sound = 37 + scale * (7.9 + 4 * sin(t * 4.5) + 6.5 * p + 2.2 * sin(7 * t) + 3 * ripple);
    const shake = 3 + scale * (5 + 12 * q + 16 * p + 3.8 * sin(12 * t) + 5.2 * ripple);
    const motion = scale * (6.3 + 2.7 * sin(2.3 * t) + 7.2 * beat(2.8, 1.5, 14) + ripple);
    const radio = scale * (2.85 + sin(3.8 * t) + .65 * sin(7.5 * t) + .4 * ripple);
    const row = [0, round(spike ? 77 + ripple * 4 : min(60, sound)),
      round(spike ? 129 + ripple * 12 : max(0, shake)), round(spike ? 29 : motion),
      tenth(spike ? 8.6 + ripple : radio), tenth(28.3 - (spike ? 1.4 : .2) + .14 * cos(.7 * t)),
      round(2410 + (spike ? 470 : 42) + 18 * sin(2 * t) + 9 * ripple), 7, 3, 0];
    if (port === 'magnetic') row[9] = spike ? 680 : round(325 + 2 * sin(4 * t));
    if (port === 'thermal') row[9] = spike ? 11.2 : tenth(17.4 + .4 * sin(t));
    if (port === 'distance') row[9] = spike ? .67 : round(278 + 3 * sin(t)) / 100;
    row[0] = round(score(row, port));
    return row;
  }

  function sources(row, port, limits = null) {
    const thresholds = limits
      ? [62 + (limits.sound - 15), limits.vibration, 20 + (limits.motion - 10), Math.max(0.5, limits.radio - 0.5)]
      : channels.map(c => c.threshold);
    const hits = channels.filter((_, i) => row[i + 1] >= thresholds[i]).map(c => c.id);
    if ((port === 'distance' && row[9] < 1.8) || (port === 'thermal' && row[9] < 15) ||
        (port === 'magnetic' && Math.abs(row[9] - 325) > 40)) hits.push('port');
    return hits;
  }

  // The buffer represents eight seconds of measurements at 25 Hz.
  function makeTrace(s) {
    let cursor = -8000;
    let filtered = 0;
    s.trace = [];
    return function advance(now, baseline, spike) {
      cursor = Math.max(cursor, Math.floor(now / 40) * 40 - 8000);
      const port = portKey(s);
      while (cursor <= now) {
        const row = sample(cursor / 1000, limit((cursor - baseline) / 14000), spike && cursor >= spike - 3500, port);
        row[7] = s.wifi;
        row[8] = s.ble;
        filtered += (row[0] > filtered ? .60 : .28) * (row[0] - filtered);
        row[0] = round(filtered);
        s.trace.push(row);
        if (s.trace.length > 201) s.trace.shift();
        cursor += 40;
      }
      return s.trace[s.trace.length - 1];
    };
  }

  // Use the same test pattern and sound for playback and for the exported files.
  function framePixel(x, y, event) {
    const trail = event.trail;
    const cells = trail?.[trail.length === 60 ? 30 : 7];
    if (!cells) return 0;
    return cells[2 + Math.floor(y*14/360)*24 + Math.floor(x*24/640)];
  }

  function clipSample(t, event) {
    const phase = 1 + event.at % 7 / 20;
    const envelope = max(0, min(1, t * 50, (5 - t) * 50));
    const hit = (start, freq, decay) => {
      const dt = t - start;
      if (dt < 0) return 0;
      return min(1, dt * 280) * exp(-dt * decay) * (sin(freq * dt * phase) + .25 * sin(freq * dt * phase * 2.4));
    };
    const level = event.sources.includes('sound') ? .29 : .1;
    return envelope * (.009 * (sin(700*t) + sin(635*t) + sin(380*t + sin(t))) +
      level * (hit(1.94, 763, 9) + hit(2.02, 1324, 14) + hit(2.48, 860, 6) * .52));
  }

  Object.assign(Ghost, { channels, ports, portKey, sample, score, sources, makeTrace, framePixel, clipSample });
})();
