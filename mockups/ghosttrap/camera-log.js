'use strict';

(() => {
  // Keep camera pixels outside the log. Checkpoints and exports contain grids only.
  const color = new Map();
  const motionFrames = event => color.get(event);
  const forgetFrames = run => run.events.forEach(event => color.delete(event));
  globalThis.addEventListener?.('pagehide', () => color.clear());

  const setMotionFrames = (event, frames) => {
    if (frames) color.set(event, frames);
    else color.delete(event);
  };
  const grids = new WeakMap();
  function replayFrames(event) {
    if (color.has(event)) return color.get(event);
    if (event?.streamFrames) return event.streamFrames;
    if (!event?.trail) return [];
    if (!grids.has(event)) {
      const frames = [];
      const fast = event.trail.length === 60;
      const center = fast ? 30 : 7;
      event.trail.forEach((grid, i) => {
        if (!grid) return;
        const [level, light, ...cells] = grid;
        const ms = fast ? Math.round((i - center) * 1000 / 15) : (i - center) * 250;
        frames.push({ ms, reading: { level, light, cells } });
      });
      grids.set(event, frames);
    }
    return grids.get(event);
  }

  // Hold the last measured image across a gap. Keep its original time on the screen.
  const replayIndex = (frames, ms) => Math.max(0, frames.findLastIndex(f => f.ms <= ms));

  // 900 RGB565 images at 160 × 90 use 26 MB. Reserve room for grids and the two-second buffer.
  const capacity = 900;
  function append(clip, sample) {
    const { frames, start } = clip;
    const ms = sample.at - start;
    const index = clip.count++;
    // Keep the last image even if a long recording requires a lower frame rate.
    const last = frames.at(-1);
    if (last && last.ms !== 0 && last.index % clip.stride !== 0) frames.pop();
    frames.push({ ms, index, image: sample.image, reading: sample.reading });
    let count = 0;
    for (const replay of color.values()) count += replay.length;
    while (color.size > 8 || (count > capacity && color.size > 1)) {
      const oldest = color.keys().next().value;
      count -= color.get(oldest).length;
      color.delete(oldest);
    }
    if (frames.length > capacity) {
      // Keep the original times and the trigger. Never truncate a long movement.
      clip.stride *= 2;
      const keep = frames.filter(f => f.ms === 0 || f.index % clip.stride === 0 || f === frames.at(-1));
      frames.splice(0, frames.length, ...keep);
    }
  }

  function cameraLog(run, limit = run.duration || 28800, snapshot = null, carry = null) {
    const before = carry?.before ? carry.before.slice() : Array(7).fill(null);
    const recent = carry?.recent ? carry.recent.slice() : [];
    let clock = 0, next = 0, lastTrigger = -Infinity;
    let pending = null, toFill = 0, high = false, clip = null;
    let continuing = Boolean(carry?.continuing);
    let peak = null, previous = null, lastGrid = null;

    function mark(frame, at, manual, image, reading) {
      if (!frame || at < lastTrigger + 8 || at >= limit) return false;
      const event = {
        at, sources: ['motion'], peak: frame[0], saved: manual, test: false, clip: false, frame: false,
      };
      if (manual) event.note = 'mark';
      // Keep the original quarter-second grids for exports and earlier versions of Review.
      if (run.events.length < 100) {
        const after = Array(image && !manual ? 8 : 7).fill(null);
        event.trail = [...before,frame,...after];
        pending = { trail: event.trail, trigger: reading };
        toFill = 8;
      }
      if (image && !manual) {
        clip = { start: clock, end: clock + 2000, frames: [], stride: 1, count: 0 };
        color.set(event, clip.frames);
        for (const sample of recent) append(clip, sample);
      }
      run.events.push(event);
      lastTrigger = at;
      continuing = false;
      return true;
    }

    function grid(frame, reading) {
      // A trigger can fall between two grid samples. Do not save the same reading twice.
      if (pending?.trigger && reading === pending.trigger) {
        pending.trigger = null;
      } else if (pending) {
        pending.trail[toFill++] = frame;
        if (toFill === pending.trail.length) pending = null;
      }
      before.shift();
      before.push(frame);
    }

    function flush() {
      if (run.elapsed >= limit) return;
      run.rows.push(peak ? peak.slice(0,2) : null);
      run.elapsed++;
      peak = null;
    }

    function advance(ms, reading, manual = false) {
      clock += ms;
      const at = Math.min(limit-1,Math.floor(clock/1000));
      let due = false;
      while (next <= clock && next < limit*1000) {
        if (next && next % 1000 === 0) flush();
        if (clock-next >= 250) grid(null);
        else due = true;
        next += 250;
      }
      const fresh = reading && reading !== previous && clock < limit*1000;
      const frame = reading && (fresh || manual || due) ? [reading.level,reading.light,...reading.cells] : null;
      if (fresh || (manual && frame)) {
        const image = fresh && snapshot ? snapshot(reading) : null;
        if (!peak || frame[0] > peak[0]) peak = frame;
        while (recent.length && clock - recent[0].at > 2000) recent.shift();
        const active = frame[0] >= run.threshold || (continuing && at === 0 && frame[0] >= run.threshold / 2);
        if (at >= 1) continuing = false;
        if (clip && clock > clip.end) clip = null;
        if (manual) mark(frame, at, true, image, reading);
        else if (active && (!high || at >= lastTrigger + 8) && !clip) {
          if (mark(frame, at, false, image, reading)) high = true;
        } else if (!active) {
          high = false;
        }
        // Match the tablet. After the trigger, half the threshold keeps the recording open.
        if (clip && frame[0] >= run.threshold / 2) clip.end = clock + 2000;
        if (image) {
          const sample = { at: clock, image, reading };
          if (clip) append(clip, sample);
          if (recent.length === 32) recent.shift();
          recent.push(sample);
        }
        previous = reading;
      }
      if (due) {
        grid(reading !== lastGrid ? frame : null, reading);
        lastGrid = reading;
      }
      if (clock >= limit*1000 && run.elapsed < limit) flush();
      if (!reading) return 'No signal';
      return ({light:'Light change', dark:'Low light', still:'Still', motion:'Motion'})[reading.kind];
    }

    function stop() {
      if (peak || run.events.at(-1)?.at === run.elapsed) flush();
      const carryState = {
        before: before.slice(),
        recent: recent.map(item => ({ ...item, at: item.at - clock })),
        continuing: Boolean(clip),
      };
      recent.length = 0;
      clip = pending = null;
      previous = lastGrid = null;
      return carryState;
    }

    return { advance, stop };
  }

  Object.assign(Ghost, { cameraLog, motionFrames, setMotionFrames, forgetFrames, replayFrames, replayIndex });
})();
