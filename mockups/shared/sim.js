/* M5Stack Tab5 Explorer Lab - Shared Hardware Telemetry, Audio & Parent Sync */
(function () {
  'use strict';

  const currentFile = location.pathname.split('/').pop() || 'home.html';

  // Emit parent iframe sync event required by mockup-site bezel
  if (window.parent !== window) {
    window.parent.postMessage({ type: 'tab5-screen', screen: currentFile }, '*');
  }

  // Live RX8130CE Real-Time Clock & INA226 Battery Telemetry
  function pad2(n) {
    return n < 10 ? '0' + n : String(n);
  }

  function updateSystemTelemetry() {
    const now = new Date();
    const clockStr = pad2(now.getHours()) + ':' + pad2(now.getMinutes()) + ':' + pad2(now.getSeconds());
    const dateStr = now.getFullYear() + '-' + pad2(now.getMonth() + 1) + '-' + pad2(now.getDate());

    document.querySelectorAll('[data-rtc-clock]').forEach(function (el) {
      el.textContent = clockStr;
    });
    document.querySelectorAll('[data-rtc-date]').forEach(function (el) {
      el.textContent = dateStr;
    });

    const t = Date.now() / 1000;
    const voltage = (8.06 + Math.sin(t * 0.25) * 0.04).toFixed(2);
    const currentMa = Math.round(415 + Math.cos(t * 0.4) * 28);
    document.querySelectorAll('[data-batt-volt]').forEach(function (el) {
      el.textContent = voltage + ' V';
    });
    document.querySelectorAll('[data-batt-curr]').forEach(function (el) {
      el.textContent = '+' + currentMa + ' mA';
    });
  }

  // WebAudio Synthesizer for Speaker & Tactile FX
  let audioCtx = null;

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

  function playTone(freqHz, durationSec, waveType, peakGain) {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = waveType || 'triangle';
    osc.frequency.setValueAtTime(freqHz, now);

    const g = peakGain || 0.18;
    gain.gain.setValueAtTime(0.001, now);
    gain.gain.exponentialRampToValueAtTime(g, now + 0.015);
    gain.gain.exponentialRampToValueAtTime(0.0008, now + (durationSec || 0.28));

    osc.connect(gain);
    gain.connect(ctx.destination);
    osc.start(now);
    osc.stop(now + (durationSec || 0.28) + 0.02);
  }

  function playArcadeFX(kind) {
    const ctx = ensureAudio();
    if (!ctx) return;
    const now = ctx.currentTime;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.connect(gain);
    gain.connect(ctx.destination);

    if (kind === 'laser') {
      osc.type = 'sawtooth';
      osc.frequency.setValueAtTime(980, now);
      osc.frequency.exponentialRampToValueAtTime(140, now + 0.22);
      gain.gain.setValueAtTime(0.2, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.23);
      osc.start(now);
      osc.stop(now + 0.24);
    } else if (kind === 'robot') {
      osc.type = 'square';
      osc.frequency.setValueAtTime(320, now);
      osc.frequency.setValueAtTime(480, now + 0.07);
      osc.frequency.setValueAtTime(260, now + 0.14);
      osc.frequency.setValueAtTime(620, now + 0.21);
      gain.gain.setValueAtTime(0.16, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.30);
      osc.start(now);
      osc.stop(now + 0.31);
    } else if (kind === 'powerup') {
      osc.type = 'triangle';
      const notes = [330, 392, 523, 659, 784];
      notes.forEach(function (n, idx) {
        osc.frequency.setValueAtTime(n, now + idx * 0.06);
      });
      gain.gain.setValueAtTime(0.2, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.36);
      osc.start(now);
      osc.stop(now + 0.37);
    } else if (kind === 'alarm') {
      osc.type = 'sawtooth';
      osc.frequency.setValueAtTime(440, now);
      osc.frequency.linearRampToValueAtTime(860, now + 0.16);
      osc.frequency.linearRampToValueAtTime(440, now + 0.32);
      gain.gain.setValueAtTime(0.16, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.35);
      osc.start(now);
      osc.stop(now + 0.36);
    } else if (kind === 'shutter') {
      osc.type = 'triangle';
      osc.frequency.setValueAtTime(1200, now);
      osc.frequency.exponentialRampToValueAtTime(260, now + 0.08);
      gain.gain.setValueAtTime(0.15, now);
      gain.gain.exponentialRampToValueAtTime(0.001, now + 0.09);
      osc.start(now);
      osc.stop(now + 0.1);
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
  }

  function prefersReducedMotion() {
    return window.matchMedia && window.matchMedia('(prefers-reduced-motion: reduce)').matches;
  }

  document.addEventListener('DOMContentLoaded', function () {
    updateSystemTelemetry();
    setInterval(updateSystemTelemetry, 1000);
    setupTopbar();
  });

  window.Tab5Sim = {
    currentScreen: currentFile,
    playTone: playTone,
    playArcadeFX: playArcadeFX,
    ensureAudio: ensureAudio,
    prefersReducedMotion: prefersReducedMotion
  };
})();
