'use strict';

(() => {
  const { concepts, tools, icon, channels } = Ghost;
  const two = n => String(n).padStart(2, '0');
  const filters = ['Motion trail', 'Motion only', 'Red night', 'Thermal', 'Live view'];
  const field = (key, value = '') => `<span data-field="${key}">${value}</span>`;
  const plot = (type, width, height, name) => `<canvas data-plot="${type}" width="${width}" height="${height}" role="img" aria-label="${name}"></canvas>`;
  const action = (key, label, symbol = '', classes = '', pressed = null, disabled = false) => {
    const colon = key.indexOf(':');
    const name = colon < 0 ? key : key.slice(0, colon);
    const value = colon < 0 ? '' : key.slice(colon + 1);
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
      rf: 'Radio signals', port: 'Optional add-ons',
    })[s.tool];
    return `<header class="system">
      <div class="tool-title">${icon(active.id)}<h2>${s.tool === 'home' ? 'GhostTrap' : active.name}</h2></div>
      <div class="system-tag">${led}${status}</div>
      <div class="system-actions">
        ${s.tool === 'home' ? '<button class="pad how-key" data-act="guide" aria-haspopup="dialog">How to use</button>' : ''}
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
    const optText = (s.saveMotion ? 'Motion frames ON' : 'Motion frames OFF') +
      (s.saveFrames ? ' + photos' : '') + (s.saveAudio ? ' + sound' : '');
    return `<div class="home-face">
      <div class="home-left">
        ${graphs[s.design]()}
        <div class="home-stat">
          <span>${icon('bolt')}${field('power')} mW</span><span>${icon('temp')}${field('temp')} °C</span>
          <span>Wi-Fi ${field('wifi')} · BLE ${field('ble')}</span>
          <span>${icon('card')}${s.storage ? 'Card ready' : 'Check card'}</span>
        </div>
      </div>
      <div class="arm-panel">
        <div class="section-title">Capture<span>${s.storage ? 'Card ready' : 'Memory only'} · ${s.source === 'off' ? '4 built-in sensors' : '4 built-in + optional Port A'}</span></div>
        <div class="set-display">${s.duration ? Ghost.span(s.duration) : icon('infinite') + '<span>No timer</span>'}</div>
        <div class="options-summary">${optText}</div>
        ${Ghost.timerSwitch(s)}
        <div class="arm-options">${action('setup', 'Options', 'grid') + action('limits', 'Alert limits', 'pke')}</div>
        ${action('start', 'Arm all sensors', 'rec', 'primary arm-all')}
        <div class="home-links">
          <button class="last-run" data-act="${last ? 'review' : 'sessions'}" data-value="0">${icon('folder')}
            ${last ? `<span>Last capture · ${Ghost.stamp(last, 0, 'short')}</span><strong>${last.events.length} found</strong>` : '<span>No captures yet</span>'}
            ${icon('right')}
          </button>
          ${action('testSensors', '1 min test', 'clock', 'test-key')}
        </div>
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
          <span class="feed-mode">${s.webcam && !s.filter ? 'Camera + trails' : filters[s.filter]}</span>
          <span class="feed-motion">Motion ${field('motion')}%</span>
          <span class="feed-gain">${field("cameraLabel")}</span>
        </div>
        ${strip(s)}
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Camera filter<span>${two(s.filter + 1)} / 05</span></div>
        <div class="filter-options">${filters.map((f,i) => action('filter:' + i, f, '', '', s.filter === i, s.webcam ? i===3 : i===4)).join('')}</div>
        ${action('snap',s.webcam ? 'Keep trail' : 'Save test frame','camera','primary')}
        <div class="pair">${action('motion',s.trap ? 'Disarm' : 'Arm trap', 'mark','',s.trap)}${action('move','Test motion','motion','',null,s.webcam)}</div>
        <div class="pair">${action('webcam',s.webcam ? 'Stop camera' : 'Use camera','camera','',s.webcam)}${action('evidence','Files','folder')}</div>
        <p>${s.webcam ? 'Tap Capture for color motion replay. Keep trail saves a grid only.' : s.filter === 3 ? 'Thermal mode previews heat with Bench sim (or an optional Port A U016 add-on).' : 'This grid is a practice preview. Tap Use camera for live video and glowing trails!'}</p>
      </div>
    </div>`;
  }

  function rfBadge(item, locked) {
    if (!locked) return '';
    if (item.isNew) return '<span class="rf-badge new">NEW</span>';
    const d = item.delta;
    const cls = Math.abs(d) >= 6 ? 'high' : Math.abs(d) >= 3 ? 'mid' : 'calm';
    return `<span class="rf-badge ${cls}">${d === 0 ? '0 dB' : (d > 0 ? '+' : '') + d + ' dB'}</span>`;
  }

  const esc = str => String(str ?? '').replace(/[&<>"]/g, ch => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' })[ch]);

  function rfRows(s, ble) {
    const items = (ble ? s.bleList : s.wifiList).slice(0, 6);
    return items.map((item, i) => {
      const pct = Math.max(0, Math.min(100, Math.round((item.rssi + 100) / 70 * 100)));
      const col1 = ble
        ? `<strong>${esc(item.name)}</strong><small>${esc(item.sub)}</small>`
        : `<strong>${esc(item.ssid)}</strong>`;
      const col2 = ble
        ? `<b>${esc(item.distText)}</b>`
        : `<b>Ch ${item.ch}</b><small>${esc(item.auth)}</small>`;
      return `<div class="rf-row${ble ? ' ble' : ''}" data-rf-row="${i}">
        <div class="rf-name">${col1}</div>
        <div class="rf-meta">${col2}</div>
        <div class="rf-bar"><i style="width:${pct}%"></i></div>
        <div class="rf-dbm">${item.rssi} dBm</div>
        <div class="rf-change">${rfBadge(item, s.baseline)}</div>
      </div>`;
    }).join('');
  }

  function rf(s) {
    const tab = s.rfTab || 'traces';
    const body = tab === 'traces' ? `
        <div class="radar-plot rf-traces">
          <div class="rf-sub wifi">
            <div class="rf-sub-head">
              <div><span class="rf-sub-title">Wi-Fi signal change</span><span class="rf-sub-val">${field('rfChange')} dB</span></div>
              <div class="rf-sub-right"><span><b>${field('wifi')}</b> APs <em class="rf-new">${field('wifiNewText')}</em></span><small>${field('wifiDetail')}</small></div>
            </div>
            <div class="rf-canvas-box">${plot('rf',550,122,'Wi-Fi signal change over eight seconds')}</div>
          </div>
          <div class="rf-sub ble">
            <div class="rf-sub-head">
              <div><span class="rf-sub-title">BLE signal change</span><span class="rf-sub-val">${field('bleChange')} dB</span></div>
              <div class="rf-sub-right"><span><b>${field('ble')}</b> BLE <em class="rf-new">${field('bleNewText')}</em></span><small>${field('bleDetail')}</small></div>
            </div>
            <div class="rf-canvas-box">${plot('ble',550,122,'BLE signal change over eight seconds')}</div>
          </div>
        </div>` : `
        <div class="rf-table-wrap" data-rf-list="${tab}">
          <div class="rf-table-head">
            <span>${tab === 'ble' ? 'Device (closest first)' : 'Network (strongest first)'}</span>
            <span>${tab === 'ble' ? 'Distance' : 'Ch / Lock'}</span>
            <span>Signal</span><span>dBm</span><span>Change</span>
          </div>
          <div class="rf-table-body">${rfRows(s, tab === 'ble')}</div>
        </div>`;
    return `<div class="instruments rf-lab">
      <div class="instrument-main">
        <div class="lab-title">RF &amp; Drain<span>${field('rfState')}</span></div>
        <div class="rf-tabs" role="tablist" aria-label="Radio view">
          ${[['traces','Traces'],['wifi','Wi-Fi'],['ble','BLE']].map(([id, label]) =>
            action('rfTab:' + id, label, '', 'rf-tab' + (id === 'ble' ? ' ble-tab' : ''), tab === id)
          ).join('')}
        </div>
        ${body}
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
          ${on ? '' : '<div class="disconnected">Optional Port A empty<br><span>No add-on needed! Tap Bench sim to try it.</span></div>'}
        </div>
        <div class="metric-row">${stats}</div>
        ${control}
      </div>
      <div class="instrument-panel">
        <div class="lab-title">Optional Port A<span>${['Empty (optional)','Bench sim','Optional add-on'][['off','sim','connected'].indexOf(s.source)]}</span></div>
        <div class="pair">
          ${action('sim','Bench sim','pke','',s.source === 'sim')}
          ${action('connect',s.source === 'connected' ? 'Disconnect' : 'Connect','port','',s.source === 'connected')}
        </div>
        <div class="modules">${['EMF meter','Thermal sensor','Tripwire'].map((label,i) => action('module:' + i,label,['radio','grid','mark'][i],'',s.module === i)).join('')}</div>
        ${action('spike','Test spike','bolt','',null,!on)}
        <p>${s.wire ? 'The optional tripwire stays armed while you check other tools.' : 'Port A add-on sensors are optional! Tap Bench sim to practice anytime.'}</p>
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

  const home = [scope, dial, fieldMeter, traces];
  const labs = { home: monitor, evp, music, camera, rf, port };
  function render(root, s) {
    const concept = concepts[s.design];
    const display = s.captureView ? Ghost.captureScreen(s) : s.tool === 'pke' ? home[s.design](s) : labs[s.tool](s);
    const overlay = s.panel === 'tuner' ? tuner(s) : s.panel ? archive(s) : '';
    root.className = 'tablet ' + concept.id + (s.portrait ? ' portrait' : '') + (s.night ? ' red' : '');
    root.dataset.tool = s.tool;
    root.style.setProperty('--accent', concept.color);
    root.style.setProperty('--ink', concept.ink);
    root.style.setProperty('--base', concept.base);
    const main = s.captureView ? display : `${header(s)}
      <div class="desk">${toolNav(s)}<div class="workspace">${display}</div></div>`;
    const toast = root.querySelector?.('.feedback');
    const keepToast = Boolean(toast && !toast.hidden && root.append);
    root.innerHTML = `<div class="console${s.captureView ? ' capture-console' : ''}" ${s.panel ? 'inert' : ''}>
      ${main}
    </div>${overlay}${keepToast ? '' : '<div class="feedback" role="status" hidden></div>'}`;
    if (keepToast) root.append(toast);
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
    const rfListEl = root.querySelector('[data-rf-list]');
    if (rfListEl) {
      const ble = rfListEl.dataset.rfList === 'ble';
      const body = rfListEl.querySelector('.rf-table-body');
      if (body) body.innerHTML = rfRows(s, ble);
    }
  }

  Object.assign(Ghost, { render, refresh, filters, two, action, field, plot, glyph, sensors });
})();
