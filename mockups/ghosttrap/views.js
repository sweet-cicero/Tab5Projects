'use strict';

(() => {
  const { concepts, tools, icon, channels } = Ghost;
  const two = n => String(n).padStart(2, '0');
  const filters = ['Motion trail', 'Motion only', 'Red night', 'Thermal', 'Live view'];
  const field = (key, value = '') => `<span data-field="${key}">${value}</span>`;
  const plot = (type, width, height, name) => `<canvas data-plot="${type}" width="${width}" height="${height}" role="img" aria-label="${name}"></canvas>`;
  const action = (key, label, symbol = '', classes = '', pressed = null, disabled = false) => {
    const [name, value = ''] = key.split(':');
    const title = name === 'help' ? 'Help' : name === 'adjust' ?
      (Number(value)>0?'Add one ':'Subtract one ')+(Math.abs(Number(value))===3600?'hour':'minute') : '';
    return `<button class="pad ${classes}" data-act="${name}" data-value="${value}" ${title?'aria-label="'+title+'"':''}
      ${pressed === null ? '' : 'aria-pressed="' + pressed + '"'} ${disabled ? 'disabled' : ''}>
      ${symbol ? icon(symbol) : ''}<span>${label}</span></button>`;
  };
  const glyph = (name, symbol, label, pressed = null) => `<button class="glyph" data-act="${name}" title="${label}" aria-label="${label}"
    ${pressed === null ? '' : 'aria-pressed="' + pressed + '"'}>${icon(symbol)}</button>`;
  const led = '<i class="status-led" aria-hidden="true"></i>';

  function header(s) {
    const active = tools.find(t => t.id === s.tool);
    const status = s.tool === 'home' ? 'Ready' : s.tool === 'pke' ? (s.hold ? 'Hold' : 'Live') : ({
      evp: 'Stereo input', music: 'Vibration sensor', camera: s.webcam ? 'Camera test' : 'Motion test',
      rf: 'Radio signals', port: 'External sensors',
    })[s.tool];
    return `<header class="system">
      <div class="tool-title">${icon(active.id)}<h2>${s.tool === 'home' ? 'GhostTrap' : active.name}</h2></div>
      <div class="system-tag">${led}${status}</div>
      <div class="system-actions">
        ${!['pke','home'].includes(s.tool) ? action('setup','Capture','rec','quick-capture') : ''}
        <button class="evidence" data-act="sessions">${icon('folder')}Review <b>${two(s.records.length)}</b></button>
        ${action('help','Help','help','help-key')}
        ${glyph('night', s.night ? 'sun' : 'moon', s.night ? 'Return to normal colors' : 'Use red night mode', s.night)}
        ${glyph('lock', s.locked ? 'lock' : 'unlock', s.locked ? 'Unlock orientation' : 'Lock orientation', s.locked)}
      </div>
      <div class="telemetry">
        <span class="charge">${icon('bolt')}USB</span><time data-field="clock">${s.clock}</time>
      </div>
    </header>`;
  }

  function toolNav(s) {
    return `<nav class="gear" aria-label="Ghost hunting tools">
      ${tools.map((t, i) => `<button data-act="tool" data-value="${t.id}" aria-current="${s.tool === t.id ? 'page' : 'false'}">
        ${icon(t.id)}<span>${t.name}</span><small>${two(i + 1)}</small>
      </button>`).join('')}
    </nav>`;
  }

  function controls(s) {
    return `<div class="pke-actions">
      ${action('hold', s.hold ? 'Resume' : 'Hold',s.hold ? 'play' : 'pause','',s.hold)}
      ${action('zero','Zero','zero')}
      ${action('spike','Test spike','bolt')}
      ${action('clicks','Geiger','sound','',s.clicks)}
      ${action('tuner','Spirit box','radio')}
      ${action('setup','Capture','rec','primary capture-key')}
    </div>`;
  }

  function sensors(s) {
    return `<div class="sensor-bank">${channels.map((c,i) => {
      const plotType = s.design === 3 ? 'channel' : s.design === 0 ? 'spark' : 'bar';
      return `<button class="sensor-row" style="--channel:${c.color}" data-act="tool" data-value="${c.tool}">
        <span class="sensor-label">${icon(c.icon)}${c.name}</span>
        <span class="sensor-reading">${field(c.field)}<small>${c.unit}</small></span>
        ${plot(plotType + i, plotType === 'channel' ? 680 : 260, plotType === 'channel' ? 99 : 52, c.name + ' level')}
      </button>`;
    }).join('')}</div>`;
  }

  function result(s) {
    return `<div class="readout">
      <div class="meter-label">${led}${s.hold ? 'Hold' : 'Signal level'}</div>
      <div class="big-reading">${field('pke')}<small>/ 100</small></div>
      <div class="segments" aria-hidden="true">${'<i></i>'.repeat(5)}</div>
      <div class="meter-status">${field('level')}<span>Peak <b>${field('maxPke')}</b></span></div>
    </div>`;
  }

  function scope(s) {
    return `<div class="meter-face scope">
      ${result(s)}
      <div class="scope-trace">
        <div class="trace-title"><span>${icon('trend')}Signal history</span><span>8 s</span></div>
        ${plot('scope',888,260,'PKE level over eight seconds')}
      </div>
      ${sensors(s)}${controls(s)}
    </div>`;
  }

  function arc(s) {
    return `      <div class="arc">
        ${plot('dial',550,510,'Current PKE level and peak on a scale from zero to 100')}
        <div class="dial-center"><span>${s.hold ? 'Hold' : 'PKE'}</span>${field('pke')}${field('level')}</div>
        <div class="dial-peak">${icon('peak')}Peak <b>${field('maxPke')}</b></div>
      </div>`;
  }

  function dial(s) {
    return `<div class="meter-face dial">
      ${arc(s)}
      <div class="dial-inputs"><div class="trace-title">Sensor levels</div>${sensors(s)}</div>
      ${controls(s)}
    </div>`;
  }

  function digitalPanel(s) {
    return `      <div class="meter-display">
        <div class="digital-header"><b>${s.hold ? 'Hold' : 'PKE level'}</b><span>${field('level')}</span></div>
        <div class="digital-score">${field('digits')}<div><span>Peak</span>${field('maxPke')}<small>/ 100</small></div></div>
        ${plot('scale',534,92,'PKE scale and maximum level')}
      </div>`;
  }

  function fieldMeter(s) {
    return `<div class="meter-face digital">
      ${digitalPanel(s)}${sensors(s)}${controls(s)}
    </div>`;
  }

  function traces(s) {
    return `<div class="meter-face traces">
      <div class="traces-left">
        <div class="trace-title"><span>${icon('trend')}Sensor history</span><span>8 s</span></div>
        ${sensors(s)}
      </div>
      <div class="combined">${result(s)}${plot('scope',318,104,'Combined PKE level')}</div>
      ${controls(s)}
    </div>`;
  }

  function tuner(s) {
    return `<section class="overlay tuner-panel" role="dialog" aria-label="Spirit box">
      <div class="overlay-body">
        <div class="overlay-heading"><h3>${icon('radio')}Spirit box</h3>${action('help','Help','help','help-key')}${action('close','Close','close')}</div>
        <div class="tuner-controls">
          <div class="frequency">${glyph('down','left','Decrease frequency')}${field('lcd')}<span>MHz</span>${glyph('up','right','Increase frequency')}</div>
          <div class="band"><i data-pointer></i></div>
          <div class="band-values"><span>88</span><span>92</span><span>96</span><span>100</span><span>104</span><span>108</span></div>
          ${plot('wave',914,90,'Tuner signal')}
          <div class="word-line">
            <span class="word-label">${icon('radioWaves')}Last word</span>
            <strong data-field="word"></strong>
            <button data-act="log">${icon('log')}Word log${field('wordCount')}</button>
          </div>
          <div class="pair">${action('sweep','Auto sweep','sweep','',s.sweep)}${action('scan','Scan word','scan','primary')}</div>
          <p>The spirit box selects words from a list. Capture excludes these words.</p>
        </div>
      </div>
    </section>`;
  }

  function monitor(s) {
    const bank = sensors(s);
    const small = `<div class="home-plot">
      <div class="trace-title"><span>${icon('trend')}Signal history</span><span>${field('pke')} / 100</span></div>
      ${plot('scope',888,260,'PKE over eight seconds')}
    </div>`;
    const graphs = [
      () => `<div class="home-meters scope">${small}${bank}</div>`,
      () => `<div class="home-meters dial">${arc(s)}${bank}</div>`,
      () => `<div class="home-meters digital">${digitalPanel(s)}${bank}</div>`,
      () => `<div class="home-meters traces">
        <div class="trace-title"><span>${icon('trend')}Sensor activity</span><span>8 s</span></div>
        ${bank}
      </div>`,
    ];
    const last = s.records[0];
    return `<div class="home-face">
      <div class="home-left">
        ${graphs[s.design]()}
        <div class="home-stat">
          <span>${icon('bolt')}${field('power')} mW</span><span>${icon('temp')}${field('temp')} °C</span>
          <span>Wi-Fi ${field('wifi')} · BLE ${field('ble')}</span>
          <span>${icon('card')}microSD</span>
        </div>
      </div>
      <div class="arm-panel">
        <div class="section-title">Capture<span>${s.source==='off'?'6 sensors ready':'7 sensors ready'}</span></div>
        <div class="set-display">${s.duration?Ghost.span(s.duration):icon('infinite')+'<span>No timer</span>'}</div>
        ${Ghost.timerSwitch(s)}
        <div class="arm-options">${action('setup','Options','grid')+action('demo','Night demo','moon')}</div>
        ${action('start','Arm all sensors','rec','primary arm-all')}
        <button class="last-run" data-act="${last?'review':'sessions'}" data-value="0">${icon('folder')}
          ${last?`<span>Last capture · ${Ghost.stamp(last,0,'short')}</span><strong>${last.events.length} found</strong>`:'<span>No captures yet</span>'}
          ${icon('right')}
        </button>
      </div>
    </div>`;
  }

  function transport(s) {
    return `<div class="playback">${[['normal','Play 1×','play'],['half','Play 0.5×','play'],['reverse','Reverse','reverse']].map(
      ([mode, name, symbol]) => action('play:' + mode, s.mode === mode ? 'Stop' : name, s.mode === mode ? 'stop' : symbol,
        '', s.mode === mode, !s.clip || s.mode === 'record')).join('')}</div>`;
  }

  function evp(s) {
    const recording = s.mode === 'record';
    return `<div class="instruments sound-lab">
      <div class="instrument-main">
        <div class="lab-title">Stereo waterfall <span>0 – 8 kHz</span></div>
        <div class="waterfall">${plot('waterfall', 712, 276, 'Stereo microphone frequencies over time')}<b>L</b><b>R</b></div>
        <div class="balance"><span>Left</span><div><b data-balance></b></div><span>Right</span></div>
        <div class="mic-status"><strong>${field('db')} dB</strong><span>Spike +${field('dbSpike')} dB</span>${action('headphones', s.headphones ? 'Headphones' : 'Speaker', s.headphones ? 'phones' : 'sound','',s.headphones)}</div>
      </div>
      <div class="instrument-panel">
        <div class="lab-title">EVP recorder<span>16 kHz</span></div>
        <div class="clip-status">${field('clipState')} <b>${field('clipTimeText')} s</b></div>
        ${plot('clip', 480, 92, 'Simulated audio clip and playback position')}
        ${action('record',recording ? 'Stop recording' : 'Record 5 s',recording ? 'stop' : 'rec','primary record', recording)}
        ${transport(s)}
        ${action('boost','Headphone boost','phones','',s.boost,!s.headphones)}
        <p>Recording uses a simulated microphone.</p>
      </div>
    </div>`;
  }

  function music(s) {
    const arming = s.armAt > 0;
    const armed = s.armed || arming;
    return `<div class="instruments seismo">
      <div class="instrument-main">
        <div class="lab-title">Vibration <span>0 – 150 mg</span></div>
        <div class="vibration-plot">${plot('seismo',718,272,'Vibration trace and selected threshold')}</div>
        <div class="metric-row"><span>Now <b>${field('vibration')} mg</b></span><span>Peak <b>${field('peak')} mg</b></span><span>Triggers <b>${field('events')}</b></span></div>
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Trigger <span class="armed-state">${field('musicState')}</span></div>
        <p>Set the tablet on a flat surface. A strong vibration triggers a chime and a photo.</p>
        <div class="thresholds">
          ${[18,45,110].map((n,i) => action('threshold:' + n, ['Light','Medium','Heavy'][i] + '<small>' + n + ' mg</small>', '', '', n === s.threshold)).join('')}
        </div>
        ${action('arm', armed ? (arming ? 'Cancel countdown' : 'Disarm') : 'Arm music box', armed ? 'stop' : 'music','primary',armed)}
        ${action('step','Test step','pke','',null,!s.armed)}
        <div class="pair">${action('chime','Test chime','music')}${action('peak','Reset peak','reset')}</div>
      </div>
    </div>`;
  }

  function feed({ filter, moving, frame }, index = -1) {
    return `<div class="camera-feed filter-${filter}${moving ? ' movement' : ''}" data-photo="${index}" ${frame == null ? '' : 'data-frame="' + frame + '"'}>
      ${filter === 3 ? plot('thermal',320,240,'Thermal test') : plot('motion',640,360,'Changes in image brightness across the frame')}
    </div>`;
  }

  function strip(s, selected = -1) {
    return `<div class="filmstrip">${[0,1,2,3].map(i => {
      const photo = s.photos[i];
      return photo ? `<button data-act="photo" data-value="${i}" aria-pressed="${selected === i}" aria-label="Photo ${i+1}, ${photo.source}, ${photo.time}">
        ${feed(photo, i)}<small>${photo.time}</small></button>` : `<div class="empty-slot">${two(i+1)}</div>`;
    }).join('')}</div>`;
  }

  function camera(s) {
    return `<div class="instruments camera-lab">
      <div class="instrument-main">
        <div class="viewfinder">
          ${feed({ filter: s.filter, moving: s.spike > 0 })}

          <span class="feed-status">${led}${field('camState')}</span>
          <span class="feed-mode">${filters[s.filter]}</span>
          <span class="feed-motion">Motion ${field('motion')}%</span>
          <span class="feed-gain">${field("cameraLabel")}</span>
        </div>
        ${strip(s)}
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Camera filter<span>${two(s.filter + 1)} / 05</span></div>
        <div class="filter-options">${filters.map((f,i) => action('filter:' + i, f, '', '', s.filter === i)).join('')}</div>
        ${action('snap',s.webcam ? 'Keep trail' : 'Save test frame','camera','primary')}
        <div class="pair">${action('motion',s.trap ? 'Disarm' : 'Arm trap', 'mark','',s.trap)}${action('move','Test motion','motion','',null,s.webcam)}</div>
        <div class="pair">${action('webcam',s.webcam ? 'Stop camera' : 'Use camera','camera','',s.webcam)}${action('evidence','Files','folder')}</div>
        <p>${s.webcam ? 'Capture saves change grids and times only.' : s.filter === 3 ? 'Thermal mode uses a simulated Port A sensor.' : 'Use camera starts a local test. The trap triggers at 20% motion.'}</p>
      </div>
    </div>`;
  }

  function rf(s) {
    return `<div class="instruments rf-lab">
      <div class="instrument-main">
        <div class="lab-title">Wi-Fi baseline<span>${field('rfState')}</span></div>
        <div class="radar-plot">
          ${plot('rf',550,305,'Wi-Fi signal change over eight seconds')}
          <div class="rf-counts">Wi-Fi <b>${field('wifi')}</b><br>BLE <b>${field('ble')}</b></div>
          <div class="rf-diff">${field('rfChange')} dB</div>
        </div>
        <div class="pair">${action('baseline', s.baseline ? 'Reset baseline' : 'Lock baseline', 'zero','primary')}
          ${action('antenna', s.external ? 'External MMCX' : 'Internal 3D','radio','',s.external)}</div>
        ${action('rescan', s.rescan ? 'Scanning' : 'Rescan 2.4 GHz', 'sweep','',null,!!s.rescan)}
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Power drain<span>7.9 V</span></div>
        <div class="chart-values"><strong>${field('power')} mW</strong><span>+${field('drain')} mW</span></div>
        ${plot('power',510,106,'Battery power history')}
        <div class="lab-title">Chip temperature<span>BMI270</span></div>
        <div class="chart-values"><strong>${field('temp')} °C</strong><span>${field('tempDrop')} °C</span></div>
        ${plot('temperature',510,106,'Chip temperature history')}
        ${action('spike', 'Test spike','bolt')}
      </div>
    </div>`;
  }

  function port(s) {
    const on = s.source !== 'off';
    const pages = [
      ['Magnetic field', 'emf', 'Three-axis magnetic field',
        `<span>X <b>${field('emfX')}</b></span><span>Y <b>${field('emfY')}</b></span><span>Z <b>${field('emfZ')}</b></span>`,
        action('tare','Zero magnetic field','zero','primary',null,!on)],
      ['Thermal map', 'thermal', 'Thermal map with 32 by 24 cells',
        `<span>Low <b>${field('cold')} °C</b></span><span>High <b>${field('warm')} °C</b></span>`,
        `<div class="pair">${action('overlay','Overlay','grid','',s.overlay,!on)}${action('thermalCam','Trap Cam','camera','primary',null,!on)}</div>`],
      ['Tripwire', 'tripwire', 'Distance scale and baseline',
        `<span>Range <b>${field('distance')} m</b></span><span>Base <b>${field('range')} m</b></span><span>Crossings <b>${field('breaches')}</b></span>`,
        action('wire',s.wire ? 'Disarm tripwire' : 'Arm tripwire','mark','primary',s.wire,!on)],
    ];
    const [title, type, alt, stats, control] = pages[s.module];
    return `<div class="instruments port-lab">
      <div class="instrument-main">
        <div class="lab-title">${title}<span>${['mG','32 × 24','4 m'][s.module]}</span></div>
        <div class="port-display">
          ${plot(type,660,300,alt)}
          ${on ? '' : '<div class="disconnected">No sensor<br><span>Select Bench sim or Connect.</span></div>'}
        </div>
        <div class="metric-row">${stats}</div>
        ${control}
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Grove Port A<span>${['No sensor','Bench sim','Connected'][['off','sim','connected'].indexOf(s.source)]}</span></div>
        <div class="pair">
          ${action('sim','Bench sim','pke','',s.source === 'sim')}
          ${action('connect',s.source === 'connected' ? 'Disconnect' : 'Connect','port','',s.source === 'connected')}
        </div>
        <div class="modules">${['EMF meter','Thermal sensor','Tripwire'].map((label,i) => action('module:' + i,label,['radio','grid','mark'][i],'',s.module === i)).join('')}</div>
        ${action('spike','Test spike','bolt','',null,!on)}
        <p>${s.wire ? 'The tripwire stays active when you switch tools.' : 'Connect simulates an optional sensor.'}</p>
      </div>
    </div>`;
  }

  function archive(s) {
    const photo = s.photos[s.photo];
    const log = s.panel === 'log';
    return `<section class="overlay ${log ? 'log-panel' : 'archive'}" role="dialog" aria-label="${log ? 'Word log' : 'Evidence'}">
      <div class="overlay-body">
        <div class="overlay-heading"><h3>${icon(log ? 'log' : 'folder')}${log ? 'Word log' : 'Evidence'}</h3>
          ${action('help','Help','help','help-key')}${action('close','Close','close')}</div>
        ${log ? `<ol>${s.words.map(w => `<li><time>${w.time}</time><strong>${w.word}</strong><span>${w.freq.toFixed(2)} MHz</span></li>`).join('')}</ol>
          <p>${s.words.length?'The spirit box selects words from a list. The log keeps the last four words.':'No words yet. Open the spirit box. Select Scan word.'}</p>` :
          `<div class="evidence-layout">
            <div class="selected-photo">${photo ? `${feed(photo, s.photo)}
              <div><span>${photo.source}</span><span>${filters[photo.filter]}</span><time>${photo.time}</time></div>` : 'No photos'}</div>
            <div class="media-info">
              <div class="lab-title">Photos<span>${s.photos.length} / 4</span></div>
              ${strip(s,s.photo)}
              <div class="lab-title">EVP clip<span>${s.clip ? s.clipTime : 'No clip'}</span></div>
              ${plot('clip',460,84,'Latest EVP clip')}
              ${transport(s)}
              <div class="file-counts"><span>WAV files <b>${s.wavs}</b></span><span>Tripwire crossings <b>${s.breaches}</b></span></div>
              <p>These tool files clear on reload. Capture stores separate sessions.</p>
            </div>
          </div>`}
      </div>
    </section>`;
  }

  const briefings = {
    home: [
      'Set the tablet on a stable surface. Select Until I stop or Set timer. Select Arm all sensors.',
      'Select Stop and review to finish early. Select a time to see the readings. Select a star to save a finding.',
    ],
    pke: [
      'Set the tablet down. Select Capture. Choose a duration. Select Start capture.',
      'Open Review. Select a session. Select a time to see which sensors changed.',
    ],
    evp: [
      'Watch both microphone traces. The diamond moves toward the louder side.',
      'Select Record 5 s. After the recording stops, select Reverse to hear the clip backward.',
    ],
    music: [
      'Put the tablet on a flat surface. Select Arm music box. Wait three seconds.',
      'Select Test step. The vibration starts the chime. The camera saves a test frame.',
    ],
    camera: [
      'Select Motion only to hide the background. Select Arm trap to watch for movement.',
      'Select Test motion. At 20% motion, the trap saves a change grid. Open Files to see the grid.',
    ],
    rf: [
      'Select Lock baseline. The tablet stores the Wi-Fi signal levels for the room.',
      'Select Test spike. Watch the power and temperature traces. The temperature sensor measures the chip.',
    ],
    port: [
      'Select Bench sim to try the optional sensors. Select Tripwire to check the doorway.',
      'Select Arm tripwire. Select Test spike to simulate a crossing. The tripwire stays active when you change tools.',
    ],
  };

  function call(s) {
    const tool = tools.find(t => t.id === s.tool);
    const calling = s.callAt > 0;
    const line = briefings[s.tool][s.page];
    return `<section class="overlay radio-call ${calling ? 'calling' : 'connected'}" role="dialog" aria-label="Radio call">
      <div class="call-body">
        <div class="call-status">${icon('radio')}<strong>${calling ? 'Incoming call' : 'Channel open'}</strong>
          <span>${s.freq.toFixed(2)} MHz</span>${action('help','Help','help','help-key')}</div>
        <div class="radio-monitor">${plot('receiver',275,276,'Radio guide signal levels')}</div>
        <div class="dispatch">
          <div class="brief-title">${icon(tool.id)}${tool.name}</div>
          ${plot('wave',540,85,'Radio signal trace')}
          <p aria-live="polite">${calling ? 'Connecting…' : line}</p>
        </div>
        <div class="call-controls">
          ${action('close','End call','close')}
          <span>${two(s.page+1)} / 02</span>
          ${s.page ? action('call','Replay','reset','primary') : action('continue','Next','right','primary',null,calling)}
        </div>
      </div>
    </section>`;
  }

  const home = [scope, dial, fieldMeter, traces];
  const labs = { home: monitor, evp, music, camera, rf, port };
  function render(root, s) {
    const concept = concepts[s.design];
    const display = s.captureView ? Ghost.captureScreen(s) : s.tool === 'pke' ? home[s.design](s) : labs[s.tool](s);
    const overlay = s.panel === 'call' ? call(s) : s.panel === 'tuner' ? tuner(s) : s.panel ? archive(s) : '';
    root.className = 'tablet ' + concept.id + (s.portrait ? ' portrait' : '') + (s.night ? ' red' : '');
    root.dataset.tool = s.tool;
    root.style.setProperty('--accent', concept.color);
    root.style.setProperty('--ink', concept.ink);
    root.style.setProperty('--base', concept.base);
    const main = s.captureView ? display : `${header(s)}
      <div class="desk">${toolNav(s)}<div class="workspace">${display}</div></div>`;
    root.innerHTML = `<div class="console${s.captureView ? ' capture-console' : ''}" ${s.panel ? 'inert' : ''}>
      ${main}
    </div>${overlay}<div class="feedback" role="status" hidden></div>`;
    refresh(root, s);
  }

  function refresh(root, s) {
    for (const el of root.querySelectorAll('[data-field]')) {
      const key = el.dataset.field;
      if (key === 'lcd' || key === 'digits') {
        const current = key === 'lcd' ? s.freq.toFixed(2) : String(s.pke).padStart(3,'0');
        if (el.dataset.freq !== current) {
          el.dataset.freq = current;
          el.innerHTML = Ghost.lcd(current);
        }
      } else {
        const value = String(s[key] ?? '');
        if (el.textContent !== value) el.textContent = value;
      }
    }
    const meter = root.querySelector('.segments');
    if (meter) [...meter.children].forEach((el,i) => el.classList.toggle('lit', i < s.rank));
    const pointer = root.querySelector('[data-pointer]');
    if (pointer) pointer.style.left = 5 * (s.freq - 88) + '%';
    const bal = root.querySelector('[data-balance]');
    if (bal) bal.style.left = (50 + 46 * s.balance) + '%';
    root.classList.toggle('spike', s.spike > 0);
    root.classList.toggle('searching', s.scan > 0);
    root.classList.toggle('tuning', s.sweep);
    root.classList.toggle('word-found', s.found > 0);
    root.classList.toggle('recording', s.mode === 'record');
    root.classList.toggle('armed', s.trap || s.armed || s.wire);
    root.querySelector('.viewfinder .camera-feed')?.classList.toggle('movement', s.spike > 0);
  }

  Object.assign(Ghost, { render, refresh, filters, two, action, field, plot, glyph, sensors });
})();
