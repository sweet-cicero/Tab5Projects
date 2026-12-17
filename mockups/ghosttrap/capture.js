'use strict';

(() => {
  const { channels, ports, portKey, sample, score, sources, two } = Ghost;
  const durations = [900, 3600, 14400, 28800];
  const partSize = 8 * 3600;
  const elapsed = r => ((r.part || 1) - 1) * partSize + r.elapsed;
  const limit = r => r.duration ? Math.min(partSize, r.duration - ((r.part || 1) - 1) * partSize) : partSize;
  const prefix = 'ghosttrap-capture-v1:';
  const optionPrefix = 'ghosttrap-capture-option-v1:';
  const limitsKey = 'ghosttrap-capture-limits-v1';
  const types = [...channels.map(c => c.id), 'port'];
  const span = time => [Math.floor(time / 3600), Math.floor(time / 60) % 60, time % 60].map(two).join(':');

  const defaultLimits = { sound: 15, vibration: 45, motion: 10, radio: 6, interval: 8 };
  const minLimits = { sound: 5, vibration: 5, motion: 1, radio: 1, interval: 8 };
  const maxLimits = { sound: 40, vibration: 500, motion: 80, radio: 40, interval: 120 };

  function validLimits(v) {
    return Boolean(v) && Object.keys(defaultLimits).every(k =>
      Number.isInteger(v[k]) && v[k] >= minLimits[k] && v[k] <= maxLimits[k]);
  }

  function hasCustomLimits(v) {
    return validLimits(v) && Object.keys(defaultLimits).some(k => v[k] !== defaultLimits[k]);
  }

  // Keep the date on the tablet even when a different time zone opens the log.
  function stamp(run, second, part = 'time') {
    if (run.clockUnavailable) {
      if (part === 'date') return 'Session ' + two(run.tab5Id || 1);
      if (part === 'full') return 'Session ' + String(run.tab5Id || 1).padStart(8, '0');
      const clock = span(second);
      return part === 'short' ? clock.slice(0, 5) : clock;
    }
    const date = new Date(run.start + (second + run.offset * 60) * 1000);
    const month = 'Jan Feb Mar Apr May Jun Jul Aug Sep Oct Nov Dec'.split(' ')[date.getUTCMonth()];
    if (part === 'date') return month + ' ' + date.getUTCDate();
    if (part === 'full') return month + ' ' + date.getUTCDate() + ', ' + date.getUTCFullYear();
    const clock = date.toISOString().slice(11, 19);
    return part === 'short' ? clock.slice(0, 5) : clock;
  }

  function validateRun(run) {
    const validInt = (n, lo, hi) => Number.isSafeInteger(n) && n >= lo && n <= hi;
    const validDate = n => validInt(n, 0, 4102444800000);
    const flag = x => typeof x === 'boolean';
    if (!run || !validDate(run.id) || !validDate(run.start) || !validInt(run.offset, -840, 840) ||
        !validInt(run.duration, 0, 86400) || run.duration % 60 ||
        (run.part !== undefined && !validInt(run.part, 1, 100000)) ||
        !validInt(run.elapsed, 0, limit(run)) || limit(run) < 1 ||
        !['running', 'stopped', 'complete', 'interrupted'].includes(run.status) ||
        (run.camera !== undefined && !flag(run.camera)) ||
        (run.camera && (run.demo || run.audio || run.frames || run.port !== 'none' || ![5, 10, 20].includes(run.threshold))) ||
        ![run.demo, run.audio, run.frames].every(flag) || !Object.hasOwn(ports, run.port) || typeof run.port !== 'string' ||
        !Array.isArray(run.rows) || run.rows.length !== run.elapsed || !Array.isArray(run.events) ||
        run.events.length > 3600) return false;
    const [min, max] = [[0, 0, 0, 0, 0, -50, 0, 0, 0, -5000], [100, 160, 10000, 100, 200, 380, 100000, 999, 999, 50000]];
    if (run.camera) {
      if (run.rows.some(row => row !== null && (!Array.isArray(row) || row.length !== 2 ||
          row.some(n => !validInt(n, 0, 100))))) return false;
    } else if (run.rows.some(row => row !== null && (!Array.isArray(row) || row.length !== 10 ||
        row.some((n, i) => !Number.isFinite(n) || n < min[i] || n > max[i])))) return false;
    if (!run.tab5 && run.events.filter(e => e?.clip || e?.frame || e?.trail).length > 100) return false;
    return run.events.every((e, i, a) => e && validInt(e.at, 0, run.elapsed - 1) && run.rows[e.at] &&
      (!i || e.at > a[i - 1].at) && Array.isArray(e.sources) && e.sources.length > 0 &&
      (!e.trail || (Array.isArray(e.trail) && (e.trail.length === 15 || e.trail.length === 60 || (run.camera && e.trail.length === 16)) &&
        e.trail.every(f => f === null || (Array.isArray(f) && f.length === 338 && f.every(n => validInt(n, 0, 255)))))) &&
      (e.note === undefined || ['light', 'bump', 'mark'].includes(e.note)) &&
      (!run.camera || (e.sources.length === 1 && e.sources[0] === 'motion')) &&
      e.sources.length <= 5 && e.sources.every(k => types.includes(k) && (k !== 'port' || run.port !== 'none')) &&
      validInt(e.peak, 0, 100) && [e.test, e.saved, e.clip, e.frame].every(flag) &&
      (run.tab5 || ((!e.clip || run.audio) && (!e.frame || run.frames))));
  }

  function matching(s) {
    const events = s.run?.events || [];
    if (s.channel === 'all') return events;
    if (s.channel === 'linked') return events.filter(e => (e.tab5Labels || e.sources).length > 1);
    return events.filter(e => s.channel === 'saved' ? e.saved : e.sources.includes(s.channel));
  }

  function trailFor(kind) {
    // Keep fifteen coarse change grids. The grids do not contain camera pixels.
    return Array.from({ length: 15 }, (_, i) => {
      const frame = Ghost.motion.demo(i / 4, kind);
      return [frame.level, frame.light, ...frame.cells];
    });
  }

  function addRow(run, row, test = false) {
    const at = run.elapsed++;
    run.rows.push(row);
    if (!row) return;
    const custom = hasCustomLimits(run.limits) ? run.limits : null;
    const hits = sources(row, run.port, custom);
    if (!hits.length) return;
    const last = run.events[run.events.length - 1];
    const wait = run.limits?.interval ?? 8;
    if (last && at - last.at < wait) {
      const hadMotion = last.sources.includes('motion');
      for (const id of hits) if (!last.sources.includes(id)) last.sources.push(id);
      if (hits.includes('motion') && !hadMotion && run.events.indexOf(last) < 100) {
        last.trail = trailFor('motion');
      }
      if (last.peak < row[0]) last.peak = row[0];
      last.test ||= test;
      return;
    }
    const media = run.events.length < 100;
    const event = { at, sources: hits, peak: row[0], saved: false, test, clip: run.audio && media, frame: run.frames && media };
    if (media && (hits.includes('motion') || run.frames)) event.trail = trailFor(hits.includes('motion') ? 'motion' : 'still');
    run.events.push(event);
  }

  // A preview uses the same thresholds, grouping, clock and files as a timed run.
  // The quiet intervals contain measurements. They do not contain random findings.
  function fillPreview(run) {
    const offsets = [1171, 3540, 6883, 7422, 11671, 15726, 19621, 21333, 25725, 28113];
    const patterns = [[3, 1], [4], [2, 1], [3], [1, 3, 2], [4], [2], [3, 1], [2, 4], [1]];
    const start = run.elapsed;
    const remain = limit(run) - start;
    const count = remain > 3600 ? 10 : remain > 900 ? 6 : 3;
    let index = 0;
    const times = offsets.map(n => start + Math.round(n * remain / 28800));
    run.demo = true;
    while (run.elapsed < limit(run)) {
      const t = run.elapsed;
      const dt = t - times[index];
      const row = sample(t, .38, false, run.port);
      if (Math.abs(dt) <= 6 && index < count) {
        const weight = Math.exp(-Math.abs(dt) * .61);
        const pattern = patterns[index];
        for (const i of pattern) {
          const top = [0, 68 + index % 4 * 4, 61 + index * 5, 34 + index * 5, 6.5 + index * .37][i];
          row[i] += (top - row[i]) * weight;
          row[i] = i === 4 ? Math.round(row[i] * 10) / 10 : Math.round(row[i]);
        }
        if (pattern.includes(3)) row[3] = Ghost.motion.demo(1.75 + Math.min(1.75, Math.max(-1.75, dt)), 'motion').level;
        if (index === 6 && dt === 0 && run.port !== 'none') row[9] = { magnetic: 430, thermal: 13.8, distance: .86 }[run.port];
        row[0] = Math.round(score(row, run.port));
      }
      addRow(run, row);
      if (dt === 0 && run.events.length && index < count) {
        const e = run.events[run.events.length - 1];
        if (index === 4) e.note = 'bump';
        if (index === 9) { e.note = 'light'; e.trail = trailFor('light'); }
      }
      if (dt >= 6 && index < offsets.length - 1) index++;
    }
  }

  // A browser checkpoint uses fixed units. The exported log always keeps plain numbers.
  // Keep short logs and readings with higher precision in the original JSON form.
  function layout(r) {
    if (r.camera) return [1, 1];
    const portFactor = { none: 1, magnetic: 1, thermal: 10, distance: 100 }[r.port];
    return [1, 1, 1, 1, 10, 10, 1, 1, 1, portFactor];
  }

  function pack(r) {
    if (r.elapsed < 120) return JSON.stringify(r);
    const factors = layout(r);
    const width = r.camera ? 2 : 13;
    const bytes = new Uint8Array(r.rows.length * width);
    let pos = 0;
    for (const row of r.rows) {
      if (!row) { bytes[pos] = 255; pos += width; continue; }
      for (let i = 0; i < factors.length; i++) {
        const value = Math.round(row[i] * factors[i]);
        const wide = i === 5 || i === 6 || i === 9;
        if (value < 0 || value > (wide ? 65535 : 254) || value / factors[i] !== row[i]) return JSON.stringify(r);
        bytes[pos++] = value & 255;
        if (wide) bytes[pos++] = value >> 8;
      }
    }
    let binary = '';
    for (let i = 0; i < pos; i += 16384) binary += String.fromCharCode(...bytes.subarray(i, i + 16384));
    return JSON.stringify({ ...r, rows: 'v1:' + btoa(binary) });
  }

  function unpack(text) {
    const r = JSON.parse(text);
    if (typeof r.rows !== 'string' || !r.rows.startsWith('v1:')) return r;
    const width = r.camera ? 2 : 13;
    const factors = layout(r);
    const binary = atob(r.rows.slice(3));
    if (binary.length !== r.elapsed * width || r.elapsed > partSize) throw Error('Invalid capture length.');
    r.rows = [];
    let pos = 0;
    while (pos < binary.length) {
      if (binary.charCodeAt(pos) === 255) { r.rows.push(null); pos += width; continue; }
      const row = [];
      for (let i = 0; i < factors.length; i++) {
        let value = binary.charCodeAt(pos++);
        if (i === 5 || i === 6 || i === 9) value += binary.charCodeAt(pos++) * 256;
        row.push(value / factors[i]);
      }
      r.rows.push(row);
    }
    return r;
  }

  function createCapture(s, message, invalidate) {
    const records = [];
    let tickMs = 0, quietMs = 0, camera = null;
    let beforeOptions = null;
    Object.assign(s, {
      records, unsaved: new Set(), liveReading: null, cameraThreshold: 10, saveMotion: true, replayView: 'grid', run: null, captureView: '',
      duration: 0, timer: 28800, draft: 28800, timerFrom: '', optionsFrom: '', limitsFrom: '',
      saveAudio: true, saveFrames: true, dim: true,
      limits: { ...defaultLimits }, draftLimits: { ...defaultLimits },
      deleteTarget: '', sdRootEvp: [], sdRootEvid: [], sdImportWarnings: [], sdDamagedSessions: [], sdRecoveredSessions: [],
      activeRootEvid: null, activeRootEvp: -1,
      replay: true, frameIndex: 7, asleep: false, channel: 'all', cursor: 0, storage: true,
      listen: false, soundMenu: false, listenMode: '1x', audioTime: 0, audioDuration: 5000, testPending: false,
    });

    try {
      // Keep switches separate from logs. Never restore an active camera or timer.
      for (const name of ['saveAudio', 'saveFrames', 'saveMotion', 'dim']) {
        if (localStorage.getItem(optionPrefix + name) === 'false') s[name] = false;
      }
      const rawLimits = localStorage.getItem(limitsKey);
      if (rawLimits) {
        try {
          const parsedLimits = JSON.parse(rawLimits);
          if (validLimits(parsedLimits)) {
            s.limits = { ...parsedLimits };
            s.draftLimits = { ...parsedLimits };
          }
        } catch { /* Ignore damaged limits key */ }
      }
      for (let i = 0; i < localStorage.length; i++) {
        const key = localStorage.key(i);
        if (!key.startsWith(prefix)) continue;
        try {
          const r = unpack(localStorage.getItem(key));
          if (!validateRun(r) || key !== prefix + r.id) continue;
          if (r.status === 'running') r.status = 'interrupted';
          records.push(r);
        } catch { /* A damaged session must not hide the other sessions. */ }
      }
      records.sort((a, b) => b.id - a.id);
    } catch { s.storage = false; }
    s.run = records[0] || null;

    function persistOption(name) {
      try {
        if (s[name]) localStorage.removeItem(optionPrefix + name);
        else localStorage.setItem(optionPrefix + name, 'false');
        return true;
      } catch {
        message('The browser could not save the option. The change lasts until you reload this tab.');
        return false;
      }
    }

    function toggle(name) {
      s[name] = !s[name];
      persistOption(name);
    }

    function save() {
      const r = s.run;
      if (!r) return;
      if (r.temporary || r.tab5) {
        s.unsaved.add(r.id);
        return;
      }
      try {
        // Keep only events whose sample is already in the checkpoint.
        const complete = r.camera && r.events.at(-1)?.at >= r.elapsed
          ? { ...r, events: r.events.slice(0, -1) } : r;
        localStorage.setItem(prefix + r.id, pack(complete));
        s.unsaved.delete(r.id);
        s.storage = true;
      } catch {
        s.unsaved.add(r.id);
        if (s.storage) message('Browser storage is full or unavailable. Export the session.');
        s.storage = false;
      }
    }

    function silence(keepMenu = false) {
      GhostSound.stop();
      s.audioTime = 0;
      s.listen = false;
      s.activeRootEvp = -1;
      if (!keepMenu) s.soundMenu = false;
    }

    function view(page) {
      silence();
      s.captureView = page;
      s.asleep = false;
      quietMs = 0;
      invalidate();
    }

    function hydrateEvent(event) {
      if (!event) return;
      if (event.bmpFile && !event.bmpImage && !event.bmpLoading && Ghost.decodeBmp) {
        event.bmpLoading = true;
        event.bmpFile.arrayBuffer()
          .then(buf => { event.bmpImage = Ghost.decodeBmp(buf); })
          .catch(() => { event.frame = false; })
          .finally(() => { event.bmpLoading = false; invalidate(); });
      }
      if (event.wavFile && !event.pcm && !event.wavLoading && Ghost.decodeWav) {
        event.wavLoading = true;
        event.wavFile.arrayBuffer()
          .then(buf => { event.pcm = Ghost.decodeWav(buf); })
          .catch(() => { event.clip = false; })
          .finally(() => { event.wavLoading = false; invalidate(); });
      }
      if (event.gtc2 && !event.gtc2Warm) {
        event.gtc2Warm = true;
        event.gtc2.readStep(event.gtc2.trigger).finally(() => invalidate());
      }
    }

    function review(run) {
      s.run = run;
      s.channel = 'all';
      s.cursor = 0;
      s.activeRootEvid = null;
      hydrateEvent(run?.events?.[0]);
      view('results');
    }

    function finish(status) {
      const r = s.run;
      if (!r || r.status !== 'running') return;
      if (camera) {
        camera.stop();
        camera = null;
        Ghost.motion.stop();
        s.webcam = false;
        s.cameraReading = s.liveReading = null;
      }
      if (s.testPending && r.elapsed < limit(r)) addRow(r, sample(r.elapsed, 1, true, r.port), true);
      r.status = status;
      s.testPending = false;
      save();
      review(r);
    }

    // An open-ended capture keeps recording when a log reaches eight hours.
    function nextPart() {
      const r = s.run;
      if (r.duration && elapsed(r) >= r.duration) {
        finish('complete');
        return;
      }
      const carry = camera ? camera.stop() : null;
      r.status = 'complete';
      save();
      s.run = {
        ...r, id: Math.max(Date.now(), r.id + 1), start: r.start + r.elapsed * 1000,
        elapsed: 0, part: r.part + 1, status: 'running', rows: [], events: [],
      };
      records.unshift(s.run);
      if (camera) camera = Ghost.cameraLog(s.run, limit(s.run), s.saveMotion ? Ghost.motion.snapshot : null, carry);
      save();
      invalidate();
    }

    function start(demo, temporary = false) {
      const time = new Date();
      // Review has no setup screen. Its demo includes examples of both file types.
      const examples = demo && s.captureView === 'list';
      if (demo) {
        time.setDate(time.getDate() - 1);
        time.setHours(22, 0, 0, 0);
      }
      const id = Math.max(Date.now(), (records[0]?.id || 0) + 1);
      const customLimits = hasCustomLimits(s.limits) ? { ...s.limits } : undefined;
      s.run = {
        id, part: 1, start: time.getTime(), offset: -time.getTimezoneOffset(),
        duration: temporary ? 60 : demo ? 28800 : s.duration,
        elapsed: 0, status: 'running', demo: Boolean(demo),
        audio: temporary ? false : (examples || s.saveAudio),
        frames: temporary ? false : (examples || s.saveFrames),
        port: portKey(s), rows: [], events: [],
      };
      if (temporary) s.run.temporary = true;
      if (customLimits && !demo) s.run.limits = customLimits;
      if (s.webcam && !demo && !temporary) {
        Object.assign(s.run, { camera: true, threshold: s.cameraThreshold, audio: false, frames: false, port: 'none' });
        Ghost.motion.recordFrames(s.saveMotion);
        camera = Ghost.cameraLog(s.run, limit(s.run), s.saveMotion ? Ghost.motion.snapshot : null);
      }
      records.unshift(s.run);
      tickMs = 0;
      s.hold = false;
      s.scan = s.found = s.armAt = s.resetAt = s.spike = 0;
      s.clicks = s.armed = s.trap = s.sweep = s.wire = s.testPending = false;
      view('live');
      if (demo) {
        fillPreview(s.run);
        finish('complete');
      } else save();
    }

    function insertRun(run, persist = true) {
      const current = records.find(r => r.id === run.id);
      if (current && !run.tab5 && JSON.stringify(current) === JSON.stringify(run)) {
        review(current);
        return current;
      }
      if (current) run.id = Math.max(Date.now(), (records[0]?.id || 0) + 1);
      records.unshift(run);
      if (!persist || run.tab5) s.unsaved.add(run.id);
      else {
        s.run = run;
        save();
      }
      return run;
    }

    function importLog(text) {
      try {
        if (text.length > 8000000) throw Error();
        if (/^GT[1-4],/.test(text) && Ghost.parseTab5Log) {
          const tab5Run = Ghost.parseTab5Log(text);
          const added = insertRun(tab5Run, false);
          review(added);
          return true;
        }
        const run = JSON.parse(text);
        if (!validateRun(run) || run.status === 'running') throw Error();
        const current = records.find(r => r.id === run.id);
        if (current && JSON.stringify(current) === JSON.stringify(run)) {
          review(current);
          return true;
        }
        if (current) run.id = Math.max(Date.now(), records[0].id + 1);
        records.unshift(run);
        review(run);
        save();
        return true;
      } catch {
        message('Invalid capture log. Open session.json, a GhostTrap ZIP, or a Tab5 LOG.CSV.');
        return false;
      }
    }

    function importFolder(bundle) {
      const {
        sessions = [], rootEvp = [], rootEvid = [],
        warnings = [], damagedSessions = [], recoveredSessions = [],
      } = bundle || {};
      s.sdRootEvp = rootEvp;
      s.sdRootEvid = rootEvid;
      s.sdImportWarnings = Array.from(warnings);
      s.sdDamagedSessions = Array.from(damagedSessions);
      s.sdRecoveredSessions = Array.from(recoveredSessions);
      s.activeRootEvid = null;
      let newest = null;
      // Insert oldest-to-newest so newest lands at records[0].
      for (let i = sessions.length - 1; i >= 0; i--) {
        const added = insertRun(sessions[i], false);
        if (i === 0) newest = added;
      }
      const notes = [];
      if (newest) {
        if (sessions.length === 1 && !damagedSessions.length) review(newest);
        else {
          s.run = newest;
          view('list');
        }
        const extras = rootEvp.length + rootEvid.length;
        notes.push('Opened ' + sessions.length + (sessions.length === 1 ? ' Tab5 hunt' : ' Tab5 hunts') +
          (extras ? ' and ' + extras + ' root card ' + (extras === 1 ? 'file' : 'files') : ''));
      } else if (rootEvp.length || rootEvid.length) {
        view('list');
        const totalRoot = rootEvp.length + rootEvid.length;
        notes.push('Loaded ' + totalRoot + ' root card ' + (totalRoot === 1 ? 'file' : 'files') + ' from microSD');
      }
      if (recoveredSessions.length) {
        notes.push('recovered from LOG.BAK: ' + recoveredSessions.map(r => r.session).join(', '));
      }
      if (damagedSessions.length) {
        notes.push('skipped damaged ' + (damagedSessions.length === 1 ? 'session: ' : 'sessions: ') +
          damagedSessions.map(d => d.session).join(', '));
      }
      if (notes.length) message(notes.join(' · ') + '.');
    }

    function tick(ms) {
      if (s.listen && (s.audioTime += ms) >= s.audioDuration) { silence(s.soundMenu); invalidate(); }
      if (s.captureView === 'frame' && s.replay) s.replayMs += ms;
      if (s.captureView !== 'live') return;
      const r = s.run;
      tickMs += ms;
      quietMs += ms;
      if (s.helpOpen) quietMs = 0;
      if (s.dim && !s.helpOpen && quietMs > 30000 && !s.asleep) { s.asleep = true; invalidate(); }
      if (camera) {
        const sec = r.elapsed, count = r.events.length;
        const sample = s.liveReading = Ghost.motion.sample();
        s.liveStatus = camera.advance(ms, sample);
        s.localArea = sample ? sample.level + '%' : '–';
        s.localLight = sample ? sample.light + '%' : '–';
        if (r.elapsed >= limit(r)) nextPart();
        else if (sec !== r.elapsed || count !== r.events.length) {
          if (r.elapsed % 15 === 0 || r.events.at(-1)?.at === r.elapsed - 1) save();
          invalidate();
        }
        return;
      }
      if (tickMs < 1000) return;
      // A background tab can miss readings. Never fill a gap with measurements.
      while (tickMs >= 2000 && r.elapsed < limit(r)) {
        addRow(r, null);
        tickMs -= 1000;
      }
      if (r.elapsed < limit(r)) {
        tickMs -= 1000;
        const before = r.events.length;
        const row = s.testPending ? sample(r.elapsed, 1, true, r.port) : s.trace[s.trace.length - 1].slice();
        addRow(r, row, s.testPending || !!s.spike);
        s.testPending = false;
        if (r.events.length !== before || r.elapsed % 15 === 0) save();
      }
      if (r.elapsed >= limit(r)) nextPart();
      else invalidate();
    }

    function hasReplay(event) {
      return Boolean(event?.trail || event?.streamFrames || Ghost.motionFrames(event));
    }

    function hasColorReplay(run, event) {
      return Boolean(event?.gtc2 || Ghost.motionFrames(event) || (run?.camera && Ghost.motionFrames(event)));
    }

    function action(name, value) {
      const r = s.run;
      const list = matching(s);
      const event = list[s.cursor];
      quietMs = 0;
      if (s.listen && name !== 'listenMode') {
        const sameRoot = name === 'playRootEvp' && Number(value) === s.activeRootEvp;
        silence(name === 'bookmark');
        if (name === 'listen' || sameRoot) return true;
      }
      switch (name) {
        case 'setup':
        case 'options':
          beforeOptions = { saveAudio: s.saveAudio, saveFrames: s.saveFrames, saveMotion: s.saveMotion, dim: s.dim };
          s.optionsFrom = s.captureView === 'setup' ? s.optionsFrom : s.captureView;
          view('setup');
          break;
        case 'applyOptions':
          beforeOptions = null;
          view(s.optionsFrom || '');
          break;
        case 'cancelOptions':
          if (beforeOptions) {
            for (const [k, v] of Object.entries(beforeOptions)) {
              if (s[k] !== v) {
                s[k] = v;
                persistOption(k);
              }
            }
            beforeOptions = null;
          }
          view(s.optionsFrom || '');
          break;
        case 'limits':
          s.draftLimits = { ...s.limits };
          s.limitsFrom = s.captureView === 'limits' ? s.limitsFrom : s.captureView;
          view('limits');
          break;
        case 'adjustLimit': {
          const [field, rawDelta] = String(value).split(':');
          const delta = Number(rawDelta);
          if (Object.hasOwn(defaultLimits, field) && Number.isFinite(delta)) {
            const nextVal = s.draftLimits[field] + delta;
            s.draftLimits[field] = Math.max(minLimits[field], Math.min(maxLimits[field], nextVal));
          }
          break;
        }
        case 'defaultLimits':
          s.draftLimits = { ...defaultLimits };
          break;
        case 'applyLimits':
          s.limits = { ...s.draftLimits };
          try {
            if (hasCustomLimits(s.limits)) localStorage.setItem(limitsKey, JSON.stringify(s.limits));
            else localStorage.removeItem(limitsKey);
          } catch {
            message('The browser could not save the alert limits.');
          }
          view(s.limitsFrom || '');
          break;
        case 'cancelLimits':
          s.draftLimits = { ...s.limits };
          view(s.limitsFrom || '');
          break;
        case 'unlimited': s.duration = 0; break;
        case 'timer':
          s.draft = s.timer;
          s.timerFrom = s.captureView;
          view('timer');
          break;
        case 'duration': if (durations.includes(+value)) s.draft = +value; break;
        case 'adjust': s.draft = Math.max(60, Math.min(86400, s.draft + Number(value))); break;
        case 'setTime': s.duration = s.timer = s.draft; view(s.timerFrom); break;
        case 'cancelTime': view(s.timerFrom); break;
        case 'sensitivity': if ([5, 10, 20].includes(+value)) s.cameraThreshold = +value; break;
        case 'markMoment': {
          if (!camera) break;
          const count = r.events.length;
          camera.advance(0, Ghost.motion.sample(), true);
          message(count === r.events.length ? 'Wait eight seconds between findings.' : 'Marked the current time.');
          break;
        }
        case 'audio': toggle('saveAudio'); break;
        case 'frames': toggle('saveFrames'); break;
        case 'motionFrames': if (s.captureView === 'setup') toggle('saveMotion'); break;
        case 'dim': toggle('dim'); break;
        case 'start': if (!s.webcam || s.captureView === 'setup') start(false, false); break;
        case 'testSensors': start(false, true); break;
        case 'demo': start(true, false); break;
        case 'sleep': s.asleep = true; break;
        case 'wake': s.asleep = false; break;
        case 'finish': finish('stopped'); break;
        case 'forward':
          if (camera) break;
          do {
            fillPreview(s.run);
            if (!s.run.duration) finish('stopped');
            else nextPart();
          } while (s.captureView === 'live');
          break;
        case 'sessions': s.activeRootEvid = null; view('list'); break;
        case 'home': if (s.captureView !== 'live') view(''); break;
        case 'review': if (records[+value]) review(records[+value]); break;
        case 'channel': silence(); s.channel = value; s.cursor = 0; hydrateEvent(matching(s)[0]); break;
        case 'event':
          if (list[+value]) {
            if (+value !== s.cursor) silence();
            s.cursor = +value;
            hydrateEvent(list[s.cursor]);
          }
          break;
        case 'bookmark':
          if (!event) break;
          event.saved = !event.saved;
          s.cursor = Math.max(0, Math.min(s.cursor, matching(s).length - 1));
          save();
          break;
        case 'listen':
          if (s.captureView !== 'results' || !event?.clip) break;
          if (s.soundMenu) {
            silence(false);
          } else {
            silence(false);
            s.soundMenu = true;
            s.listenMode = '1x';
            hydrateEvent(event);
          }
          break;
        case 'listenMode': {
          if (s.captureView !== 'results' || !event?.clip) break;
          const mode = ['1x', '0.5x', 'reverse'].includes(value) ? value : '1x';
          if (s.listen && s.listenMode === mode) {
            silence(true);
            break;
          }
          s.soundMenu = true;
          if (!s.sound) {
            message('Turn on sound to hear the clip.');
            break;
          }
          const startEventClip = () => {
            GhostSound.stop();
            const baseMs = event.pcm ? Math.max(250, Math.round(event.pcm.duration * 1000)) : 5000;
            s.listen = true;
            s.listenMode = mode;
            s.audioTime = 0;
            s.audioDuration = mode === '0.5x' ? baseMs * 2 : baseMs;
            GhostSound.playEvent(event, mode);
          };
          if (event.wavFile && !event.pcm && Ghost.decodeWav) {
            s.listenMode = mode;
            event.wavFile.arrayBuffer().then(buf => {
              event.pcm = Ghost.decodeWav(buf);
              if (s.sound && s.captureView === 'results' && matching(s)[s.cursor] === event && s.soundMenu) {
                startEventClip();
                invalidate();
              }
            }).catch(() => message('Could not decode the WAV clip.'));
            break;
          }
          startEventClip();
          break;
        }
        case 'playRootEvp': {
          const item = s.sdRootEvp[Number(value)];
          if (!item) break;
          if (!s.sound) { message('Turn on sound to hear the EVP clip.'); break; }
          const startRoot = pcm => {
            GhostSound.stop();
            s.listen = true;
            s.activeRootEvp = Number(value);
            s.audioTime = 0;
            s.audioDuration = Math.max(250, Math.round(pcm.duration * 1000));
            GhostSound.playPcm?.(pcm.samples, pcm.rate);
            invalidate();
          };
          if (item.pcm) startRoot(item.pcm);
          else if (Ghost.decodeWav) {
            item.file.arrayBuffer().then(buf => {
              item.pcm = Ghost.decodeWav(buf);
              if (s.sound) startRoot(item.pcm);
            }).catch(() => message('Could not decode ' + item.name + '.'));
          }
          break;
        }
        case 'openRootEvid': {
          const item = s.sdRootEvid[Number(value)];
          if (!item) break;
          s.activeRootEvid = item;
          if (!item.bmpImage && Ghost.decodeBmp) {
            item.file.arrayBuffer().then(buf => {
              item.bmpImage = Ghost.decodeBmp(buf);
              invalidate();
            }).catch(() => message('Could not decode ' + item.name + '.'));
          }
          view('rootImage');
          break;
        }
        case 'closeRootEvid':
          s.activeRootEvid = null;
          view('list');
          break;
        case 'dismissImportBanner':
          s.sdImportWarnings = [];
          s.sdDamagedSessions = [];
          s.sdRecoveredSessions = [];
          break;
        case 'detail': s.second = event?.at || 0; view('detail'); break;
        case 'time': s.second = Math.max(0, Math.min(r.elapsed - 1, Number(value))); view('detail'); break;
        case 'image':
          if (event?.frame && (event.bmpFile || event.bmpImage || event.trail?.[event.trail.length === 60 ? 30 : 7])) {
            hydrateEvent(event);
            view('image');
          }
          break;
        case 'frame': {
          if (!hasReplay(event)) break;
          hydrateEvent(event);
          s.replayView = hasColorReplay(r, event) ? 'trails' : 'grid';
          s.replay = !globalThis.matchMedia?.('(prefers-reduced-motion: reduce)').matches;
          s.replayMs = 0;
          const frames = Ghost.replayFrames(event);
          s.frameIndex = Ghost.replayIndex(frames, 0);
          view('frame');
          break;
        }
        case 'replayView':
          if (s.captureView === 'frame' && hasColorReplay(r, event) &&
              ['trails', 'camera', 'grid'].includes(value)) s.replayView = value;
          break;
        case 'freeze': {
          const frames = event ? Ghost.replayFrames(event) : [];
          if (frames.length) {
            const first = frames[0].ms;
            if (s.replay) {
              const stepMs = (frames[0].image || frames[0].streamed || frames.length === 60) ? 1000 / (event.gtc2?.fps || 15) : 250;
              const duration = frames.at(-1).ms - first + stepMs;
              s.frameIndex = Ghost.replayIndex(frames, first + s.replayMs % duration);
            } else {
              const idx = Math.max(0, Math.min(s.frameIndex, frames.length - 1));
              s.replayMs = frames[idx].ms - first;
            }
          } else {
            s.replayMs = 0;
          }
          s.replay = !s.replay;
          break;
        }
        case 'position':
        case 'seek': {
          if (s.captureView !== 'frame' || !hasReplay(event)) break;
          const frames = Ghost.replayFrames(event);
          let index = Number(value);
          if (name === 'position') {
            const ms = (index - 7) * 250;
            index = Ghost.replayIndex(frames, ms);
            if (ms > 0 && frames[index]?.ms <= 0 && frames[index + 1]) index++;
          }
          if (frames[index]) {
            s.replay = false;
            s.frameIndex = index;
            if (event.gtc2 && !frames[index].image && !frames[index].loading) {
              frames[index].loading = true;
              event.gtc2.readStep(index).finally(() => { frames[index].loading = false; invalidate(); });
            }
          }
          break;
        }
        case 'return':
          s.deleteTarget = '';
          view('results');
          break;
        case 'remove':
          s.deleteTarget = '';
          view('remove');
          break;
        case 'askDelete':
          if (value === 'finding' && event) s.deleteTarget = 'finding';
          else if (value === 'hunt') s.deleteTarget = 'hunt';
          break;
        case 'cancelDelete':
          if (s.deleteTarget) s.deleteTarget = '';
          else view('results');
          break;
        case 'confirmFinding':
        case 'deleteFinding': {
          if (!r || !event) break;
          const idx = r.events.indexOf(event);
          if (idx >= 0) {
            Ghost.setMotionFrames?.(event, null);
            r.events.splice(idx, 1);
          }
          s.deleteTarget = '';
          const nextMatches = matching(s);
          s.cursor = Math.max(0, Math.min(s.cursor, nextMatches.length - 1));
          if (!r.temporary && !r.tab5 && !s.unsaved.has(r.id)) save();
          message('Deleted the finding.');
          view('results');
          break;
        }
        case 'confirm':
          try {
            localStorage.removeItem(prefix + r.id);
            s.storage = true;
          } catch {
            if (s.storage) { message('The browser could not delete the session.'); break; }
          }
          s.deleteTarget = '';
          s.unsaved.delete(r.id);
          Ghost.forgetFrames(r);
          records.splice(records.indexOf(r), 1);
          s.run = records[0] || null;
          view('list');
          break;
        default: return false;
      }
      return true;
    }

    return {
      action, tick, importLog, importFolder, hydrateEvent,
      interrupt() {
        if (camera) finish('interrupted');
        else if (s.webcam && ['setup', 'timer'].includes(s.captureView)) view('');
      },
      checkpoint() { if (s.captureView === 'live') save(); },
    };
  }

  Object.assign(Ghost, {
    durations, defaultLimits, minLimits, maxLimits,
    elapsed, limit, span, stamp, validateRun, matching, addRow, fillPreview, createCapture,
  });
})();
