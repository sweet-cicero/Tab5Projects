'use strict';

(() => {
  // The preview stores one change grid per quarter second near a trigger.
  // The grid contains no video pixels. A null grid is a missing measurement.
  function cameraLog(run, limit = run.duration || 28800) {
    const before = Array(7).fill(null);
    let clock = 0, next = 0, lastTrigger = -Infinity;
    let pending = null, toFill = 0, high = false;
    let peak = null, reason = '', previous = null;

    function mark(frame, at, manual) {
      if (!frame || at < lastTrigger + 8 || at >= limit) return;
      const event = {
        at, sources: ['motion'], peak: frame[0], saved: manual, test: false, clip: false, frame: false,
      };
      if (manual) event.note = 'mark';
      // Limit the size of a browser log. Keep the times after the grid budget runs out.
      if (run.events.length < 100) {
        event.trail = [...before,frame,...Array(7).fill(null)];
        pending = event;
        toFill = 8;
      }
      run.events.push(event);
      lastTrigger = at;
    }

    function grid(frame, at, manual) {
      if (pending) {
        pending.trail[toFill++] = frame;
        if (toFill === 15) pending = null;
      }
      if (frame && (!peak || frame[0] > peak[0])) peak = frame;
      const active = frame && frame[0] >= run.threshold;
      if (manual || (active && !high)) mark(frame, at, manual);
      high = !!active;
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
      while (next <= clock && next < limit*1000) {
        if (next && next % 1000 === 0) flush();
        const fresh = reading && clock-next < 250 && reading !== previous;
        const frame = fresh ? [reading.level,reading.light,...reading.cells] : null;
        grid(frame,Math.floor(next/1000), manual && fresh);
        if (fresh) previous = reading;
        next += 250;
      }
      if (manual && reading && at >= lastTrigger + 8) {
        const frame = [reading.level,reading.light,...reading.cells];
        if (!peak || peak[0] < frame[0]) peak = frame;
        mark(frame,at,true);
      }
      if (clock >= limit*1000 && run.elapsed < limit) flush();
      if (!reading) reason = 'No signal';
      else reason = ({light:'Light change', dark:'Low light', still:'Still', motion:'Motion'})[reading.kind];
      return reason;
    }

    function stop() {
      if (peak || run.events.at(-1)?.at === run.elapsed) flush();
    }

    return { advance, stop };
  }

  Ghost.cameraLog = cameraLog;
})();
