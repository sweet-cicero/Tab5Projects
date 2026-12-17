'use strict';

(() => {
  const { action, icon, field, plot, sensors, channels, stamp, span, matching, two, ports } = Ghost;
  const status = r => ({ interrupted: 'Interrupted', complete: 'Complete', stopped: 'Stopped', running: 'Running' })[r.status];
  const durationLabel = d => d % 3600 ? d / 60 + ' min' : d / 3600 + ' h';
  const timerSwitch = s => `<div class="timer-switch">
    ${action('unlimited', 'Until I stop', 'infinite', '', !s.duration)}
    ${action('timer', s.duration ? span(s.duration).slice(0, 5) : 'Set timer', 'clock', '', !!s.duration)}
  </div>`;
  const recordingTime = r => r.duration ?
    `<progress value="${Ghost.elapsed(r)}" max="${r.duration}" aria-label="Capture progress"></progress>` :
    `<div class="open-ended"><b></b></div>`;
  const name = (id, run) => channels.find(c => c.id === id)?.name || ports[run.port]?.[0] || 'Port A';
  const sourceNames = (event, run) => event.tab5Labels?.length
    ? event.tab5Labels.join(' + ')
    : event.sources.map(k => name(k, run)).join(' + ');
  const check = (a, b, c = 'tick') => `<div class="check-line">${icon(c)}<span>${a}</span><b>${b}</b></div>`;
  const home = () => action('home', 'Home', 'home');
  const header = (title, symbol, label, controls) => `<header class="capture-title">
    <h2>${icon(symbol)}${title}</h2><span class="capture-tag">${label}</span>
    <div>${action('help', 'Help', 'help', 'help-key')}${controls}</div></header>`;
  const back = () => action('return', 'Findings', 'left');
  const storage = s => s.storage ? 'Browser storage' : 'Memory only';
  const portName = s => ports[Ghost.portKey(s)][0];
  const sourceList = s => [
    ...channels.map(c => [c.icon, c.name]), ['bolt', 'Power'], ['temp', 'Chip temp'],
    ...(s.source === 'off' ? [] : [['port', portName(s)]]),
  ];
  const test = (s, r) => r.tab5 ? 'Tab5 microSD · #' + String(r.tab5Id || 1).padStart(8, '0') :
    r.temporary ? 'Sensor test · Memory only' :
    s.unsaved.has(r.id) ? 'Memory only' : r.camera ? 'Local camera' : r.demo ? 'Demo' : 'Simulation';
  const crossesDay = r => !r.clockUnavailable && stamp(r, 0, 'date') !== stamp(r, r.elapsed, 'date');
  const range = r => r.clockUnavailable
    ? `${stamp(r, 0, 'date')} · ${span(r.elapsed)}`
    : `${stamp(r, 0, 'date')} · ${stamp(r, 0, 'short')} – ${crossesDay(r) ? stamp(r, r.elapsed, 'date') + ' · ' : ''}${stamp(r, r.elapsed, 'short')}`;
  const indicator = value => `<span class="option-state">${value ? 'ON' : 'OFF'}</span>`;
  const row = (key, label, symbol, on) => action(key, label + indicator(on), symbol, 'capture-option', on);
  const intro = (title, text) => `<div class="empty-copy"><h3>${title}</h3><p>${text}</p></div>`;
  const fraction = (r, t) => Math.max(0, Math.min(1, t / Math.max(1, r.elapsed - 1)));
  const triggerGrid = e => e?.trail?.[e.trail.length === 60 ? 30 : 7];
  const hasImage = e => Boolean(e?.frame && (e.bmpFile || e.bmpImage || triggerGrid(e)));
  const hasColorClip = e => Boolean(e?.gtc2 || Ghost.motionFrames(e));
  const hasReplay = e => Boolean(e?.trail || e?.streamFrames || hasColorClip(e));
  const tab5MediaPath = (r, at, ext) => `GT/${String(r.tab5Id || 1).padStart(8, '0')}/M${two(Math.floor(at / 600))}/${String(at).padStart(5, '0')}.${ext}`;
  const escapeHtml = value => String(value ?? '').replace(/[&<>"']/g, ch => ({
    '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
  })[ch]);

  function timer(s) {
    const adjust = (step, label, num) => `<div class="timer-unit">
      <span>${label}</span>
      ${action('adjust:' + step, '', 'more', '', null, s.draft >= 86400)}
      <b>${two(num)}</b>
      ${action('adjust:-' + step, '', 'less', '', null, s.draft <= 60)}
    </div>`;
    return `${header('Set timer', 'clock', '1 min to 24 h', action('cancelTime', 'Cancel', 'close'))}
      <section class="timer-picker">
        <div class="timer-value">
          ${adjust(3600, 'Hours', Math.floor(s.draft / 3600))}
          <b>:</b>
          ${adjust(60, 'Minutes', s.draft / 60 % 60)}
        </div>
        <div class="durations">${Ghost.durations.map(v => action('duration:' + v, durationLabel(v), '', '', v === s.draft)).join('')}</div>
        <p>Capture stops when the timer reaches zero. You can stop early.</p>
      </section>
      <footer class="capture-buttons">${action('cancelTime', 'Cancel', 'close') + action('setTime', 'Use timer · ' + span(s.draft).slice(0, 5), 'tick', 'primary')}</footer>`;
  }

  function cameraSetup(s) {
    return `${header('Camera capture', 'camera', 'Local camera', action('cancelOptions', 'Cancel', 'close'))}
      <div class="capture-setup camera-setup">
        <div class="setup-main">
          <div class="section-title">Duration</div>
          ${timerSwitch(s)}
          <div class="section-title">Motion trigger<span>Changed area</span></div>
          <div class="durations sensitivity">${[5, 10, 20].map(v => action('sensitivity:' + v, v + '%', '', '', v === s.cameraThreshold)).join('')}</div>
          <div class="camera-options">
            ${row('motionFrames', 'Save motion frames', 'camera', s.saveMotion)}
            ${row('dim', 'Auto dim', 'moon', s.dim)}
          </div>
          <p>Ask everyone in the area before you start. Keep this tab visible and the device awake. If you leave the tab, Capture stops.</p>
        </div>
        <aside class="setup-status">
          <div class="section-title">Local camera</div>
          ${check('Color images', s.saveMotion ? 'Memory only' : 'Off', 'camera')}
          ${check('Microphone', 'Off', 'muted')}
          ${check('Saved log', 'Levels and grids', 'motion')}
          <p>${s.saveMotion
            ? 'Keep images from 2 s before motion through 2 quiet seconds. This tab holds up to 8 replays (30 MB). Reloading clears the images.'
            : 'The camera shows live video. Capture keeps no camera images.'}</p>
          <p>${s.storage ? 'The first 100 findings include grids.' : 'Storage is unavailable. Export before you leave.'} Export excludes camera images.</p>
        </aside>
      </div>
      <footer class="capture-buttons">${action('cancelOptions', 'Cancel', 'close') + action('applyOptions', 'Apply', 'tick') + action('start', 'Start camera capture', 'rec', 'primary')}</footer>`;
  }

  function setup(s) {
    if (s.webcam) return cameraSetup(s);
    const inputs = sourceList(s);
    const estimate = (7.3728 * (s.duration || 28800) / 28800 + (s.saveMotion ? 175.104 : 2.0292) + (s.saveAudio ? 16.0044 : 0) + (s.saveFrames ? 69.1254 : 0)).toFixed(1);
    return `${header('Capture options', 'grid', 'Ask everyone before you record', action('cancelOptions', 'Cancel', 'close'))}
      <div class="capture-setup">
        <div class="setup-main">
          <div class="section-title">Options<span>All three start ON</span></div>
          <div class="capture-options options-stack">
            ${row('motionFrames', 'Save motion frames', 'camera', s.saveMotion)}
            ${row('frames', 'Save photos', 'camera', s.saveFrames)}
            ${row('audio', 'Save sound clips', 'radioWaves', s.saveAudio)}
          </div>
          <div class="section-title">Duration &amp; display<span>${two(inputs.length)} sensors active</span></div>
          <div class="setup-secondary">
            ${timerSwitch(s)}
            ${row('dim', 'Auto dim (30 s)', 'moon', s.dim)}
          </div>
          <p class="option-help">Tap Apply to save your choices. Your choices stay until you change them.</p>
        </div>
        <aside class="setup-status">
          <div class="section-title">Tab5 checks<span>Trace View</span></div>
          ${check('Motion clips', s.saveMotion ? '2 s pre-roll + 2 s quiet' : '60-step GRD only', 'motion')}
          ${check('Photos', s.saveFrames ? '640 × 360 24-bit BMP' : 'Off', 'camera')}
          ${check('Sound clips', s.saveAudio ? '5 s 16 kHz WAV' : 'Sound level only', 'radioWaves')}
          ${check('Optional Port A', s.source === 'off' ? 'Empty (not needed)' : portName(s), 'port')}
          <div class="space-check"><strong>${estimate} MB</strong><span>${s.duration ? 'Estimate for' : '8 h with'} 100 findings</span></div>
        </aside>
      </div>
      <footer class="capture-buttons">${action('cancelOptions', 'Cancel', 'close') + action('demo', 'Night demo · 8 h', 'sweep') + action('applyOptions', 'Apply', 'tick', 'primary')}</footer>`;
  }

  function limits(s) {
    const items = [
      ['sound', 'Sound', 'Above background noise', 'dB', 'radioWaves', 1],
      ['vibration', 'Vibration', 'Tablet movement', 'mg', 'vibration', 5],
      ['motion', 'Motion', 'Change in the picture', '%', 'camera', 1],
      ['radio', 'Radio', 'Wi-Fi or Bluetooth change', 'dB', 'rf', 1],
      ['interval', 'Wait time', 'Between findings', 's', 'clock', 4],
    ];
    return `${header('Alert limits', 'pke', 'For fewer alerts, tap +', action('cancelLimits', 'Cancel', 'close'))}
      <div class="limits-list">
        ${items.map(([key, label, hint, unit, sym, step]) => {
          const val = s.draftLimits[key];
          const lo = Ghost.minLimits[key], hi = Ghost.maxLimits[key];
          return `<div class="limit-row">
            <div class="limit-copy">${icon(sym)}<div><strong>${label}</strong><small>${hint}</small></div></div>
            <div class="limit-controls">
              ${action('adjustLimit:' + key + ':-' + step, '−', '', 'limit-step', null, val <= lo)}
              <b class="limit-value">${val} <small>${unit}</small></b>
              ${action('adjustLimit:' + key + ':' + step, '+', '', 'limit-step', null, val >= hi)}
            </div>
          </div>`;
        }).join('')}
      </div>
      <footer class="capture-buttons">${action('cancelLimits', 'Cancel', 'close') + action('defaultLimits', 'Defaults', 'reset') + action('applyLimits', 'Apply', 'tick', 'primary')}</footer>`;
  }

  function live(s) {
    const r = s.run;
    const group = s.records.slice(0, r.part || 1);
    const n = group.reduce((total, part) => total + part.events.length, 0);
    const recent = group.find(part => part.events.length);
    if (s.asleep) return `<button class="dim-screen" data-act="wake">
      <span>${icon('rec')}${r.temporary ? 'Sensor test' : 'Capture'}</span><b>${span(Ghost.elapsed(r))}</b><span>Tap to wake</span>
    </button>${action('help', 'Help', 'help', 'help-key dim-help')}`;
    if (r.camera) return `${header('Capturing', 'rec', 'Local camera', action('sleep', 'Dim screen', 'moon'))}
      <div class="frame-body camera-active">
        <div class="frame-grid">${plot('log-live', 768, 432, 'Local camera with motion trails')}</div>
        <div class="live-summary">
          <div class="section-title">Local camera<span>${field('liveStatus')}</span></div>
          <strong>${span(Ghost.elapsed(r))}</strong>
          ${recordingTime(r)}
          <span class="live-time">${r.duration ? span(r.duration - Ghost.elapsed(r)) + ' left' : 'Until I stop'}</span>
          ${check('Changed area', field('localArea'), 'motion')}
          ${check('Brightness', field('localLight'), 'sun')}
          ${check('Trigger', r.threshold + '%', 'mark')}
          ${check('Findings', two(n), 'folder')}
          <p>${s.saveMotion ? 'Color images stay in memory.' : 'Capture keeps grids only.'} ${s.storage ? 'Keep this tab visible.' : 'Export before you leave.'}</p>
        </div>
      </div>
      <footer class="capture-buttons">
        ${action('markMoment', 'Mark time', 'mark') + action('finish', 'Stop and review', 'stop', 'primary')}
      </footer>`;
    return `${header(r.temporary ? 'Sensor test' : 'Capturing', 'rec', r.temporary ? 'Memory only · No files' : 'Simulation', action('sleep', 'Dim screen', 'moon'))}
      <div class="capture-live">
        <div class="live-detail">
          <div class="elapsed">
            <div class="section-title">${r.duration ? 'Time left' : 'Time running'}<span>${r.duration ? span(r.duration - Ghost.elapsed(r)) + ' left' : 'Until I stop'}</span></div>
            <strong>${span(r.duration ? Math.max(0, r.duration - Ghost.elapsed(r)) : Ghost.elapsed(r))}</strong>
            ${recordingTime(r)}
            <div class="live-time"><span>Start ${stamp(r, r.elapsed - Ghost.elapsed(r), 'short')}</span>
              <span>${r.duration ? 'End ' + stamp(r, r.elapsed + r.duration - Ghost.elapsed(r), 'short') : 'Log ' + two(r.part)}</span></div>
          </div>
          <div class="live-summary">
            ${check('Findings', two(n), 'mark')}
            ${check('Latest', recent ? stamp(recent, recent.events.at(-1).at) : 'None', 'clock')}
            ${check('Speaker', 'Off', 'muted')}
            ${check('Storage', r.temporary ? 'Memory only (no files)' : storage(s), 'card')}
          </div>
        </div>
        <div class="live-readings">
          <div class="section-title">Sensor activity<span>${s.source === 'off' ? '' : portName(s) + ' · '}${field('power')} mW · ${field('temp')} °C</span></div>
          <div inert>${sensors(s)}</div>
        </div>
      </div>
      <footer class="capture-buttons live-controls">
        ${action('spike', 'Test spike', 'bolt') + action('forward', r.duration ? 'Skip to end' : 'Preview 8 h', 'sweep') + action('finish', r.temporary ? 'End test' : 'Stop and save', 'stop', 'primary')}
      </footer>`;
  }

  function rootFilesStrip(s) {
    const evp = s.sdRootEvp || [];
    const evid = s.sdRootEvid || [];
    if (!evp.length && !evid.length) return '';
    return `<div class="sd-root-files">
      <div class="section-title">Card root files<span>${evp.length} EVP WAV · ${evid.length} EVID BMP</span></div>
      <div class="sd-root-grid">
        ${evp.map((item, i) => action('playRootEvp:' + i, item.name, s.listen && s.activeRootEvp === i ? 'stop' : 'play', 'sd-chip', s.listen && s.activeRootEvp === i)).join('')}
        ${evid.map((item, i) => action('openRootEvid:' + i, item.name, 'camera', 'sd-chip')).join('')}
      </div>
    </div>`;
  }

  function importBanner(s, damagedOnly = false) {
    const damaged = s.sdDamagedSessions || [];
    const recovered = damagedOnly ? [] : (s.sdRecoveredSessions || []);
    if (!damaged.length && !recovered.length) return '';
    const isWarning = damaged.length > 0;
    const lines = [];
    if (damaged.length) {
      const ids = damaged.map(d => escapeHtml(d.session)).join(', ');
      const detail = damaged.map(d => `${escapeHtml(d.session)} (${escapeHtml(d.reason)})`).join(' · ');
      lines.push(`<strong>${damaged.length === 1 ? 'Damaged Tab5 session skipped' : 'Damaged Tab5 sessions skipped'}: ${ids}</strong><span>${detail}</span>`);
    }
    if (recovered.length) {
      const ids = recovered.map(r => escapeHtml(r.session)).join(', ');
      lines.push(`<strong>Recovered from LOG.BAK: ${ids}</strong><span>Loaded from backup because LOG.CSV was missing or damaged.</span>`);
    }
    return `<div class="sd-import-banner${isWarning ? ' is-warning' : ' is-recovery'}" role="${isWarning ? 'alert' : 'status'}">
      <div class="sd-import-copy">${lines.join('')}</div>
      ${action('dismissImportBanner', 'Dismiss', 'close', 'sd-banner-close')}
    </div>`;
  }

  function library(s) {
    const files = action('evidence', 'Tool files', 'folder');
    const banner = importBanner(s);
    return `${header('Review', 'folder', two(s.records.length) + ' sessions', files + home())}
      <div class="library${(s.sdRootEvp?.length || s.sdRootEvid?.length) ? ' with-root-files' : ''}${banner ? ' with-banner' : ''}">
        <div class="section-title">Captures<span>${storage(s)}</span></div>
        ${banner}
        <div class="session-items">
          ${s.records.length ? s.records.map((r, i) => `<button class="session-item" data-act="review" data-value="${i}">
            ${icon(r.tab5 ? 'card' : r.demo ? 'sweep' : 'clock')}
            <span>${stamp(r, 0, 'full')}${r.recoveredFromBackup || r.recovery ? ' <em class="recovery-badge">Recovered from LOG.BAK</em>' : ''}<small>${r.clockUnavailable ? 'Clock unavailable' : `${stamp(r, 0)} – ${stamp(r, r.elapsed)}${crossesDay(r) ? ' +1d' : ''}`}</small></span>
            <span>${span(r.elapsed)}<small>${test(s, r)} · ${r.part > 1 ? 'Part ' + r.part : status(r)}</small></span>
            <span>${r.events.length} <small>Findings</small></span>${icon('right')}
          </button>`).join('') : intro('No captures yet', 'Open a Tab5 microSD folder, start a capture, or try the night demo.')}
        </div>
        ${rootFilesStrip(s)}
      </div>
      <footer class="capture-buttons">
        ${action('importFolder', 'Open Tab5 SD folder', 'card', 'primary') + action('import', 'Open log', 'folder') + action('demo', 'Night demo', 'moon') + action('home', 'Home', 'home')}
      </footer>`;
  }

  function rootImage(s) {
    const item = s.activeRootEvid;
    return `${header('Card snapshot', 'camera', item ? item.name : 'EVID BMP', action('closeRootEvid', 'Sessions', 'left'))}
      <div class="frame-body">
        <div class="frame-grid">${plot('log-root-image', 640, 360, item ? item.name : 'Evidence BMP snapshot')}</div>
        <aside class="frame-info">
          <div class="section-title">${item ? item.name : 'EVID.BMP'}<span>microSD root</span></div>
          ${check('File type', '24-bit BMP', 'camera')}
          ${check('Image size', item?.bmpImage ? item.bmpImage.width + ' × ' + item.bmpImage.height : '640 × 360', 'grid')}
          <p>Saved directly at the root of the Tab5 microSD card by Trap Cam, Music Box, or an optional Port A Doorway Tripwire.</p>
        </aside>
      </div>
      <footer class="capture-buttons">
        ${action('closeRootEvid', 'Back to Review', 'left', 'primary')}
      </footer>`;
  }

  function timeline(s, list, event) {
    const r = s.run;
    return `<div class="timeline">
      <div class="timeline-labels">
        ${[0, .25, .5, .75, 1].map(v => `<span>${stamp(r, Math.floor(r.elapsed * v), r.elapsed < 240 ? 'time' : 'short')}</span>`).join('')}
      </div>
      <div class="track">
        ${plot('log-overview', 1200, 61, 'Peak PKE levels and gaps for the whole session')}
        ${list.map((e, i) => `<button data-act="event" data-value="${i}" aria-pressed="${event === e}" aria-label="${stamp(r, e.at)}, ${sourceNames(e, r)}"
          class="pin" style="left:clamp(22px,${fraction(r, e.at) * 100}%,calc(100% - 22px))"><i></i></button>`).join('')}
      </div>
    </div>`;
  }

  function info(r, e) {
    if (e.test) return 'Test spike';
    if (e.note === 'mark') return 'Marked by hand';
    if (r.camera) return 'Motion reached ' + e.peak + '%';
    if (e.note === 'bump') return 'Possible tablet bump';
    if (e.note === 'light') return 'Light changed across the frame';
    const count = (e.tab5Labels || e.sources).length;
    return count === 1 ? 'One sensor changed' : count + ' sensors changed together';
  }

  function mediaSummary(e) {
    const media = [];
    if (e.clip) media.push('Sound clip');
    if (hasImage(e)) media.push(e.bmpFile || e.bmpImage ? 'Photo' : 'Image');
    if (hasReplay(e)) media.push(hasColorClip(e) ? 'Color replay' : media.length ? 'Replay' : 'Motion grid');
    return media.join(' · ') || 'Readings only';
  }

  function media(s, e) {
    const r = s.run;
    if ((r.camera || (r.tab5 && !e.clip)) && hasReplay(e)) return `<button class="replay-card" data-act="frame">
      ${plot('log-motion', 336, 189, 'Motion replay for the selected finding')}
      <span>${icon('play')}${hasColorClip(e) ? 'Color motion replay' : 'Motion replay'}</span>
    </button>`;
    if (e.clip) {
      const baseSec = e.pcm ? e.pcm.duration : 5;
      const activeSec = (s.listen && s.listenMode === '0.5x') ? baseSec * 2 : baseSec;
      const totalSec = activeSec.toFixed(1).replace(/\.0$/, '');
      const label = e.pcm || e.wavFile ? 'WAV spectrogram' : 'Simulated sound';
      const modeTag = s.listen
        ? (s.listenMode === 'reverse' ? ' · Reverse' : ' · ' + s.listenMode)
        : (s.soundMenu ? ' · Speed' : '');
      const controls = s.soundMenu
        ? `<div class="sound-modes" role="group" aria-label="Playback speed">${[
            ['1x', '1x', 'Stop 1x'],
            ['0.5x', '0.5x', 'Stop 0.5x'],
            ['reverse', 'Reverse', 'Stop Rev'],
          ].map(([id, idleText, stopText]) => {
            const playingThis = s.listen && s.listenMode === id;
            return `<button class="pad${playingThis ? ' primary' : ''}" data-act="listenMode" data-value="${id}" aria-pressed="${playingThis}">${playingThis ? stopText : idleText}</button>`;
          }).join('')}</div>`
        : action('listen', 'Play sound', 'play', 'primary', false);
      return `<div class="event-media">
        <div class="sound-summary">${label}${modeTag}<span data-play-time>0.0 / ${totalSec} s</span></div>
        <div class="sound-graph">${plot('log-audio', 600, 160, 'Sound spectrum and waveform over time')}</div>
        ${controls}
      </div>`;
    }
    const tip = r.camera ? 'This finding has motion and brightness readings only. The camera does not record sound.' :
      r.tab5 ? 'No WAV clip was saved for this second on the microSD card.' :
      !r.audio ? 'Capture saved no clip. Next time, open Options and turn on <b>Save sound clips</b>.' :
      r.events.indexOf(e) >= 100 ? 'Capture saves clips for the first 100 findings in each log.' :
      'The log has no sound clip for this finding.';
    return `<div class="event-media level-only">
      <strong>${icon('muted')}${r.camera ? 'No audio in this log' : 'Sound level only'}</strong>
      <p>${tip}</p>
    </div>`;
  }

  function temperatures(run, at) {
    if (!run.tab5Rows) return null;
    const samples = Array.from({length: 17}, (_, i) => {
      const row = run.tab5Rows[at + i - 8];
      return (row?.available & 64) && Number.isFinite(row.spotC) ? row.spotC : null;
    });
    const valid = samples.filter(Number.isFinite);
    if (!valid.length) return null;
    const low = Math.min(...valid), high = Math.max(...valid);
    const pad = Math.max(0, (1 - (high - low)) / 2);
    return {samples, low, high, min: low - pad, max: high + pad};
  }

  function details(s, list, e) {
    const r = s.run;
    const results = list.map((item, i) => `<button class="finding" data-act="event" data-value="${i}" aria-pressed="${e === item}">
      ${icon(item.saved ? 'star' : channels.find(c => item.sources.includes(c.id))?.icon || 'port')}
      <time>${stamp(r, item.at)}</time><span>${sourceNames(item, r)}<small>${mediaSummary(item)}</small></span>${icon('right')}
    </button>`).join('');
    const values = r.rows[e.at];
    const temp = temperatures(r, e.at);
    const realPhoto = Boolean(r.tab5 || e.bmpFile || e.bmpImage);
    return `<div class="result-columns">
      <div class="findings-list" aria-label="Findings in time order">${results}</div>
      <section class="event-panel">
        <div class="event-title"><time>${stamp(r, e.at, 'date')} · ${stamp(r, e.at)}</time>
          <span>${info(r, e)}</span>${action('bookmark', e.saved ? 'Starred' : 'Star', 'star', '', e.saved)}</div>
        <div class="event-data">
          <div class="event-lines${temp ? ' with-temperature' : ''}">
            ${temp ? `<div class="event-channel" title="U028 from 8 seconds before to 8 seconds after the finding. Low ${temp.low.toFixed(1)} °C. High ${temp.high.toFixed(1)} °C.">
              <span>U028</span><b>${temp.samples[8]?.toFixed(1) ?? '–'}<small>°C</small></b>
              ${plot('log-temperature', 330, 39, 'U028 temperature from 8 seconds before to 8 seconds after the finding')}</div>` : ''}
            ${r.camera ? `<div class="event-channel"><span>Motion</span><b>${values[0]}%</b>${plot('log-0', 330, 39, 'Changed area')}</div>
              <div class="event-channel"><span>Light</span><b>${values[1]}%</b>${plot('log-1', 330, 39, 'Brightness level')}</div>
              <div class="event-channel"><span>Trigger</span><b>${r.threshold}%</b></div>
              <div class="event-channel"><span>Audio</span><b>Off</b></div>` :
            channels.map((c, i) => `<div class="event-channel" style="--cc:${c.color}">
              <span>${c.name}</span><b>${values[i + 1]}<small>${c.unit}</small></b>
              ${plot('log-' + i, 330, 39, c.name + ' level around the finding')}</div>`).join('')}
          </div>
          ${media(s, e)}
        </div>
        <div class="event-actions">
          ${hasImage(e) ? action('image', realPhoto ? 'View photo' : 'View image', 'camera') : ''}
          ${!r.camera && hasReplay(e) ? action('frame', 'Motion replay', 'motion') : ''}
          ${action('detail', 'All readings', 'trend')}
          ${action('event:' + (s.cursor - 1), 'Prev', 'left', '', null, s.cursor === 0)}${action('event:' + (s.cursor + 1), 'Next', 'right', '', null, s.cursor === list.length - 1)}
        </div>
      </section>
    </div>`;
  }

  function results(s) {
    const r = s.run;
    const list = matching(s);
    const event = list[s.cursor];
    const hasPortEvents = r.port !== 'none' || r.events.some(e => e.sources.includes('port'));
    const tabs = [['all', 'All · ' + r.events.length], ...(r.camera ? [] : [...channels.map(c => [c.id, c.name]), ['linked', '2+ sensors']]),
      ...(hasPortEvents ? [['port', 'Port A']] : []), ['saved', 'Starred']];
    const gaps = r.rows.includes(null);
    const recoveredTag = r.recoveredFromBackup || r.recovery ? ' <em class="recovery-badge">Recovered from LOG.BAK</em>' : '';
    const damagedBanner = importBanner(s, true);
    return `${header('Findings', 'mark', range(r) + recoveredTag, action('sessions', 'Sessions', 'folder') + home())}
      <div class="review-results${damagedBanner ? ' has-import-banner' : ''}">
        ${damagedBanner}
        <div class="filter-bar${r.camera ? ' camera-tabs' : ''}">${r.camera ? '<span>Local camera</span>' : ''}${tabs.map(([key, label]) => action('channel:' + key, label, key === 'saved' ? 'star' : '', '', s.channel === key)).join('')}</div>
        ${timeline(s, list, event)}
        ${event ? details(s, list, event) : `<div class="empty-result">${intro(r.events.length ? 'No matching findings' : 'No findings',
          r.events.length ? 'Select All to see the complete list.' : 'No sensor reached its trigger level.')}
          ${r.events.length ? action('channel:all', 'Show all', 'grid') : r.elapsed ? action('time:0', 'All readings', 'trend') : action('setup', 'Options', 'grid')}</div>`}
      </div>
      <footer class="review-foot"><span>${r.tab5 ? 'Tab5 microSD' : r.temporary ? 'Sensor test' : r.camera ? 'Local camera' : 'Simulated readings'} · ${s.unsaved.has(r.id) && !r.tab5 ? 'Memory only' : status(r)}${r.recoveredFromBackup || r.recovery ? ' · Recovered from LOG.BAK' : ''} · ${span(r.elapsed)}${gaps ? ' · Gaps' : ''}${r.part > 1 ? ' · Part ' + r.part : ''}</span>
        ${action('remove', 'Delete', 'trash') + action('download', 'Export', 'download', 'primary')}</footer>`;
  }

  function readings(s) {
    const r = s.run;
    const t = s.second;
    if (r.tab5 && r.tab5Rows) {
      const f = r.tab5Rows[t];
      const avail = f?.available || 0;
      const cells = [
        ['Peak score', avail ? f.peak : '–', '/ 100'],
        ['Sound', (avail & 1) ? f.db.toFixed(1) : '–', 'dB'],
        ['Vibration', (avail & 2) ? f.mg : '–', 'mg'],
        ['Motion', (avail & 4) ? f.motion : '–', '%'],
        ['Brightness', (avail & 4) ? f.light : '–', '%'],
        ['Wi-Fi change', (avail & 8) ? f.wifiDelta : '–', 'dB'],
        ['Networks', (avail & 8) ? f.wifiCount : '–', 'Wi-Fi'],
        ['BLE change', (avail & 16) ? f.bleDelta : '–', 'dB'],
        ['BLE devices', (avail & 16) ? f.bleCount : '–', 'BLE'],
        ['Elapsed', span(t), ''],
      ];
      if (avail & 32) cells.push(['Optional thermal', f.coolC.toFixed(1) + ' – ' + f.warmC.toFixed(1), '°C']);
      if (avail & 64) cells.push(['Optional spot IR', f.spotC.toFixed(1), '°C']);
      if (avail & 128) cells.push(['Optional tripwire', f.distanceMm, 'mm']);
      if (avail & 256) cells.push(['Optional EMF', f.emfMg, 'mG']);
      const extra = f?.measurements;
      if (extra) {
        const fields = [
          ['Ambient', '°C', 10], ['Humidity', '%', 10], ['IMU temperature', '°C', 10],
          ['Voltage', 'mV'], ['Current', 'mA'], ['Power', 'mW'], ['Battery', '%'], ['Charging'],
          ...['X', 'Y', 'Z'].map(axis => ['Acceleration ' + axis, 'mg']),
          ...['X', 'Y', 'Z'].map(axis => ['Gyroscope ' + axis, '°/s', 10]),
          ...['Pitch', 'Roll', 'Yaw'].map(angle => [angle, '°', 10]),
          ...['X', 'Y', 'Z'].map(axis => ['Magnetic field ' + axis, 'µT', 10]),
          ['Strongest Wi-Fi', 'dBm'], ['Strongest BLE', 'dBm'], ['Mic balance', '%'],
          ['Sound rise', 'dB', 10], ['Peak frequency', 'Hz'], ['Audio before finding', 'ms'],
        ];
        fields.forEach(([label, unit, scale], i) => {
          const value = extra[i];
          if (value == null) return;
          cells.push([label, i === 7 ? (value ? 'Yes' : 'No') : scale ? (value / scale).toFixed(1) : value, unit]);
        });
      }
      return `${header('All readings', 'trend', test(s, r), back())}
        <div class="time-review">
          <div class="reading-date">${stamp(r, t, 'date')} · ${stamp(r, t)}</div>
          <div class="reading-grid">${cells.map(([label, val, unit]) =>
            `<div><span>${label}</span><b>${val}${unit ? ` <small>${unit}</small>` : ''}</b></div>`).join('')}</div>
          <p>${avail || extra?.some(v => v != null) ? 'A dash means that sensor had no reading during this second.' : 'The log has no readings for this second.'}</p>
        </div>
        <footer class="capture-buttons">
          ${[-60, -1, 1, 60].map(n => action('time:' + (t + n), (n > 0 ? '+' : '−') + Math.abs(n) + ' s', n < 0 ? 'left' : 'right', '', null, n < 0 ? t === 0 : t >= r.elapsed - 1)).join('')}
        </footer>`;
    }
    const current = r.rows[t];
    const columns = r.camera ? [['Motion', '%'], ['Brightness', '%']] : [
      ['PKE', '/ 100'], ...channels.map(c => [c.name, c.unit]), ['Chip temp', '°C'], ['Power', 'mW'], ['Wi-Fi', 'networks'], ['BLE', 'devices'],
      ...(r.port === 'none' ? [] : [ports[r.port]]),
    ];
    return `${header('All readings', 'trend', test(s, r), back())}
      <div class="time-review">
        <div class="reading-date">${stamp(r, t, 'date')} · ${stamp(r, t)}</div>
        <div class="reading-grid${r.camera ? ' camera-readings' : ''}">${columns.map(([label, unit], i) =>
          `<div><span>${label}</span><b>${current ? current[i] : '–'} <small>${unit}</small></b></div>`).join('')}</div>
        <p>${current ? r.camera ? 'Motion shows the area that changed. Light changes can affect the result.' : 'Sound and radio levels are relative. The temperature sensor measures the chip.' : 'The log has no readings for this second.'}</p>
      </div>
      <footer class="capture-buttons">
        ${[-60, -1, 1, 60].map(n => action('time:' + (t + n), (n > 0 ? '+' : '−') + Math.abs(n) + ' s', n < 0 ? 'left' : 'right', '', null, n < 0 ? t === 0 : t >= r.elapsed - 1)).join('')}
      </footer>`;
  }

  function image(s) {
    const r = s.run, e = matching(s)[s.cursor];
    const realPhoto = Boolean(r.tab5 || e.bmpFile || e.bmpImage);
    return `${header(realPhoto ? 'Photo' : 'Saved image', 'camera', realPhoto ? 'Tab5 microSD' : 'Simulation', back())}
      <div class="frame-body">
        <div class="frame-grid">${plot('log-image', 640, 360, realPhoto ? '24-bit BMP photo at trigger time' : 'Simulated grayscale image at the trigger time')}</div>
        <aside class="frame-info">
          <div class="section-title">${stamp(r, e.at)}<span>${realPhoto ? '24-bit color BMP' : 'Simulated image'}</span></div>
          ${check('File type', '24-bit BMP', 'camera')}
          ${check('Image size', e.bmpImage ? e.bmpImage.width + ' × ' + e.bmpImage.height : '640 × 360', 'grid')}
          ${realPhoto ? check('Card path', tab5MediaPath(r, e.at, 'BMP'), 'folder') : ''}
          <p>${realPhoto
            ? (e.bmpLoading ? 'Loading the 24-bit photo from the microSD folder...' : 'Captured by the Tab5 camera at the moment of the finding.')
            : 'This image shows the test grid at the trigger time. Bright cells show changes. The browser took no photo.'}</p>
          <p>Export includes this 24-bit BMP in the frames folder.</p>
        </aside>
      </div>
      <footer class="capture-buttons">
        ${action('detail', 'All readings', 'trend') + (hasReplay(e) ? action('frame', 'Motion replay', 'motion', 'primary') : back())}
      </footer>`;
  }

  const phase = ms => (ms > 0 ? '+' : '') + (ms / 1000).toFixed(2) + ' s';
  function frame(s) {
    const r = s.run, e = matching(s)[s.cursor];
    const color = hasColorClip(e);
    const frames = Ghost.replayFrames(e);
    const first = frames[0]?.ms || 0;
    const last = frames.at(-1)?.ms || 0;
    const modes = [['trails', 'Trails'], ['camera', 'Camera'], ['grid', 'Grid']];
    const resumeLabel = s.replay ? 'Pause' : (s.frameIndex > 0 && s.frameIndex < frames.length - 1 ? 'Resume' : 'Replay');
    return `${header('Motion replay', 'motion', stamp(r, e.at, 'date') + ' · ' + stamp(r, e.at), back())}
      <div class="frame-body">
        <div class="frame-grid">${plot('log-motion', 768, 432, color ? 'Color camera motion replay' : 'Motion grid replay')}
          ${frames.length > 1 ? `<div class="replay-seek"><span>${phase(first)}</span>
            <input type="range" data-replay-seek aria-label="Replay frame" min="0" max="${frames.length - 1}" value="${s.frameIndex}">
            <span>${phase(last)}</span></div>` : ''}
        </div>
        <aside class="frame-info">
          <div class="section-title">${stamp(r, e.at)}<span>${test(s, r)}</span></div>
          ${color ? `<div class="replay-modes">${modes.map(([key, label]) => action('replayView:' + key, label, '', '', s.replayView === key)).join('')}</div>` : ''}
          ${check('Time', '<span data-phase></span>', 'clock')}
          ${check('Motion', '<span data-area></span>', 'motion')}
          ${check('Brightness', '<span data-light></span>', 'sun')}
          ${color ? `<p data-gap-status>${e.gtc2 ? 'Streaming GTC2 color motion clip from microSD.' : 'Drag the time bar to check a frame.'}</p>` :
            `<p>${info(r, e)}. Bright cells show changes. The grid cannot identify the cause.</p>
            <p>${r.tab5 ? 'Playing 60-step 15 fps .GRD motion trail.' : r.camera ? 'Only the motion grid is available.' : e.frame ? 'Export includes the 24-bit BMP image and 60-step GRD.' : 'This simulation uses grids only.'}</p>`}
        </aside>
      </div>
      <footer class="capture-buttons frame-controls">
        ${action('position:2', 'Before', '', '', null, first >= 0) + action('position:7', 'At trigger', '', '', null, !frames.some(f => !f.ms)) +
          action('position:12', 'After', '', '', null, last <= 0) + action('freeze', resumeLabel, s.replay ? 'pause' : 'play', 'primary', null, frames.length < 2)}
      </footer>`;
  }

  function remove(s) {
    const r = s.run;
    const list = matching(s);
    const event = list[s.cursor];
    if (s.deleteTarget === 'finding' && event) {
      return `${header('Delete finding', 'trash', stamp(r, event.at, 'date') + ' · ' + stamp(r, event.at), action('cancelDelete', 'Back', 'left'))}
        <div class="empty-result">
          ${intro('Delete this finding?', `${stamp(r, event.at)} · ${sourceNames(event, r)}. All sensor readings and other findings stay. You cannot undo this change.`)}
        </div>
        <footer class="capture-buttons">${action('cancelDelete', 'Cancel', 'left', 'primary') + action('confirmFinding', 'Delete finding', 'trash')}</footer>`;
    }
    if (s.deleteTarget === 'hunt') {
      return `${header('Delete hunt', 'trash', range(r), action('cancelDelete', 'Back', 'left'))}
        <div class="empty-result">
          ${intro('Delete this hunt?', `This deletes the hunt log and all ${r.events.length} ${r.events.length === 1 ? 'finding' : 'findings'} from the browser. You cannot undo this change.`)}
        </div>
        <footer class="capture-buttons">${action('cancelDelete', 'Cancel', 'left', 'primary') + action('confirm', 'Delete hunt', 'trash')}</footer>`;
    }
    return `${header('Choose what to delete', 'trash', range(r), back())}
      <div class="delete-choices">
        ${event ? `<div class="delete-row">
          <div><strong>${stamp(r, event.at)} · ${sourceNames(event, r)}</strong><small>Removes this finding only. All other findings and sensor readings stay.</small></div>
          ${action('askDelete:finding', 'Delete finding', 'trash')}
        </div>` : ''}
        <div class="delete-row">
          <div><strong>Entire hunt · ${r.events.length} ${r.events.length === 1 ? 'finding' : 'findings'}</strong><small>Deletes this session and its findings from the browser list.</small></div>
          ${action('askDelete:hunt', 'Delete hunt', 'trash')}
        </div>
      </div>
      <footer class="capture-buttons">${action('return', 'Cancel', 'left', 'primary')}</footer>`;
  }

  const pages = { timer, setup, limits, live, list: library, rootImage, results, detail: readings, frame, image, remove };
  function captureScreen(s) {
    return `<div class="session-page page-${s.captureView}">${pages[s.captureView](s)}</div>`;
  }

  function paintBmpImage(ctx, w, h, bmpImage) {
    const src = document.createElement ? document.createElement('canvas') : null;
    if (src && bmpImage.width && bmpImage.height) {
      src.width = bmpImage.width;
      src.height = bmpImage.height;
      const sctx = src.getContext('2d');
      const imgData = sctx.createImageData(bmpImage.width, bmpImage.height);
      imgData.data.set(bmpImage.rgba);
      sctx.putImageData(imgData, 0, 0);
      ctx.drawImage(src, 0, 0, w, h);
      return;
    }
    const frameData = ctx.createImageData(w, h);
    frameData.data.set(bmpImage.rgba.subarray(0, frameData.data.length));
    ctx.putImageData(frameData, 0, 0);
  }

  // Use one 128-sample Hann window at the center of each display column.
  function drawSpectrum(ctx, w, h, pcm, lead) {
    const { samples, rate = 16000 } = pcm;
    const phase = i => 2 * Math.PI * i / 128;
    const cos = Float32Array.from({ length: 128 }, (_, i) => Math.cos(phase(i)));
    const sin = Float32Array.from(cos, (_, i) => Math.sin(phase(i)));
    const window = Float32Array.from(cos, (_, i) => 0.5 - 0.5 * Math.cos(phase(i) * 128 / 127));
    const frame = new Float32Array(128);
    const colors = Array.from({ length: 81 }, (_, i) =>
      'hsl(' + (235 - i * 2.7) + ',92%,' + (6 + i * 0.8) + '%)');
    const dy = h / 64;
    for (let x = 0; x < w; x++) {
      const start = Math.floor((x + 0.5) * samples.length / w) - 64;
      for (let i = 0; i < 128; i++) frame[i] = (samples[start + i] || 0) * window[i];
      for (let k = 1; k <= 64; k++) {
        let re = 0, im = 0;
        for (let i = 0; i < 128; i++) {
          const j = (i * k) & 127;
          re += frame[i] * cos[j];
          im -= frame[i] * sin[j];
        }
        const db = 10 * Math.log10((re * re + im * im) / 1024);
        ctx.fillStyle = colors[Math.max(0, Math.min(80, Math.round(db + 80)))];
        ctx.fillRect(x, Math.floor((64 - k) * dy), 1, Math.ceil(dy));
      }
    }
    ctx.fillStyle = '#ffffff';
    ctx.font = '12px monospace';
    ctx.fillText(rate / 2000 + ' kHz', 4, 13);
    ctx.fillText('0 Hz', 4, h - 3);
    if (lead != null && lead >= 0) {
      const x = Math.min(w - 1, Math.round(w * lead * rate / (1000 * samples.length)));
      ctx.fillRect(x, 0, 1, h);
      ctx.fillText('Finding', Math.min(w - 56, x + 4), h - 3);
    }
  }

  function drawCapture(canvas, s, { accent, ink, time }) {
    const type = canvas.dataset.plot.slice(4);
    if (type === 'live') {
      if (s.liveReading) Ghost.motion.draw(canvas, s.liveReading, 'live');
      return;
    }
    if (type === 'audio') {
      const graph = canvas.parentElement;
      if (s.listen) {
        const totalMs = s.audioDuration || 5000;
        const pct = Math.min(100, s.audioTime * 100 / totalMs);
        graph.style.setProperty('--played', (s.listenMode === 'reverse' ? 100 - pct : pct) + '%');
        const clock = canvas.closest('.event-media')?.querySelector('[data-play-time]');
        if (clock) {
          const text = (s.audioTime / 1000).toFixed(1) + ' / ' + (totalMs / 1000).toFixed(1).replace(/\.0$/, '') + ' s';
          if (clock.textContent !== text) clock.textContent = text;
        }
      } else {
        graph.style.setProperty('--played', '0%');
      }
    }
    if (type === 'root-image') {
      const item = s.activeRootEvid;
      const readyKey = item?.bmpImage ? 'ready' : 'loading';
      if (canvas.dataset.drawn === readyKey) return;
      canvas.dataset.drawn = readyKey;
      const ctx = canvas.getContext('2d');
      const { width: w, height: h } = canvas;
      if (item?.bmpImage) {
        paintBmpImage(ctx, w, h, item.bmpImage);
      } else {
        ctx.fillStyle = '#07111d';
        ctx.fillRect(0, 0, w, h);
        ctx.fillStyle = ink;
        ctx.font = '500 24px Plex, monospace';
        ctx.textAlign = 'center';
        ctx.fillText('Loading BMP from microSD...', w / 2, h / 2);
      }
      return;
    }
    if (type !== 'motion' && type !== 'image' && type !== 'audio' && canvas.dataset.drawn) return;
    const ctx = canvas.getContext('2d');
    const { width: w, height: h } = canvas;
    const run = s.run;
    if (!run) return;
    const rows = run.rows;
    const selected = matching(s)[s.cursor];
    if (type === 'motion') {
      if (!hasReplay(selected)) return;
      const frames = Ghost.replayFrames(selected);
      const page = canvas.closest('.session-page');
      if (!frames.length) {
        if (canvas.dataset.drawn) return;
        canvas.dataset.drawn = 'empty';
        ctx.fillStyle = ink;
        ctx.font = '500 ' + (w > 400 ? 28 : 18) + 'px Plex, monospace';
        ctx.textAlign = 'center';
        ctx.fillText('No reading', w / 2, h / 2);
        if (page) for (const el of page.querySelectorAll('[data-area],[data-light],[data-phase]')) el.textContent = '–';
        return;
      }
      const replay = s.captureView === 'frame';
      const first = frames[0].ms;
      const stepMs = (frames[0].image || frames[0].streamed || frames.length === 60) ? 1000 / (selected.gtc2?.fps || 15) : 250;
      const duration = frames.at(-1).ms - first + stepMs;
      const play = replay ? s.replay : !matchMedia('(prefers-reduced-motion: reduce)').matches;
      const ms = play ? first + (replay ? s.replayMs : time * 1000) % duration : 0;
      const index = replay && !play ? Math.min(s.frameIndex, frames.length - 1) : Ghost.replayIndex(frames, ms);
      const curFrame = frames[index];
      if (selected.gtc2) {
        if (!curFrame.hydrated) {
          if (!selected.gtc2Loading) {
            selected.gtc2Loading = true;
            selected.gtc2.readStep(index).finally(() => {
              selected.gtc2Loading = false;
              delete canvas.dataset.drawn;
            });
          }
          if (!canvas.dataset.drawn) {
            ctx.fillStyle = '#07111d';
            ctx.fillRect(0, 0, w, h);
          }
          return;
        }
        // Trigger background read-ahead for the next second during smooth playback.
        const nextIdx = index + selected.gtc2.fps;
        if (play && nextIdx < frames.length && !frames[nextIdx].hydrated && !selected.gtc2Prefetch) {
          selected.gtc2Prefetch = true;
          selected.gtc2.readStep(nextIdx).finally(() => { selected.gtc2Prefetch = false; });
        }
      }
      const drawKey = index + ':' + (curFrame.image ? 'img' : 'grid') + ':' + (replay ? s.replayView : 'trails');
      if (canvas.dataset.drawn === drawKey) return;
      canvas.dataset.drawn = drawKey;
      const mode = replay ? s.replayView : 'trails';
      const imagePixels = mode === 'grid' ? null : curFrame.image;
      Ghost.motion.draw(canvas, curFrame.reading, imagePixels && mode === 'camera' ? 'raw' : s.night ? 'red' : 'trail', imagePixels);
      if (replay && page) {
        s.frameIndex = index;
        const areaEl = page.querySelector('[data-area]');
        const lightEl = page.querySelector('[data-light]');
        const phaseEl = page.querySelector('[data-phase]');
        if (areaEl) areaEl.textContent = curFrame.reading.level + '%';
        if (lightEl) lightEl.textContent = curFrame.reading.light + '%';
        if (phaseEl) phaseEl.textContent = phase(curFrame.ms);
        const gapEl = page.querySelector('[data-gap-status]');
        if (gapEl && selected.gtc2) {
          gapEl.textContent = curFrame.heldFrom != null
            ? 'Gap. Showing the frame at ' + phase(Math.round((curFrame.heldFrom - selected.gtc2.trigger) * 1000 / (selected.gtc2?.fps || 15))) + '.'
            : 'Streaming GTC2 color motion clip from microSD.';
        }
        const slider = page.querySelector('[data-replay-seek]');
        if (slider) {
          slider.value = index;
          slider.setAttribute('aria-valuetext', phase(curFrame.ms));
        }
      }
      return;
    }
    if (type === 'audio') {
      const audioKey = selected?.pcm ? 'pcm' + selected.at : selected?.wavFile ? 'wav' : 'sim';
      if (canvas.dataset.drawn === audioKey) return;
      canvas.dataset.drawn = audioKey;
      ctx.clearRect(0, 0, w, h);
      ctx.fillStyle = accent;
      if (selected?.pcm?.samples?.length) {
        const samples = selected.pcm.samples;
        const graphHeight = Math.floor(h * 0.8);
        drawSpectrum(ctx, w, graphHeight, selected.pcm, run.tab5Rows?.[selected.at]?.measurements?.[25]);
        ctx.fillStyle = accent;
        for (let x = 0; x < w; x += 5) {
          const i0 = Math.floor(x / w * samples.length);
          const i1 = Math.max(i0 + 1, Math.floor((x + 5) / w * samples.length));
          let peak = 0;
          const stride = Math.max(1, Math.floor((i1 - i0) / 32));
          for (let i = i0; i < i1; i += stride) peak = Math.max(peak, Math.abs(samples[i]));
          const size = Math.max(3, Math.min(1, peak * 2.8) * (h - graphHeight));
          ctx.fillRect(x, (graphHeight + h - size) / 2, 3, size);
        }
        return;
      }
      if (selected?.wavFile) {
        ctx.fillText('Waiting for WAV audio', 8, h / 2);
        return;
      }
      // Use the same sample function as the speaker and WAV export.
      for (let x = 0; x < w; x += 5) {
        let peak = 0;
        for (let i = 0; i < 32; i++) peak = Math.max(peak, Math.abs(Ghost.clipSample((x + i * 5 / 32) * 5 / w, selected)));
        const size = Math.max(3, Math.min(1, peak * 2.8) * h);
        ctx.fillRect(x, (h - size) / 2, 3, size);
      }
      return;
    }
    if (type === 'image') {
      const imgKey = selected?.bmpImage ? 'bmp' : selected?.bmpLoading ? 'loading' : 'sim';
      if (canvas.dataset.drawn === imgKey) return;
      canvas.dataset.drawn = imgKey;
      if (selected?.bmpImage) {
        paintBmpImage(ctx, w, h, selected.bmpImage);
        return;
      }
      if (selected?.bmpLoading) {
        ctx.fillStyle = '#07111d';
        ctx.fillRect(0, 0, w, h);
        ctx.fillStyle = ink;
        ctx.font = '500 24px Plex, monospace';
        ctx.textAlign = 'center';
        ctx.fillText('Loading 24-bit photo...', w / 2, h / 2);
        return;
      }
      const frameData = ctx.createImageData(w, h);
      let i = 0;
      for (let y = 0; y < h; y++) {
        for (let x = 0; x < w; x++) {
          const pixel = Ghost.framePixel(x, y, selected);
          frameData.data[i++] = pixel;
          frameData.data[i++] = pixel;
          frameData.data[i++] = pixel;
          frameData.data[i++] = 255;
        }
      }
      ctx.putImageData(frameData, 0, 0);
      return;
    }
    canvas.dataset.drawn = 'true';
    if (type === 'overview') {
      for (let x = 0; x < w; x += 3) {
        const first = Math.floor(x / w * rows.length);
        const end = Math.ceil((x + 3) / w * rows.length);
        let peak = 0, gap = false;
        for (let i = first; i < end; i++) {
          if (rows[i]) peak = Math.max(peak, rows[i][0]);
          else gap = true;
        }
        ctx.fillStyle = gap ? '#ff986166' : accent + '77';
        if (rows.length) ctx.fillRect(x, h, 2, -(gap ? h : Math.max(3, h * peak / 100)));
      }
      return;
    }
    const i = Number(type);
    const temp = type === 'temperature' ? temperatures(run, selected.at) : null;
    const c = temp || channels[i];
    const color = s.night || temp ? accent : c.color;
    const index = selected.at;
    let path = false;
    ctx.beginPath();
    for (let dt = -8; dt <= 8; dt++) {
      const row = rows[index + dt];
      if (temp ? temp.samples[dt + 8] === null : !row) { path = false; continue; }
      const value = temp ? temp.samples[dt + 8] : row[i + 1];
      const v = run.camera ? row[i] / 100 : (value - c.min) / (c.max - c.min);
      const x = (dt + 8) * w / 16, y = (h - 4) * (1 - Math.max(0, Math.min(1, v))) + 2;
      if (temp && dt) { ctx.fillStyle = color; ctx.fillRect(x - 1, y - 1, 2, 2); }
      if (!dt) { ctx.fillStyle = color; ctx.fillRect(x - 3, y - 3, 6, 6); }
      if (path) ctx.lineTo(x, y); else ctx.moveTo(x, y);
      path = true;
    }
    ctx.lineWidth = 2.5;
    ctx.strokeStyle = color;
    ctx.stroke();
    ctx.fillStyle = ink + '88';
    ctx.fillRect(w / 2, 0, 1, h);
  }

  Object.assign(Ghost, { captureScreen, drawCapture, timerSwitch });
})();
