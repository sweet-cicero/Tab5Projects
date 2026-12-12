'use strict';

(() => {
  const { concepts, tools, icon, image } = Ghost;
  const two = n => String(n).padStart(2, '0');
  const filters = ['Motion glow', 'Motion only', 'Red night', 'Thermal', 'Raw boost'];
  const cut = '<span class="cut" aria-hidden="true"></span>';
  const field = (key, value = '') => `<span data-field="${key}">${value}</span>`;
  const plot = (type, width, height, name) => `<canvas data-plot="${type}" width="${width}" height="${height}" role="img" aria-label="${name}"></canvas>`;
  const action = (key, label, symbol = '', classes = '', pressed = null, disabled = false) => {
    const [name, value = ''] = key.split(':');
    return `<button class="pad ${classes}" data-act="${name}" data-value="${value}"
      ${pressed === null ? '' : 'aria-pressed="' + pressed + '"'} ${disabled ? 'disabled' : ''}>
      ${symbol ? icon(symbol) : ''}<span>${label}</span></button>`;
  };
  const glyph = (name, symbol, label, pressed = null) => `<button class="glyph" data-act="${name}" title="${label}" aria-label="${label}"
    ${pressed === null ? '' : 'aria-pressed="' + pressed + '"'}>${icon(symbol)}</button>`;
  const led = '<i class="status-led" aria-hidden="true"></i>';

  function header(s) {
    const active = tools.find(t => t.id === s.tool);
    const label = s.design === 2 && s.tool === 'pke' ? (s.portrait ? 'Field kit' : 'Field equipment') : active.name;
    const subtitles = {
      pke: ['Frequency monitor', 'Signal survey', 'Inventory', 'Camera monitor'][s.design],
      evp: 'Stereo input', music: 'Vibration sensor', camera: 'Motion sensor', rf: 'Radio signals', port: 'External sensors',
    };
    return `<header class="system">
      <div class="tool-title">${icon(s.design === 2 ? 'case' : active.id)}<h2>${label}</h2></div>
      <div class="system-tag">${subtitles[s.tool]}</div>
      <div class="system-actions">
        <button class="evidence" data-act="evidence">${icon('folder')}Evidence <b data-field="files">${s.files}</b></button>
        ${glyph('night', s.night ? 'sun' : 'moon', s.night ? 'Return to normal colors' : 'Use red night mode', s.night)}
        ${glyph('lock', s.locked ? 'lock' : 'unlock', s.locked ? 'Unlock orientation' : 'Lock orientation', s.locked)}
      </div>
      <div class="telemetry">
        <span class="charge">${icon('battery')}86%</span><time data-field="clock">${s.clock}</time>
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

  function level() {
    return `<div class="pke-level">
      <span class="level-label">PKE</span>
      <div class="segments" aria-hidden="true">${'<i></i>'.repeat(5)}</div>
      <strong data-field="pke"></strong><span class="out-of">/100</span>
    </div>`;
  }

  function controls(s) {
    const toggle = (name, label, value) => action(name,
      label + '<i class="toggle" aria-hidden="true"></i>', '', 'switch', value);
    return `<div class="pke-actions">
      ${toggle('sweep', 'Auto sweep', s.sweep)}
      ${toggle('clicks', 'Geiger', s.clicks)}
      ${action('zero', 'Zero baseline', 'zero')}
      ${action('spike', 'Test spike', 'bolt')}
      ${action('scan', 'Scan word', 'scan', 'primary')}
    </div>`;
  }

  function word(s) {
    return `<div class="word-line">
      <span class="word-label">${icon('radioWaves')}Last word</span>
      <strong data-field="word">${s.words[0].word}</strong>
      <button data-act="log">${icon('log')}Word log<span data-field="wordCount">${two(s.words.length)}</span></button>
    </div>`;
  }

  function portrait(src, alt, title) {
    const response = src === 'operator' ? `<img class="response" src="${image('response')}" alt="" draggable="false">` : '';
    return `<figure class="contact ${src}">
      <div class="crt"><img src="${image(src)}" alt="${alt}" draggable="false">${response}<i></i></div>
      <figcaption><span>${title}</span>${icon(src === 'operator' ? 'phones' : 'signal')}</figcaption>
    </figure>`;
  }

  function radio(s) {
    return `<div class="radio-face">
      <div class="radio-unit">
        ${portrait('operator', 'Radio operator with a headset', 'Operator')}
        <div class="tuner">
          <div class="tuner-title"><i></i>${icon('radio')}Spirit box<i></i></div>
          <div class="frequency">
            ${glyph('down', 'left', 'Decrease the frequency')}
            <div class="readout" data-field="lcd">${Ghost.lcd(s.freq.toFixed(2))}</div><span>MHz</span>
            ${glyph('up', 'right', 'Increase the frequency')}
          </div>
          <div class="ruler"><i data-pointer></i><div>${[88,92,96,100,104,108].map(n => '<span>' + n + '</span>').join('')}</div></div>
          <div class="scope">${plot('wave', 540, 94, 'Radio signal trace')}</div>
          ${level()}
        </div>
        ${portrait('specter', 'Illustration of the unknown caller', 'Unknown')}
      </div>
      ${word(s)}
      ${controls(s)}
    </div>`;
  }

  const contacts = [
    ['Radio', 'rfChange', 'dB'], ['Vibration', 'vibration', 'mg'], ['Sound', 'db', 'dB'],
  ];

  function radar(s) {
    const focus = contacts[s.marker];
    return `<div class="radar-face">
      <div class="floor-plan">
        ${plot('map', 620, 620, 'Illustrative floor plan with three signal markers')}
        <div class="north">N</div>
        <div class="map-scale">Floor 02<br>East wing</div>
        <div class="map-label">Simulated positions</div>
        ${contacts.map(([name], i) => `<button class="map-point pt${i}" data-act="marker" data-value="${i}" aria-pressed="${i === s.marker}"><i></i>${name}</button>`).join('')}
      </div>
      <div class="radar-data">
        <div class="signal-focus">
          <span>${icon('mark')}${focus[0]}</span>
          <strong>${field(focus[1])}<small>${focus[2]}</small></strong>
          ${plot('wave', 340, 67, 'Selected signal')}
        </div>
        ${level()}
        ${word(s)}
        ${controls(s)}
      </div>
    </div>`;
  }

  function kit(s) {
    return `<div class="kit-face">
      <div class="kit-sheet">
        <div class="kit-id">${cut}GT / 01</div>
        <img src="${image('device')}" alt="Analog PKE meter" draggable="false">
        <div class="kit-spec">
          <h3>PKE<br>meter</h3>
          <div class="kit-score">${field('pke')}<small>/100</small></div>
          ${level()}
          <span class="kit-condition">${led}${field('level')}</span>
        </div>
        <div class="kit-barcode" aria-hidden="true"></div>
      </div>
      <div class="kit-controls">${word(s)}${controls(s)}</div>
    </div>`;
  }

  function reticle() {
    return '<div class="reticle" aria-hidden="true"><i></i><i></i></div>';
  }

  function watch(s) {
    return `<div class="watch-face">
      <div class="watch-track">
        <div class="watch-info">${led}Cam 01<span>Raw boost</span></div>
        <div class="watch-readout">${icon('pke')}PKE <strong>${field('pke')}</strong></div>
        ${level()}
        ${plot('wave', 375, 75, 'PKE signal trace')}
      </div>
      <div class="motion-spot"></div><div class="focus-lines" aria-hidden="true"></div>${reticle()}
      <div class="watch-capture">${action('snap','Take photo','camera')}</div>
      <div class="watch-bottom">${word(s)}${controls(s)}</div>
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

  function feed({ filter, moving, frame }) {
    return `<div class="camera-feed filter-${filter}${moving ? ' movement' : ''}" ${frame == null ? '' : 'data-frame="' + frame + '"'}>
      <div class="picture"></div>
      ${filter === 3 ? plot('thermal',320,240,'Simulated thermal overlay') : ''}
      <div class="motion-spot"></div>
    </div>`;
  }

  function strip(s, selected = -1) {
    return `<div class="filmstrip">${[0,1,2,3].map(i => {
      const photo = s.photos[i];
      return photo ? `<button data-act="photo" data-value="${i}" aria-pressed="${selected === i}" aria-label="Photo ${i+1}, ${photo.source}, ${photo.time}">
        ${feed(photo)}<small>${photo.time}</small></button>` : `<div class="empty-slot">${two(i+1)}</div>`;
    }).join('')}</div>`;
  }

  function camera(s) {
    return `<div class="instruments camera-lab">
      <div class="instrument-main">
        <div class="viewfinder">
          ${feed({ filter: s.filter, moving: s.spike > 0 })}
          ${reticle()}
          <span class="feed-status">${led}${field('camState')}</span>
          <span class="feed-mode">${filters[s.filter]}</span>
          <span class="feed-motion">Motion ${field('motion')}%</span>
          <span class="feed-gain">63× gain</span>
        </div>
        ${strip(s)}
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Camera filter<span>${two(s.filter + 1)} / 05</span></div>
        <div class="filter-options">${filters.map((f,i) => action('filter:' + i, f, '', '', s.filter === i)).join('')}</div>
        ${action('snap', 'Take photo','camera','primary')}
        <div class="pair">${action('motion',s.trap ? 'Disarm' : 'Arm trap', 'mark','',s.trap)}${action('move','Test motion','pke')}</div>
        <p>${s.filter === 3 ? 'The thermal view simulates a Port A sensor.' : 'The armed camera takes a photo at 20% motion.'}</p>
      </div>
    </div>`;
  }

  function rf(s) {
    return `<div class="instruments rf-lab">
      <div class="instrument-main">
        <div class="lab-title">Wi-Fi baseline<span>${field('rfState')}</span></div>
        <div class="radar-plot">
          ${plot('rf',550,305,'Simulated Wi-Fi and Bluetooth contacts')}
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
      ['Tripwire', 'tripwire', 'Doorway and distance sensor',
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
          ${action('close','Close','close')}</div>
        ${log ? `<ol>${s.words.map(w => `<li><time>${w.time}</time><strong>${w.word}</strong><span>${w.freq.toFixed(2)} MHz</span></li>`).join('')}</ol>
          <p>The spirit box selects words from a list. The log keeps the last four words.</p>` :
          `<div class="evidence-layout">
            <div class="selected-photo">${photo ? `${feed(photo)}
              <div><span>${photo.source}</span><span>${filters[photo.filter]}</span><time>${photo.time}</time></div>` : 'No photos'}</div>
            <div class="media-info">
              <div class="lab-title">Photos<span>${s.photos.length} / 4</span></div>
              ${strip(s,s.photo)}
              <div class="lab-title">EVP clip<span>${s.clip ? s.clipTime : 'No clip'}</span></div>
              ${plot('clip',460,84,'Latest EVP clip')}
              ${transport(s)}
              <div class="file-counts"><span>WAV files <b>${s.wavs}</b></span><span>Tripwire crossings <b>${s.breaches}</b></span></div>
              <p>Simulated microSD. Reloading clears new evidence.</p>
            </div>
          </div>`}
      </div>
    </section>`;
  }

  const briefings = {
    pke: [
      'The meter combines several sensors. Select Test spike to check all five lights.',
      'Select Scan word to tune the spirit box. The word log keeps the last four results.',
    ],
    evp: [
      'Watch both microphone traces. The diamond moves toward the louder side.',
      'Select Record 5 s. After the recording stops, select Reverse to hear the clip backward.',
    ],
    music: [
      'Put the tablet on a flat surface. Select Arm music box. Wait three seconds.',
      'Select Test step. The vibration starts the chime. The camera saves a photo.',
    ],
    camera: [
      'Select Motion only to hide the background. Select Arm trap to watch for movement.',
      'Select Test motion. When motion reaches 20%, the camera saves a photo. Open Evidence to see the photo.',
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
          <span>${s.freq.toFixed(2)} MHz</span></div>
        ${portrait('operator', 'Radio operator with a headset', 'Operator')}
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

  const home = [radio, radar, kit, watch];
  const labs = { evp, music, camera, rf, port };
  function render(root, s) {
    const concept = concepts[s.design];
    const display = s.tool === 'pke' ? home[s.design](s) : labs[s.tool](s);
    const overlay = s.panel === 'call' ? call(s) : s.panel ? archive(s) : '';
    root.className = 'tablet ' + concept.id + (s.portrait ? ' portrait' : '') + (s.night ? ' red' : '');
    root.dataset.tool = s.tool;
    root.style.setProperty('--accent', concept.color);
    root.style.setProperty('--ink', concept.ink);
    root.style.setProperty('--base', concept.base);
    root.innerHTML = `<div class="console" ${s.panel ? 'inert' : ''}>
      ${header(s)}
      <div class="desk">${toolNav(s)}<div class="workspace">${display}</div></div>
    </div>${overlay}<div class="feedback" role="status" hidden></div>`;
    refresh(root, s);
  }

  function refresh(root, s) {
    for (const el of root.querySelectorAll('[data-field]')) {
      const key = el.dataset.field;
      if (key === 'lcd') {
        const current = s.freq.toFixed(2);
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

  Object.assign(Ghost, { render, refresh, filters, two });
})();
