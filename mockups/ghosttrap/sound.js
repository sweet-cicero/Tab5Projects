'use strict';

(() => {
  const rate = 24000;
  const playing = new Set();
  const waves = new WeakMap();
  let context;
  let hiss;
  let clip;
  let recording;

  async function enable() {
    let current;
    try {
      const Audio = window.AudioContext || window.webkitAudioContext;
      const Offline = window.OfflineAudioContext || window.webkitOfflineAudioContext;
      if (!Audio || !Offline) return false;
      if (!context || context.state === 'closed') context = new Audio();
      current = context;
      await current.resume();
      if (current !== context || current.state !== 'running') return false;
      if (!hiss) {
        hiss = current.createBuffer(1, rate, rate);
        const samples = hiss.getChannelData(0);
        for (let i = 0; i < rate; i++) samples[i] = Math.random() * 2 - 1;
      }
      // All playback modes use the same five seconds of synthetic audio.
      if (!recording) {
        const recorder = new Offline(1, rate * 5, rate);
        schedule(recorder, 'evp', 0);
        recording = recorder.startRendering();
      }
      clip = await recording;
      return current === context && current.state === 'running' && Boolean(clip);
    } catch {
      recording = null;
      if (current === context) disable();
      return false;
    }
  }

  function stop() {
    for (const source of playing) {
      source.stop();
      source.disconnect();
    }
    playing.clear();
  }

  function disable() {
    stop();
    if (context?.close) context.close().catch(() => {});
    context = null;
  }

  function start(source, at) {
    source.start(at);
    // The offline recorder has no speaker output.
    if (source.context !== context) return;
    source.onended = () => playing.delete(source);
    playing.add(source);
  }

  function schedule(audio, name, variant) {
    const startTime = audio.currentTime;
    let output = audio.destination;
    if (name === 'loss' && audio.createStereoPanner) {
      const sweep = audio.createStereoPanner();
      sweep.pan.setValueAtTime(0, startTime);
      sweep.pan.linearRampToValueAtTime(-0.42, startTime + 0.42);
      sweep.pan.linearRampToValueAtTime(0.42, startTime + 3.62);
      sweep.pan.linearRampToValueAtTime(0, startTime + 3.68);
      sweep.connect(output);
      output = sweep;
    }

    // The radio, radar, field kit, and camera have different pitches and third harmonics.
    const pitch = [1, 0.944, 0.841, 1.122][variant];
    const color = [-0.11, 0.045, 0.14, 0][variant];
    if (!waves.has(audio)) waves.set(audio, []);
    const profiles = waves.get(audio);
    const wave = profiles[variant] ??= audio.createPeriodicWave([0, 0, 0, 0], [0, 1, 0, color]);

    function mix(source, at, duration, level, attack = 0.002, decay = 4, input = source) {
      const gain = audio.createGain();
      const begin = startTime + at;
      const end = begin + duration;
      const release = Math.min(duration / 3, Math.max(attack, 0.008));
      gain.gain.setValueAtTime(0, begin);
      gain.gain.linearRampToValueAtTime(level, begin + attack);
      gain.gain.exponentialRampToValueAtTime(level * Math.exp(-decay), end - release);
      gain.gain.linearRampToValueAtTime(0, end);
      input.connect(gain).connect(output);
      start(source, begin);
      source.stop(end);
    }

    function tone(at, hz, duration, level, end = hz, attack, decay, timbre = wave) {
      const source = audio.createOscillator();
      source.setPeriodicWave(timbre);
      source.frequency.setValueAtTime(hz * pitch, startTime + at);
      source.frequency.linearRampToValueAtTime(end * pitch, startTime + at + duration);
      mix(source, at, duration, level, attack, decay);
    }

    function noise(at, hz, duration, level, end = hz, attack, decay) {
      const source = audio.createBufferSource();
      source.buffer = hiss;
      source.loop = true;
      const filter = audio.createBiquadFilter();
      filter.type = 'bandpass';
      filter.frequency.setValueAtTime(hz * pitch, startTime + at);
      filter.frequency.linearRampToValueAtTime(end * pitch, startTime + at + duration);
      source.connect(filter);
      mix(source, at, duration, level, attack, decay, filter);
    }

    function bell(at, hz, level) {
      tone(at, hz, 1.05, level);
      tone(at, hz * 2.74, 0.42, level * 0.28);
      tone(at, hz * 1.007, 0.81, level * 0.42);
    }

    // Two close frequencies give a short connection tone a faint tremolo.
    function ring(at, hz, level, length) {
      tone(at, hz, length, level, hz, .003, 1.3);
      tone(at, hz + 26, length, level * .85, hz + 32, .003, 1.5);
      tone(at, hz * 1.53, length + .09, level * .66, hz * 1.5, .006, 3.5);
      tone(at + .071, hz * 1.01, length + .12, level * .23, hz, .005, 3);
    }

    // Alternate two pitches within each group. A quieter echo bridges the pulses.
    function trill(at, level) {
      for (let i = 0; i < 8; i++) {
        const t = at + i * .048;
        const hz = (i < 4 ? 1334 : 1005) * (i % 2 ? 1.075 : 1);
        tone(t, hz, .047, level, hz * .986, .003, .85);
        tone(t, hz * 2.01, .035, level * .38, hz * 1.99, .002, 1.4);
        tone(t + .053, hz, .12, level * .25, hz * .993, .008, 2.3);
      }
    }

    // The inharmonic sidebands give the initial impact a metallic sound.
    function metal(hz, ratio, length, level) {
      const startAt = startTime + .42;
      const f = hz * pitch;
      const carrier = audio.createOscillator();
      const mod = audio.createOscillator();
      const depth = audio.createGain();
      carrier.frequency.setValueAtTime(f, startAt);
      carrier.frequency.linearRampToValueAtTime(f * .865, startAt + length);
      mod.frequency.setValueAtTime(f * ratio, startAt);
      mod.frequency.linearRampToValueAtTime(f * ratio * .83, startAt + length);
      depth.gain.setValueAtTime(f * 3.3, startAt);
      depth.gain.exponentialRampToValueAtTime(f * .93, startAt + length);
      mod.connect(depth).connect(carrier.frequency);
      start(mod, startAt);
      mod.stop(startAt + length);
      mix(carrier, .42, length, level, .004, 2.6);
    }

    function chord(at, hz, length, level) {
      const brass = profiles.brass ??= audio.createPeriodicWave(new Float32Array(11),
        [0, .57, .86, 1, .63, .39, .22, .19, .12, .1, .05]);
      tone(at, hz, length, level, hz * .997, .012, 2.6, brass);
      tone(at + .009, hz * 1.495, length * .95, level * .73, hz * 1.50, .021, 2.5, brass);
      tone(at, hz * 2, length * .87, level * .78, hz * 2.006, .02, 2.3, brass);
      tone(at + .012, hz * 2.01, length * .81, level * .5, hz * 1.996, .015, 2.4, brass);
      tone(at, hz * .5, length, level * .6, hz * .49, .008, 2.5);
      noise(at, 1490, .13, level * .43, 430, .003, 1.8);
    }

    switch (name) {
      case 'select':
        tone(0, 420, 0.035, 0.11, 420, 0.002, 2);
        break;
      case 'back':
        tone(0, 460, 0.095, 0.095, 235);
        break;
      case 'open':
        noise(0, 1900, .105, .09, 780);
        ring(.014, 1140, .049, .105);
        ring(.172, 857, .048, .12);
        break;
      case 'calling':
        trill(0, .095);
        trill(.55, .095);
        break;
      case 'received':
        noise(0, 2080, .19, .094, 930);
        tone(.04, 737, .045, .09, 510);
        noise(.12, 1430, .91, .036, 1840, .08, 1.8);
        break;
      case 'scan':
        noise(0, 460, 0.43, 0.073, 3300, 0.08, 0.3);
        noise(0.13, 2700, 0.29, 0.053, 750, 0.05, 1);
        tone(0.04, 1750, 0.32, 0.025, 380, 0.08, 0.5);
        tone(0.455, 560, 0.055, 0.098, 560, 0.003, 1);
        tone(0.55, 840, 0.1, 0.09, 840, 0.004, 1.6);
        break;
      case 'tick':
        noise(0, 3200, 0.014, 0.12, 950, 0.0003);
        tone(0, 1580, 0.018, 0.055, 340, 0.0004);
        break;
      case 'shutter':
        noise(0, 2700, 0.043, 0.19, 900, 0.001);
        noise(0.065, 1600, 0.095, 0.18, 450);
        tone(0.068, 230, 0.122, 0.12, 95);
        break;
      case 'arm':
        tone(0, 262, 0.12, 0.13);
        tone(0.105, 524, 0.155, 0.1);
        break;
      case 'chime':
        bell(0, 740, 0.088);
        bell(0.245, 1109, 0.059);
        bell(0.6, 784, 0.065);
        break;
      case 'alert':
        tone(0, 660, 0.115, 0.11, 622, 0.005, 1.5);
        tone(0.155, 660, 0.185, 0.105, 622, 0.005, 2);
        break;
      case 'mark':
        tone(0, 320, 0.11, 0.13, 320, 0.004, 2.2);
        break;
      case 'restore':
        noise(0, 670, 0.145, 0.08, 2100);
        tone(0.025, 392, 0.18, 0.1);
        tone(0.12, 588, 0.21, 0.09);
        tone(0.23, 784, 0.26, 0.075);
        break;
      case 'loss':
        noise(0, 3200, 0.41, 0.135, 320);
        tone(0, 185, 0.26, 0.16, 48);
        tone(0, 93, 0.74, 0.16, 55);

        metal(1364, 1.414, 3.31, .033);
        metal(2250, .735, 3.37, .028);
        metal(1587, 1.63, 3.17, .024);
        noise(.42, 6500, 3.2, .128, 3200, .005, 2.5);
        noise(.42, 3710, 3.25, .105, 1150, .13, 1.84);
        tone(.42, 118, 3.38, .048, 62, .28, .9);
        // Overlapping, slightly detuned glides follow the moving light.
        for (let i = 0; i < 15; i++) {
          const at = .42 + i * .197;
          const hz = 3800 - i * 129 + 147 * Math.cos(i * 2.7);
          const level = .024 - i * .00065;
          tone(at, hz, .49, level, hz * .88, .017, 2.7);
          tone(at, hz + 16, .48, level * .86, hz * .87, .009, 2.8);
        }
        for (let i = 0; i < 10; i++) {
          const hz = 2150 - 107 * i;
          const at = .42 + i * .312;
          tone(at, hz, .5, .019, hz - 135, .013, 3);
          tone(at, hz * 1.52, .42, .013, hz * 1.4, .021);
          tone(at + .08, hz * 1.84, .48, .01, hz * 1.63, .014, 2.7);
          noise(at, hz * 1.87, .19, .047, hz * .83, .018);
        }

        // The cadence starts when the controls appear. The last call fades into static.
        chord(3.68, 123.47, .43, .16);
        chord(3.88, 164.81, .32, .111);
        chord(4.02, 146.83, 1.15, .164);
        noise(4.4, 1550, 1.2, .056, 670, .09, 2.2);
        trill(4.51, .054);
        ring(5.18, 857, .012, .22);
        break;
      case 'evp':
        noise(0, 550, 5, 0.049, 1200, 0.05, 0);
        for (const at of [0.058, 0.48, 0.69, 2.82, 4.53]) {
          noise(at, 1450, 0.07, 0.17, 320);
          tone(at, 205, 0.21, 0.16, 171);
          tone(at, 496, 0.11, 0.055, 473);
        }
        for (const at of [0.99, 3.29]) {
          const source = audio.createOscillator();
          source.type = 'triangle';
          const curve = Float32Array.from({ length: 128 }, (_, i) => {
            const t = i / 127;
            return 315 + 135 * t + 23 * Math.sin(72 * t + 18 * t * t);
          });
          source.frequency.setValueCurveAtTime(curve, at, 0.88);
          mix(source, at, 0.88, 0.088, 0.085, 1);
        }
        noise(1.71, 1200, 0.98, 0.084, 630, 0.28, 0.5);
        tone(2.08, 780, 0.21, 0.075, 1610, 0.014, 2);
        tone(2.37, 960, 0.12, 0.059, 1320, 0.015, 2);
        break;
    }
  }

  function cue(name, variant = 0) {
    if (!clip || context?.state !== 'running' || name === 'evp') return;
    if (![0, 1, 2, 3].includes(variant)) variant = 0;
    schedule(context, name, variant);
  }

  function playClip(seconds, mode, boost = false) {
    if (!clip || context?.state !== 'running' || !Number.isFinite(seconds)) return;
    const count = Math.round(rate * Math.max(0.25, Math.min(5, seconds)));
    const buffer = context.createBuffer(1, count, rate);
    const samples = buffer.getChannelData(0);
    clip.copyFromChannel(samples, 0);
    if (boost) for (let i=0; i<count; i++) samples[i]=Math.max(-1,Math.min(1,samples[i]*1.5));
    // Fade the cut before reversal so both ends stay quiet in either direction.
    for (let i = 0; i < rate * 0.01; i++) samples[count - 1 - i] *= i / (rate * 0.01);
    if (mode === 'reverse') samples.reverse();
    const source = context.createBufferSource();
    source.buffer = buffer;
    source.playbackRate.value = mode === 'half' ? 0.5 : 1;
    source.connect(context.destination);
    start(source, context.currentTime);
  }

  function playEvent(event) {
    if (context?.state !== 'running') return;
    const buffer = context.createBuffer(1, 80000, 16000);
    const data = buffer.getChannelData(0);
    for (let i = 0; i < data.length; i++) data[i] = Ghost.clipSample(i / 16000, event);
    const source = context.createBufferSource();
    source.buffer = buffer;
    source.connect(context.destination);
    start(source, context.currentTime);
  }

  window.GhostSound = { enable, disable, stop, cue, playClip, playEvent };
})();
