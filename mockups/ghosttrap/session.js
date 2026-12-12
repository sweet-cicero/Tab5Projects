'use strict';

(() => {
  const { two } = Ghost;
  const words = ['Listen', 'Echo', 'Light', 'Water', 'Step', 'Quiet', 'Window', 'Signal', 'Cold', 'Clock'];
  // Match the five Geiger intervals in firmware/src/ui/ui_home.cpp.
  const clickPeriods = [1100,560,310,175,95];
  const stamp = (offset = 0) => {
    const d = new Date(Date.now() - offset * 1000);
    return [d.getHours(),d.getMinutes(),d.getSeconds()].map(two).join(':');
  };

  function createSession() {
    const s = {
      design: 3, tool: 'home', portrait: false, locked: false, night: false, sound: false,
      clock: stamp().slice(0,5), panel: '', photo: 0, breaches: 0, wavs: 0, callAt: 0, page: 0,
      photos: [], words: [], webcam: false, cameraReading: null, cameraLabel: 'Test grid', hold: false, maxPke: 0,
      pke: 47, rank: 3, sweep: false, clicks: false, freq: 103.7, scan: 0, found: 0, spike: 0,
      mode: 'idle', progress: 0, clip: 0, clipTime: '', headphones: true, boost: false, balance: 0,
      threshold: 45, peak: 26, events: 0, armed: false, armAt: 0, resetAt: 0,
      trap: false, filter: 0, overlay: false, marker: 0, rescan: 0, wifi: 7, ble: 3, external: false,
      baseline: false, source: 'off', module: 0, wire: false, range: '2.78', distance: '2.78',
    };
    let now = 0, lastGrid = -Infinity;
    const trail = [];
    let lastWord = -1;
    let tuned = s.freq;
    let nextClick = 0, nextSweep = 0, lastSnap = -Infinity, nextEvent = 0;
    let tapeStart = 0, tapeDuration = 0, warmUntil = 0;
    let baselineAt = -Infinity, tareAt = -Infinity;
    let dirty = true;
    let notice = '';
    let lastUpdate = -Infinity;
    let generation = 0;

    const advance = Ghost.makeTrace(s);
    const capture = Ghost.createCapture(s, message, () => { dirty = true; });

    function cue(name) {
      if (s.captureView !== 'live' && s.mode === 'idle' && s.sound) GhostSound.cue(name, s.design);
    }

    function message(text) {
      notice = text;
    }

    function savePhoto(source, filter = s.filter, moving = true) {
      const reading = s.cameraReading || Ghost.motion.demo(1.75, moving ? 'motion' : 'still');
      s.photos.unshift({ time: stamp(), source: s.webcam ? 'Local test' : source, filter, moving,
        reading, trail: trail.length && s.tool === 'camera' && filter !== 3 ? trail.slice() : null, frame: now / 1000 });
      s.photos.length = Math.min(4, s.photos.length);
      s.files = two(s.photos.length + s.wavs + s.breaches);
      s.photo = 0;
      dirty = true;
      message(s.webcam ? 'Saved the change grid in memory.' : source + ' saved a test frame.');
    }

    function stopTape() {
      if (s.mode === 'idle') return;
      if (s.mode === 'record') {
        s.clip = Math.min(5, Math.max(.25, (now - tapeStart) / 1000));
        s.clipTime = stamp();
        s.wavs++;
        message('EVP Lab saved a ' + s.clip.toFixed(2).replace(/0$/, '') + ' s clip.');
      }
      GhostSound.stop();
      s.mode = 'idle';
      s.progress = 0;
      dirty = true;
    }

    function tape(mode) {
      const previous = s.mode;
      stopTape();
      if (previous === mode) return;
      GhostSound.stop();
      tapeStart = now;
      s.mode = mode;
      if (mode === 'record') tapeDuration = 5000;
      else {
        tapeDuration = s.clip * (mode === 'half' ? 2000 : 1000);
        if (s.sound) GhostSound.playClip(s.clip, mode, s.boost && s.headphones);
        else message('Sound is off. Turn on sound to hear the clip.');
      }
    }

    function closePanel() {
      if (!s.panel) return;
      if (s.panel === 'call') GhostSound.stop();
      if (s.panel === 'tuner' || s.panel === 'log') {
        s.sweep = false;
        s.scan = 0;
        s.freq = tuned;
      }
      stopTape();
      s.panel = '';
      s.callAt = 0;
      dirty = true;
    }

    function changeTool(id) {
      if (!Ghost.tools.some(t => t.id === id)) return;
      closePanel();
      if (id === s.tool) return;
      s.hold = false;
      stopTape();
      s.tool = id;
      s.armAt = s.resetAt = 0;
      s.armed = s.trap = false;
      if (id === 'camera') { warmUntil = now + 560; trail.length = 0; }
      if (id === 'pke') nextSweep = now + 4800;
      dirty = true;
    }

    function zero() {
      baselineAt = tareAt = now;
      s.spike = 0;
      s.baseline = true;
    }

    function startScan() {
      if (s.scan) return;
      s.scan = now + 525;
      s.found = 0;
      nextSweep = now + 5500;
      cue('scan');
    }

    function finishScan() {
      lastWord = (lastWord + 1) % words.length;
      tuned = (885 + (lastWord * 37 + 53) % 192) / 10;
      s.freq = tuned;
      s.words.unshift({ word: words[lastWord], time: stamp(), freq: tuned });
      s.words.length = Math.min(s.words.length, 4);
      s.scan = 0;
      s.found = now + 720;
      if (s.panel === 'log') dirty = true;
    }

    function testSpike() {
      s.hold = false;
      s.spike = now + 3500;
      if (s.captureView === 'live') s.testPending = true;
      if (s.wire && s.source !== 'off') {
        s.breaches++;
        cue('alert');
        savePhoto('Tripwire');
      }
    }

    function portSource(source) {
      s.source = s.source === source ? 'off' : source;
      if (s.source === 'off') {
        s.wire = s.overlay = false;
        if (s.filter === 3) s.filter = 0;
      }
    }

    function action(name, value) {
      const n = Number(value);
      dirty = true;
      if (['setup','sessions','demo','start'].includes(name)) {
        closePanel();
        stopTape();
        s.hold = false;
      }
      if (capture.action(name, value)) {
        if (name !== 'listen' && name !== 'finish' && name !== 'forward') cue('select');
        return;
      }
      switch (name) {
        case 'hold': s.hold = !s.hold; cue('select'); break;
        case 'tuner':
          s.panel = 'tuner';
          cue('open');
          break;
        case 'local':
          s.webcam = value === 'on';
          s.spike = 0;
          s.trap = false;
          s.filter = 0;
          s.overlay = false;
          trail.length = 0;
          lastGrid = -Infinity;
          break;
        case 'tool': changeTool(value); cue('open'); break;
        case 'night': s.night = !s.night; cue('select'); break;
        case 'lock':
          s.locked = !s.locked;
          message(s.locked ? 'Orientation locked.' : 'Orientation unlocked.');
          cue('select');
          break;
        case 'evidence':
        case 'photo':
        case 'log':
          if (!s.panel) stopTape();
          s.photo = n || 0;
          s.panel = name === 'log' ? 'log' : 'evidence';
          cue('open');
          break;
        case 'call':
          stopTape();
          GhostSound.stop();
          s.panel = 'call';
          s.page = 0;
          s.callAt = now + 1080;
          cue('calling');
          break;
        case 'continue':
          s.page = 1;
          cue('received');
          break;
        case 'close':
          closePanel();
          cue('back');
          break;
        case 'up':
        case 'down':
          s.scan = 0;
          s.sweep = false;
          tuned = (880 + (Math.round(10 * s.freq) - 880 + 201 + (name === 'up' ? 1 : -1)) % 201) / 10;
          s.freq = tuned;
          cue('select');
          break;
        case 'sweep':
          s.sweep = !s.sweep;
          if (s.sweep) startScan();
          else { s.scan = 0; s.freq = tuned; cue('back'); }
          break;
        case 'clicks':
          s.clicks = !s.clicks;
          if (s.clicks && !s.sound) message('Turn on sound to hear Geiger clicks.');
          else cue('select');
          break;
        case 'zero': s.hold = false; s.maxPke = 0; zero(); cue('mark'); message('The sensor baselines are set.'); break;
        case 'scan': startScan(); break;
        case 'spike':
          testSpike();
          if (!s.wire) cue('alert');
          break;
        case 'marker': s.marker = n; cue('select'); break;
        case 'record': tape('record'); break;
        case 'play': tape(value); break;
        case 'headphones': s.headphones = !s.headphones; s.boost = false; cue('select'); break;
        case 'boost': s.boost = !s.boost; cue('select'); break;
        case 'threshold': s.threshold = n; cue('select'); break;
        case 'arm':
          if (s.armed || s.armAt) {
            s.armed = false;
            s.armAt = s.resetAt = 0;
            cue('back');
          } else {
            s.armAt = now + 3000;
            cue('arm');
          }
          break;
        case 'chime':
          if (!s.sound) message('Turn on sound to hear the chime.');
          else cue('chime');
          break;
        case 'peak': s.peak = s.events = 0; zero(); cue('mark'); message('Peak, triggers, and baselines reset.'); break;
        case 'step':
        case 'move': testSpike(); break;
        case 'filter':
          s.filter = n;
          s.overlay = n === 3;
          if (n === 2) s.night = true;
          cue('select');
          break;
        case 'snap':
          lastSnap = now;
          cue('shutter');
          savePhoto('Trap Cam', s.tool === 'pke' ? 4 : s.filter, !!s.spike);
          break;
        case 'motion':
          s.trap = !s.trap;
          nextEvent = now + 8500;
          cue(s.trap ? 'arm' : 'back');
          break;
        case 'baseline': zero(); message('The Wi-Fi baseline is locked.'); cue('mark'); break;
        case 'antenna':
          s.external = !s.external;
          s.baseline = false;
          message('The antenna changed. Set a new Wi-Fi baseline.');
          cue('select');
          break;
        case 'rescan': s.rescan = now + 1600; cue('scan'); break;
        case 'sim':
        case 'connect': portSource(name === 'sim' ? 'sim' : 'connected'); cue('open'); break;
        case 'module': s.module = n; cue('select'); break;
        case 'tare': tareAt = now; s.spike = 0; message('The magnetic baseline is set.'); cue('mark'); break;
        case 'overlay':
          s.overlay = !s.overlay;
          s.filter = s.overlay ? 3 : 0;
          cue('select');
          break;
        case 'thermalCam': s.overlay = true; s.filter = 3; changeTool('camera'); cue('open'); break;
        case 'wire':
          s.wire = !s.wire;
          if (s.wire) s.range = s.distance;
          cue(s.wire ? 'arm' : 'back');
          break;
      }
    }

    function updateReadings() {
      const t = now / 1000;
      const sin = Math.sin;
      const spike = s.spike > 0;
      const delta = .6 * sin(t * 1.6) + .4 * sin(t * 3.7);
      const row = s.trace[s.trace.length - 1];
      s.pke = row[0];
      s.maxPke = Math.max(s.maxPke, s.pke);
      s.rank = 1 + [17,36,58,80].filter(v => s.pke >= v).length;
      s.level = ['Quiet','Low','Active','High','Spike'][s.rank - 1];
      s.word = s.scan ? 'Scanning' : s.words[0]?.word || 'Ready';
      s.wordCount = two(s.words.length);
      s.files = two(s.photos.length + s.wavs + s.breaches);
      s.clock = stamp().slice(0,5);
      s.balance = .73 * sin(t * 1.1) + .14 * sin(t * .77);
      s.db = row[1];
      s.dbSpike = Math.max(0, s.db - 37);
      s.vibration = row[2];
      s.peak = Math.max(s.peak, s.vibration);
      s.motion = row[3];
      if (s.tool === 'camera' && !s.captureView) {
        const shot = s.webcam ? Ghost.motion.sample() : Ghost.motion.demo(spike ? (now-s.spike+3500)/1000 : t, spike ? 'motion' : 'still');
        if (shot) {
          s.cameraReading = shot;
          s.motion = shot.level;
          s.cameraLabel = shot.kind === 'dark' ? 'Low light' : shot.kind === 'light' ? 'Light change' :
            s.webcam ? 'Light '+shot.light+'%' : 'Test grid';
          if (now - lastGrid >= 195) {
            if (trail.length === 19) trail.shift();
            trail.push(shot);
            lastGrid = now;
          }
        }
      }
      s.camState = now < warmUntil ? 'Starting' : s.trap ? 'Armed' : 'Monitor';
      s.musicState = s.armAt ? 'Arming in ' + Math.ceil((s.armAt - now) / 1000) + ' s' :
        s.resetAt ? 'Triggered' : s.armed ? 'Armed' : 'Standby';
      s.clipState = ({ idle: s.clip ? 'Clip ready' : 'No clip', record: 'Recording', normal: 'Playing', half: 'Half speed', reverse: 'Reverse' })[s.mode];
      s.clipTimeText = (s.mode === 'idle' ? s.clip : s.progress * tapeDuration / 1000).toFixed(1);
      s.rfChange = row[4].toFixed(1);
      s.rfState = s.rescan ? 'Scanning' : s.rfChange >= 5.5 ? 'RF change' : s.baseline ? 'Locked' : 'Tracking';
      s.power = row[6];
      s.drain = s.power - 2410;
      s.tempDrop = (row[5] - 28.3).toFixed(1);
      s.temp = row[5].toFixed(1);
      const off = s.source === 'off';
      const mag = spike ? 680 : now - tareAt < 14000 ? 0 : 325;
      const axis = (k) => off ? '–' : Math.round(k * mag + delta * 3);
      s.emfX = axis(.59);
      s.emfY = axis(-.34);
      s.emfZ = axis(.86);
      s.cold = off ? '–' : ((spike ? 11.2 : 17.4) + delta * .5).toFixed(1);
      s.warm = off ? '–' : (26.1 + delta * .4).toFixed(1);
      s.distance = off ? '–' : ((spike ? .67 : 2.78) + .03 * delta).toFixed(2);
      if (off) s.range = '–';
      else if (!s.wire) s.range = '2.78';
    }

    function tick(elapsed) {
      now += elapsed;
      if (s.spike && s.spike <= now) s.spike = 0;
      if (s.found && s.found <= now) s.found = 0;
      if (s.panel === 'call' && s.callAt && now >= s.callAt) {
        s.callAt = 0;
        cue('received');
        dirty = true;
      }
      if (s.tool === 'pke' && (!s.panel || s.panel === 'tuner') && !s.captureView) {
        if (s.sweep && now >= nextSweep) startScan();
        if (s.clicks && now >= nextClick) {
          cue('tick');
          nextClick = now + clickPeriods[s.rank - 1];
        }
      }
      if (s.scan) {
        if (now >= s.scan) finishScan();
        else s.freq = 88 + Math.round(200 * (1 - (s.scan - now) / 525)) / 10;
      }
      if (s.rescan && now >= s.rescan) {
        s.rescan = 0;
        generation++;
        s.wifi = 6 + generation * 3 % 5;
        s.ble = 2 + generation * 2 % 3;
        dirty = true;
        cue('mark');
      }
      if (s.mode !== 'idle') {
        s.progress = Math.min(1, (now - tapeStart) / tapeDuration);
        if (s.progress === 1) stopTape();
      }
      if (s.armAt && now >= s.armAt) {
        s.armed = true;
        s.armAt = 0;
        nextEvent = now + 8500;
        cue('arm');
        dirty = true;
      }
      if (s.resetAt && now >= s.resetAt) s.resetAt = 0;
      if (!s.panel && !s.captureView && !s.webcam && (s.armed || s.trap) && now >= nextEvent) {
        testSpike();
        nextEvent = now + 16000;
      }
      if (!s.hold) {
        const end = advance(now, baselineAt, s.spike);
        if (s.spike && s.spike === now + 3500) {
          const forced = Ghost.sample(now / 1000, 1, true, Ghost.portKey(s));
          end.splice(0, end.length, ...forced);
        }
        if (!s.spike && baselineAt === now) {
          end.splice(0, end.length, ...Ghost.sample(now / 1000, 0, false, Ghost.portKey(s)));
        }
      }
      capture.tick(elapsed);
      if (!dirty && now - lastUpdate < (s.scan ? 50 : 85)) return false;
      lastUpdate = now;
      updateReadings();
      if (!s.panel && !s.captureView && s.armed && !s.resetAt && s.vibration >= s.threshold) {
        s.events++;
        s.resetAt = now + 3600;
        s.musicState = 'Triggered';
        cue('chime');
        savePhoto('Music Box');
      }
      if (!s.panel && !s.captureView && s.trap && now >= warmUntil && s.motion >= 20 && now - lastSnap >= 2200) {
        lastSnap = now;
        cue('shutter');
        savePhoto('Trap Cam');
      }
      return true;
    }

    function changes() {
      const result = { dirty, notice };
      dirty = false;
      notice = '';
      return result;
    }

    tick(0);
    return { s, tick, action, changeTool, closePanel, stopTape, changes, cue, capture };
  }

  Ghost.createSession = createSession;
})();
