/* Donnie's PKE Meter & EVP Evidence Tablet - Shared Ghost Audio, Theme & Bezel Sync */
(function () {
  'use strict';

  const currentFile = location.pathname.split('/').pop() || 'home.html';

  // Apply persisted Night-Red / Phosphor-Green theme immediately to avoid flash
  let savedTheme = 'green';
  try {
    savedTheme = localStorage.getItem('tab5_ghost_theme') || 'green';
  } catch (e) {}
  if (savedTheme === 'red') {
    document.documentElement.setAttribute('data-theme', 'red');
  }

  // Persisted Orientation Lock state (Auto-Rotate vs Locked)
  function isOrientationLocked() {
    try {
      return (localStorage.getItem('tab5_orient_locked') || sessionStorage.getItem('tab5_orient_locked')) === 'true';
    } catch (e) {
      return false;
    }
  }

  function setOrientationLocked(locked, fromParent) {
    const val = locked ? 'true' : 'false';
    try {
      localStorage.setItem('tab5_orient_locked', val);
      sessionStorage.setItem('tab5_orient_locked', val);
    } catch (e) {}
    renderOrientLockButtons();
    if (!fromParent && window.parent !== window) {
      window.parent.postMessage({ type: 'tab5-orient-lock', locked: Boolean(locked), screen: currentFile }, '*');
      window.parent.postMessage({ type: 'tab5-screen', screen: currentFile, orientLocked: Boolean(locked) }, '*');
    }
  }

  // Emit parent iframe sync event required by mockup-site bezel
  if (window.parent !== window) {
    const lockedNow = isOrientationLocked();
    window.parent.postMessage({ type: 'tab5-screen', screen: currentFile, orientLocked: lockedNow }, '*');
    window.parent.postMessage({ type: 'tab5-orient-lock', locked: lockedNow, screen: currentFile }, '*');
  }

  window.addEventListener('message', function (e) {
    if (!e.data || typeof e.data !== 'object') return;
    if (e.data.type === 'tab5-set-orient-lock') {
      setOrientationLocked(Boolean(e.data.locked), true);
    }
  });

  const SPIRIT_WORDS = [
    'HELLO',
    'UPSTAIRS',
    'COLD SPOT',
    'FOOTSTEPS',
    'ATTIC',
    'BEHIND YOU',
    'LISTEN',
    'FRIENDLY GHOST',
    'CREAK',
    'FLASHLIGHT'
  ];

  function pad2(n) {
    return n < 10 ? '0' + n : String(n);
  }

  function formatTimestamp() {
    const now = new Date();
    return pad2(now.getHours()) + ':' + pad2(now.getMinutes()) + ':' + pad2(now.getSeconds());
  }

  function formatFileStamp() {
    const now = new Date();
    return (
      now.getFullYear() +
      pad2(now.getMonth() + 1) +
      pad2(now.getDate()) +
      '_' +
      pad2(now.getHours()) +
      pad2(now.getMinutes()) +
      pad2(now.getSeconds())
    );
  }

  function getEvidenceCount() {
    try {
      const v = parseInt(sessionStorage.getItem('tab5_evidence_count') || '4', 10);
      return isNaN(v) ? 4 : v;
    } catch (e) {
      return 4;
    }
  }

  function incrementEvidenceCount() {
    const next = getEvidenceCount() + 1;
    try {
      sessionStorage.setItem('tab5_evidence_count', String(next));
    } catch (e) {}
    document.querySelectorAll('[data-evidence-count]').forEach(function (el) {
      el.textContent = String(next);
    });
    return next;
  }

  function updateSystemTelemetry() {
    const clockStr = formatTimestamp();
    document.querySelectorAll('[data-rtc-clock]').forEach(function (el) {
      el.textContent = clockStr;
    });
    const evCount = getEvidenceCount();
    document.querySelectorAll('[data-evidence-count]').forEach(function (el) {
      el.textContent = String(evCount);
    });
  }

  // WebAudio Ghost-Hunting Sound Engine (Geiger, Spirit Sweep, Haunted Music Box, EVP Reverse/0.5x)
  let audioCtx = null;
  let activeBufferSource = null;

  function ensureAudio() {
    if (!audioCtx) {
      const Ctx = window.AudioContext || window.webkitAudioContext;
      if (Ctx) {
        audioCtx = new Ctx();
      }
    }
    if (audioCtx && audioCtx.state === 'suspended') {
      audioCtx.resume().catch(function () {});
    }
    return audioCtx;
  }

  function playGeigerClick(level) {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'square';
    const baseHz = 950 + (level || 1) * 260 + Math.random() * 180;
    osc.frequency.setValueAtTime(baseHz, now);
    osc.frequency.exponentialRampToValueAtTime(180, now + 0.014);

    gain.gain.setValueAtTime(0.14, now);
    gain.gain.exponentialRampToValueAtTime(0.001, now + 0.015);

    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(now);
    osc.stop(now + 0.017);
  }

  function playSpiritSweepBurst() {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;

    // White noise radio static burst + sweeping FM whistle
    const len = Math.floor(ctx.sampleRate * 0.16);
    const buf = ctx.createBuffer(1, len, ctx.sampleRate);
    const ch = buf.getChannelData(0);
    for (let i = 0; i < len; i++) {
      const env = Math.sin((i / len) * Math.PI);
      ch[i] = ((Math.random() * 2 - 1) * 0.35 + Math.sin(i * 0.09) * 0.25) * env;
    }
    const noise = ctx.createBufferSource();
    noise.buffer = buf;

    const filter = ctx.createBiquadFilter();
    filter.type = 'bandpass';
    filter.frequency.setValueAtTime(700, now);
    filter.frequency.linearRampToValueAtTime(2400, now + 0.15);
    filter.Q.setValueAtTime(3.5, now);

    const gain = ctx.createGain();
    gain.gain.setValueAtTime(0.22, now);

    noise.connect(filter);
    filter.connect(gain);
    gain.connect(ctx.destination);
    noise.start(now);
  }

  function playMusicBoxMelody() {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;
    // Eerie minor celesta music-box notes: E5, G5, B5, C6, B5, G5, F#5, E5
    const notes = [659.25, 783.99, 987.77, 1046.5, 987.77, 783.99, 739.99, 659.25];
    notes.forEach(function (hz, i) {
      const t0 = now + i * 0.19;
      const osc = ctx.createOscillator();
      const overtone = ctx.createOscillator();
      const gain = ctx.createGain();

      osc.type = 'sine';
      osc.frequency.setValueAtTime(hz, t0);
      overtone.type = 'triangle';
      overtone.frequency.setValueAtTime(hz * 2, t0);

      gain.gain.setValueAtTime(0.001, t0);
      gain.gain.exponentialRampToValueAtTime(0.16, t0 + 0.012);
      gain.gain.exponentialRampToValueAtTime(0.0008, t0 + 0.42);

      osc.connect(gain);
      overtone.connect(gain);
      gain.connect(ctx.destination);

      osc.start(t0);
      overtone.start(t0);
      osc.stop(t0 + 0.44);
      overtone.stop(t0 + 0.44);
    });
  }

  function playTripwireAlarm() {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;
    for (let k = 0; k < 3; k++) {
      const t0 = now + k * 0.16;
      const osc = ctx.createOscillator();
      const gain = ctx.createGain();
      osc.type = 'sawtooth';
      osc.frequency.setValueAtTime(880, t0);
      osc.frequency.linearRampToValueAtTime(1480, t0 + 0.08);
      osc.frequency.linearRampToValueAtTime(620, t0 + 0.15);
      gain.gain.setValueAtTime(0.18, t0);
      gain.gain.exponentialRampToValueAtTime(0.001, t0 + 0.155);
      osc.connect(gain);
      gain.connect(ctx.destination);
      osc.start(t0);
      osc.stop(t0 + 0.16);
    }
  }

  function playShutter() {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = 'triangle';
    osc.frequency.setValueAtTime(1350, now);
    osc.frequency.exponentialRampToValueAtTime(240, now + 0.075);
    gain.gain.setValueAtTime(0.18, now);
    gain.gain.exponentialRampToValueAtTime(0.001, now + 0.08);
    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(now);
    osc.stop(now + 0.085);
  }

  // Synthesize a realistic 2.4s 16kHz EVP whisper-formant PCM buffer for 1x / 0.5x / Reverse playback
  function createSyntheticEvpBuffer() {
    const ctx = ensureAudio();
    if (!ctx) return null;
    const sr = 16000;
    const dur = 2.4;
    const total = Math.floor(sr * dur);
    const buf = ctx.createBuffer(1, total, sr);
    const data = buf.getChannelData(0);

    // Formant syllables ("H-E-L-L-O...") embedded in tape hiss
    for (let i = 0; i < total; i++) {
      const t = i / sr;
      const hiss = (Math.random() * 2 - 1) * 0.045;
      const syl1 = Math.exp(-Math.pow((t - 0.55) / 0.22, 2));
      const syl2 = Math.exp(-Math.pow((t - 1.25) / 0.30, 2));
      const syl3 = Math.exp(-Math.pow((t - 1.85) / 0.18, 2));
      const f1 = Math.sin(2 * Math.PI * (340 + 70 * Math.sin(t * 5)) * t);
      const f2 = Math.sin(2 * Math.PI * (920 - 160 * t) * t) * 0.55;
      const breath = (Math.random() * 2 - 1) * 0.28;
      const voice = (f1 * 0.45 + f2 * 0.35 + breath * 0.35) * (syl1 * 0.9 + syl2 * 1.0 + syl3 * 0.65);
      data[i] = Math.max(-0.95, Math.min(0.95, hiss + voice * 0.55));
    }
    return buf;
  }

  function playEvpClip(sourceBuffer, mode, onEnded) {
    const ctx = ensureAudio();
    if (!ctx) return 0;
    stopEvpClip();

    const baseBuf = sourceBuffer || createSyntheticEvpBuffer();
    if (!baseBuf) return 0;

    let playBuf = baseBuf;
    if (mode === 'reverse') {
      playBuf = ctx.createBuffer(1, baseBuf.length, baseBuf.sampleRate);
      const src = baseBuf.getChannelData(0);
      const dst = playBuf.getChannelData(0);
      for (let i = 0, n = src.length; i < n; i++) {
        dst[i] = src[n - 1 - i];
      }
    }

    const srcNode = ctx.createBufferSource();
    srcNode.buffer = playBuf;
    srcNode.playbackRate.value = mode === 'half' ? 0.5 : 1.0;

    const gain = ctx.createGain();
    gain.gain.value = 0.7;
    srcNode.connect(gain);
    gain.connect(ctx.destination);

    srcNode.onended = function () {
      if (activeBufferSource === srcNode) {
        activeBufferSource = null;
      }
      if (onEnded) onEnded();
    };

    activeBufferSource = srcNode;
    srcNode.start();
    return playBuf.duration / srcNode.playbackRate.value;
  }

  function stopEvpClip() {
    if (activeBufferSource) {
      try {
        activeBufferSource.stop();
      } catch (e) {}
      activeBufferSource = null;
    }
  }

  const DOCK_ITEMS = [
    { href: 'home.html', label: 'PKE', icon: '<path d="M12 4v16M5 11l7-7 7 7"/>' },
    { href: 'evp-lab.html', label: 'EVP', icon: '<path d="M3 12h3l3-7 4 14 4-10 3 6h2"/>' },
    { href: 'seismo-box.html', label: 'BOX', icon: '<circle cx="12" cy="12" r="8"/><path d="M12 8v4l3 2"/>' },
    { href: 'trap-camera.html', label: 'CAM', icon: '<rect x="3" y="6" width="18" height="13" rx="3"/><circle cx="12" cy="12.5" r="3.5"/>' },
    { href: 'rf-drain.html', label: 'RF', icon: '<circle cx="12" cy="12" r="9"/><path d="M12 12l6-5"/>' },
    { href: 'grove-upgrades.html', label: 'PORT A', icon: '<rect x="4" y="7" width="16" height="10" rx="3"/><circle cx="9" cy="12" r="1.3" fill="currentColor"/><circle cx="15" cy="12" r="1.3" fill="currentColor"/>' }
  ];

  const LOCK_SVG = '<svg class="orient-lock-icon" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" aria-hidden="true"><rect x="4" y="9" width="12" height="8" rx="2"/><path d="M6.5 9V6.5a3.5 3.5 0 0 1 7 0V9"/></svg>';
  const AUTO_SVG = '<svg class="orient-lock-icon" viewBox="0 0 20 20" fill="none" stroke="currentColor" stroke-width="2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true"><path d="M4 10a6 6 0 0 1 10.3-4.2L16 7.5"/><path d="M16 4v3.5h-3.5"/><path d="M16 10a6 6 0 0 1-10.3 4.2L4 12.5"/><path d="M4 16v-3.5h3.5"/></svg>';

  function renderOrientLockButtons() {
    const locked = isOrientationLocked();
    document.querySelectorAll('[data-orient-lock]').forEach(function (btn) {
      btn.setAttribute('aria-pressed', locked ? 'true' : 'false');
      btn.innerHTML = (locked ? LOCK_SVG : AUTO_SVG) + '<span>' + (locked ? 'LOCKED' : 'AUTO') + '</span>';
      btn.title = locked ? 'Orientation locked (tap to unlock auto-rotate)' : '4-way BMI270 auto-rotation active (tap to lock)';
    });
  }

  function applyThemeLabel() {
    const isRed = document.documentElement.getAttribute('data-theme') === 'red';
    document.querySelectorAll('[data-theme-toggle]').forEach(function (btn) {
      btn.textContent = isRed ? 'Night Red' : 'Phosphor';
      btn.setAttribute('aria-pressed', isRed ? 'true' : 'false');
    });
  }

  function toggleTheme() {
    const isRed = document.documentElement.getAttribute('data-theme') === 'red';
    const next = isRed ? 'green' : 'red';
    if (next === 'red') {
      document.documentElement.setAttribute('data-theme', 'red');
    } else {
      document.documentElement.removeAttribute('data-theme');
    }
    try {
      localStorage.setItem('tab5_ghost_theme', next);
    } catch (e) {}
    applyThemeLabel();
    playGeigerClick(next === 'red' ? 2 : 4);
    window.dispatchEvent(new CustomEvent('tab5-theme-changed', { detail: { theme: next } }));
  }

  function injectPortraitDockAndLock() {
    const cluster = document.querySelector('.status-cluster');
    if (cluster && !cluster.querySelector('[data-orient-lock]')) {
      const lockBtn = document.createElement('button');
      lockBtn.type = 'button';
      lockBtn.className = 'orient-lock-btn';
      lockBtn.setAttribute('data-orient-lock', '');
      lockBtn.setAttribute('aria-pressed', 'false');
      cluster.insertBefore(lockBtn, cluster.firstChild);
    }

    renderOrientLockButtons();
    document.querySelectorAll('[data-orient-lock]').forEach(function (btn) {
      btn.addEventListener('click', function () {
        const next = !isOrientationLocked();
        setOrientationLocked(next, false);
        playGeigerClick(next ? 5 : 2);
      });
    });

    const shell = document.querySelector('.tab5-shell');
    if (shell && !shell.querySelector('.portrait-dock')) {
      const dock = document.createElement('nav');
      dock.className = 'portrait-dock';
      dock.setAttribute('aria-label', 'Handheld portrait thumb tool dock');
      dock.innerHTML = DOCK_ITEMS.map(function (item) {
        const active = item.href === currentFile ? ' active' : '';
        const currentAttr = item.href === currentFile ? ' aria-current="page"' : '';
        return (
          '<a href="' + item.href + '" class="dock-btn' + active + '"' + currentAttr + '>' +
            '<svg class="dock-icon" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="2.2" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">' +
              item.icon +
            '</svg>' +
            '<span>' + item.label + '</span>' +
          '</a>'
        );
      }).join('');
      shell.appendChild(dock);
    }
  }

  function setupTopbar() {
    document.querySelectorAll('.top-nav .nav-link').forEach(function (link) {
      const href = link.getAttribute('href');
      if (href === currentFile) {
        link.classList.add('active');
        link.setAttribute('aria-current', 'page');
      }
    });

    applyThemeLabel();
    document.querySelectorAll('[data-theme-toggle]').forEach(function (btn) {
      btn.addEventListener('click', toggleTheme);
    });

    injectPortraitDockAndLock();
  }

  function prefersReducedMotion() {
    return window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  function isRedTheme() {
    return document.documentElement.getAttribute('data-theme') === 'red';
  }

  document.addEventListener('DOMContentLoaded', function () {
    updateSystemTelemetry();
    setInterval(updateSystemTelemetry, 1000);
    setupTopbar();
  });

  window.Tab5Ghost = {
    currentScreen: currentFile,
    SPIRIT_WORDS: SPIRIT_WORDS,
    isOrientationLocked: isOrientationLocked,
    setOrientationLocked: setOrientationLocked,
    formatTimestamp: formatTimestamp,
    formatFileStamp: formatFileStamp,
    getEvidenceCount: getEvidenceCount,
    incrementEvidenceCount: incrementEvidenceCount,
    playGeigerClick: playGeigerClick,
    playSpiritSweepBurst: playSpiritSweepBurst,
    playMusicBoxMelody: playMusicBoxMelody,
    playTripwireAlarm: playTripwireAlarm,
    playShutter: playShutter,
    createSyntheticEvpBuffer: createSyntheticEvpBuffer,
    playEvpClip: playEvpClip,
    stopEvpClip: stopEvpClip,
    toggleTheme: toggleTheme,
    isRedTheme: isRedTheme,
    prefersReducedMotion: prefersReducedMotion
  };
})();
