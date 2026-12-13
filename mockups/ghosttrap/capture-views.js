'use strict';

(() => {
  const { action, icon, field, plot, sensors, channels, stamp, span, matching, two, ports } = Ghost;
  const status = r => ({ interrupted: 'Interrupted', complete: 'Complete', stopped: 'Stopped', running: 'Running' })[r.status];
  const durationLabel = d => d % 3600 ? d / 60 + ' min' : d / 3600 + ' h';
  const timerSwitch = s => `<div class="timer-switch">
    ${action('unlimited','Until I stop','infinite','',!s.duration)}
    ${action('timer',s.duration?span(s.duration).slice(0,5):'Set timer','clock','',!!s.duration)}
  </div>`;
  const recordingTime = r => r.duration ?
    `<progress value="${Ghost.elapsed(r)}" max="${r.duration}" aria-label="Capture progress"></progress>` :
    `<div class="open-ended"><b></b></div>`;
  const name = (id,run) => channels.find(c => c.id === id)?.name || ports[run.port][0];
  const sourceNames = (event,run) => event.sources.map(k => name(k,run)).join(' + ');
  const check = (a,b,c='tick') => `<div class="check-line">${icon(c)}<span>${a}</span><b>${b}</b></div>`;
  const home = () => action('home','Tools','pke');
  const header = (title, symbol, label, controls) => `<header class="capture-title">
    <h2>${icon(symbol)}${title}</h2><span class="capture-tag">${label}</span>
    <div>${action('help','Help','help','help-key')}${controls}</div></header>`;
  const back = () => action('return','Findings','left');
  const storage = s => s.storage ? 'Browser storage' : 'Memory only';
  const portName = s => ports[Ghost.portKey(s)][0];
  const sourceList = s => [
    ...channels.map(c => [c.icon,c.name]), ['bolt','Power'], ['temp','Chip temp'],
    ...(s.source === 'off' ? [] : [['port',portName(s)]]),
  ];
  const test = (s,r) => s.unsaved.has(r.id) ? 'Memory only' : r.camera ? 'Local camera' : r.demo ? 'Demo' : 'Simulation';
  const crossesDay = r => stamp(r,0,'date')!==stamp(r,r.elapsed,'date');
  const range = r => `${stamp(r,0,'date')} · ${stamp(r,0,'short')} – ${crossesDay(r)?stamp(r,r.elapsed,'date')+' · ':''}${stamp(r,r.elapsed,'short')}`;
  const indicator = value => `<span class="option-state">${value?'On':'Off'}</span>`;
  const row = (key,label,symbol,on) => action(key,label+indicator(on),symbol,'capture-option',on);
  const intro = (title,text) => `<div class="empty-copy"><h3>${title}</h3><p>${text}</p></div>`;
  const fraction = (r,t) => Math.max(0,Math.min(1,t/Math.max(1,r.elapsed-1)));

  function timer(s) {
    const adjust = (step,label,num) => `<div class="timer-unit">
      <span>${label}</span>
      ${action('adjust:'+step,'','more','',null,s.draft>=86400)}
      <b>${two(num)}</b>
      ${action('adjust:-'+step,'','less','',null,s.draft<=60)}
    </div>`;
    return `${header('Set timer','clock','1 min to 24 h',action('cancelTime','Cancel','close'))}
      <section class="timer-picker">
        <div class="timer-value">
          ${adjust(3600,'Hours',Math.floor(s.draft/3600))}
          <b>:</b>
          ${adjust(60,'Minutes',s.draft/60%60)}
        </div>
        <div class="durations">${Ghost.durations.map(v=>action('duration:'+v,durationLabel(v),'','',v===s.draft)).join('')}</div>
        <p>Capture stops when the timer reaches zero. You can stop early.</p>
      </section>
      <footer class="capture-buttons">${action('setTime','Use timer · '+span(s.draft).slice(0,5),'tick','primary')}</footer>`;
  }

  function cameraSetup(s) {
    return `${header('Camera capture','camera','Local camera',action('home','Cancel','close'))}
      <div class="capture-setup camera-setup">
        <div class="setup-main">
          <div class="section-title">Duration</div>
          ${timerSwitch(s)}
          <div class="section-title">Motion trigger<span>Changed area</span></div>
          <div class="durations sensitivity">${[5,10,20].map(v=>action('sensitivity:'+v,v+'%','','',v===s.cameraThreshold)).join('')}</div>
          <div class="camera-options">
            ${row('motionFrames','Save motion frames','camera',s.saveMotion)}
            ${row('dim','Auto dim','moon',s.dim)}
          </div>
          <p>Ask everyone in the area before you start. Keep this tab visible and the device awake. If you leave the tab, Capture stops.</p>
        </div>
        <aside class="setup-status">
          <div class="section-title">Local camera</div>
          ${check('Color images',s.saveMotion?'Memory only':'Off','camera')}
          ${check('Microphone','Off','muted')}
          ${check('Saved log','Levels and grids','motion')}
          <p>${s.saveMotion
            ? 'Keep images from 2 s before motion through 2 quiet seconds. This tab holds up to 8 replays (30 MB). Reloading clears the images.'
            : 'The camera shows live video. Capture keeps no camera images.'}</p>
          <p>${s.storage?'The first 100 findings include grids.':'Storage is unavailable. Export before you leave.'} Export excludes camera images.</p>
        </aside>
      </div>
      <footer class="capture-buttons">${action('start','Start camera capture','rec','primary')}</footer>`;
  }

  function setup(s) {
    if (s.webcam) return cameraSetup(s);
    const inputs = sourceList(s);
    const estimate = (7.3728*(s.duration||28800)/28800 + (s.saveAudio?16.0044:0) + (s.saveFrames?69.1254:0)).toFixed(1);
    return `${header('Capture','rec','Setup',home())}
      <div class="capture-setup">
        <div class="setup-main">
          <div class="section-title">Duration</div>
          ${timerSwitch(s)}
          <div class="section-title">Active sensors<span>${two(inputs.length)}</span></div>
          <div class="inputs">${inputs.map(([symbol,title])=>`<span>${icon(symbol)}${title}</span>`).join('')}</div>
          <div class="section-title">Options<span>Silent during capture</span></div>
          <div class="capture-options">
            ${row('audio','Save sound clips','radioWaves',s.saveAudio)}
            ${row('frames','Save images','camera',s.saveFrames)}
            ${row('dim','Auto dim','moon',s.dim)}
          </div>
          <p class="option-help">${s.saveAudio
            ? 'Review can play a 5 s test clip for each of the first 100 findings.'
            : 'Capture saves sound levels only. Turn on Save sound clips for playback.'}</p>
        </div>
        <aside class="setup-status">
          <div class="section-title">Tab5 checks<span>Simulation</span></div>
          ${check('USB power','Ready','bolt')}
          ${check('Clock',field('clock'),'clock')}
          ${check('microSD','Ready','card')}
          ${check('Port A',s.source === 'off' ? 'No sensor' : portName(s),'port')}
          <div class="space-check"><strong>${estimate} MB</strong><span>${s.duration?'Estimate for':'8 h with'} 100 findings</span></div>
          <p>${s.storage ? 'This browser saves your switch settings and simulated sessions. Ask before you record anyone on the tablet.' : 'Browser storage is unavailable. Export before you close the page.'}</p>
        </aside>
      </div>
      <footer class="capture-buttons">${action('demo','Night demo · 8 h','sweep')+action('start','Start capture','rec','primary')}</footer>`;
  }

  function live(s) {
    const r = s.run;
    const group = s.records.slice(0,r.part || 1);
    const n = group.reduce((total,part) => total+part.events.length,0);
    const recent = group.find(part=>part.events.length);
    if (s.asleep) return `<button class="dim-screen" data-act="wake">
      <span>${icon('rec')}Capture</span><b>${span(Ghost.elapsed(r))}</b><span>Tap to wake</span>
    </button>${action('help','Help','help','help-key dim-help')}`;
    if (r.camera) return `${header('Capturing','rec','Local camera',action('sleep','Dim screen','moon'))}
      <div class="frame-body camera-active">
        <div class="frame-grid">${plot('log-live',768,432,'Local camera with motion trails')}</div>
        <div class="live-summary">
          <div class="section-title">Local camera<span>${field('liveStatus')}</span></div>
          <strong>${span(Ghost.elapsed(r))}</strong>
          ${recordingTime(r)}
          <span class="live-time">${r.duration?span(r.duration-Ghost.elapsed(r))+' left':'Until I stop'}</span>
          ${check('Changed area',field('localArea'),'motion')}
          ${check('Brightness',field('localLight'),'sun')}
          ${check('Trigger',r.threshold+'%','mark')}
          ${check('Findings',two(n),'folder')}
          <p>${s.saveMotion?'Color images stay in memory.':'Capture keeps grids only.'} ${s.storage?'Keep this tab visible.':'Export before you leave.'}</p>
        </div>
      </div>
      <footer class="capture-buttons">
        ${action('markMoment','Mark time','mark')+action('finish','Stop and review','stop','primary')}
      </footer>`;
    return `${header('Capturing','rec','Simulation',action('sleep','Dim screen','moon'))}
      <div class="capture-live">
        <div class="live-detail">
          <div class="elapsed">
            <div class="section-title">Elapsed<span>${r.duration?span(r.duration-Ghost.elapsed(r))+' left':'Until I stop'}</span></div>
            <strong>${span(Ghost.elapsed(r))}</strong>
            ${recordingTime(r)}
            <div class="live-time"><span>Start ${stamp(r,r.elapsed-Ghost.elapsed(r),'short')}</span>
              <span>${r.duration?'End '+stamp(r,r.elapsed+r.duration-Ghost.elapsed(r),'short'):'Log '+two(r.part)}</span></div>
          </div>
          <div class="live-summary">
            ${check('Findings',two(n),'mark')}
            ${check('Latest',recent ? stamp(recent,recent.events.at(-1).at) : 'None','clock')}
            ${check('Speaker','Off','muted')}
            ${check('microSD test',storage(s),'card')}
          </div>
        </div>
        <div class="live-readings">
          <div class="section-title">Sensor activity<span>${s.source==='off'?'':portName(s)+' · '}${field('power')} mW · ${field('temp')} °C</span></div>
          <div inert>${sensors(s)}</div>
        </div>
      </div>
      <footer class="capture-buttons live-controls">
        ${action('spike','Test spike','bolt')+action('forward',r.duration?'Skip to end':'Preview 8 h','sweep')+action('finish','Stop and review','stop','primary')}
      </footer>`;
  }

  function library(s) {
    const files = action('evidence','Tool files','folder');
    return `${header('Review','folder',two(s.records.length)+' sessions',files + home())}
      <div class="library">
        <div class="section-title">Captures<span>${storage(s)}</span></div>
        <div class="session-items">
          ${s.records.length ? s.records.map((r,i)=> `<button class="session-item" data-act="review" data-value="${i}">
            ${icon(r.demo?'sweep':'clock')}
            <span>${stamp(r,0,'full')}<small>${stamp(r,0)} – ${stamp(r,r.elapsed)}${crossesDay(r)?' +1d':''}</small></span>
            <span>${span(r.elapsed)}<small>${test(s,r)} · ${r.part>1?'Part '+r.part:status(r)}</small></span>
            <span>${r.events.length} <small>Findings</small></span>${icon('right')}
          </button>`).join('') : intro('No captures yet','Start a capture or try the night demo. Open Tool files for manual recordings.')}
        </div>
      </div>
      <footer class="capture-buttons">
        ${action('import','Open log','folder')+action('demo','Night demo','moon')+action('setup','New capture','rec','primary')}
      </footer>`;
  }

  function timeline(s,list,event) {
    const r=s.run;
    return `<div class="timeline">
      <div class="timeline-labels">
        ${[0,.25,.5,.75,1].map((v,i)=>`<span>${stamp(r,Math.floor(r.elapsed*v),r.elapsed<240?'time':'short')}</span>`).join('')}
      </div>
      <div class="track">
        ${plot('log-overview',1200,61,'Peak PKE levels and gaps for the whole session')}
        ${list.map((e,i) => `<button data-act="event" data-value="${i}" aria-pressed="${event===e}" aria-label="${stamp(r,e.at)}, ${sourceNames(e,r)}"
          class="pin" style="left:clamp(22px,${fraction(r,e.at)*100}%,calc(100% - 22px))"><i></i></button>`).join('')}
      </div>
    </div>`;
  }

  function info(r,e) {
    if (e.test) return 'Test spike';
    if (e.note === 'mark') return 'Marked by hand';
    if (r.camera) return 'Motion reached '+e.peak+'%';
    if (e.note === 'bump') return 'Possible tablet bump';
    if (e.note === 'light') return 'Light changed across the frame';
    return e.sources.length === 1 ? 'One sensor changed' : e.sources.length + ' sensors changed together';
  }

  const hasImage = e => e.frame && Boolean(e.trail?.[7]);

  function mediaSummary(e) {
    const media = [];
    if (e.clip) media.push('Sound clip');
    if (hasImage(e)) media.push('Image');
    if (e.trail) media.push(Ghost.motionFrames(e) ? 'Color replay' : media.length ? 'Replay' : 'Motion grid');
    return media.join(' · ') || 'Readings only';
  }

  function media(s,e) {
    const r = s.run;
    if (r.camera && e.trail) return `<button class="replay-card" data-act="frame">
      ${plot('log-motion',336,189,'Motion replay for the selected finding')}
      <span>${icon('play')}Motion replay</span>
    </button>`;
    if (e.clip) return `<div class="event-media">
      <div class="sound-summary">Simulated sound<span data-play-time>0.0 / 5 s</span></div>
      <div class="sound-graph">${plot('log-audio',600,110,'Five-second sound clip')}</div>
      ${action('listen',s.listen?'Stop sound':'Play sound',s.listen?'stop':'play','primary',s.listen)}
    </div>`;
    const tip = r.camera ? 'This finding has motion and brightness readings only. The camera does not record sound.' :
      !r.audio ? 'Capture saved no clip. Next time, open Capture. Under Options, turn on <b>Save sound clips</b>.' :
      r.events.indexOf(e)>=100 ? 'Capture saves clips for the first 100 findings in each log.' :
      'The log has no sound clip for this finding.';
    return `<div class="event-media level-only">
      <strong>${icon('muted')}${r.camera?'No audio in this log':'Sound level only'}</strong>
      <p>${tip}</p>
    </div>`;
  }

  function details(s,list,e) {
    const r=s.run;
    const results = list.map((item,i) => `<button class="finding" data-act="event" data-value="${i}" aria-pressed="${e===item}">
      ${icon(item.saved ? 'star' : channels.find(c=>item.sources.includes(c.id))?.icon || 'port')}
      <time>${stamp(r,item.at)}</time><span>${sourceNames(item,r)}<small>${mediaSummary(item)}</small></span>${icon('right')}
    </button>`).join('');
    const values = r.rows[e.at];
    return `<div class="result-columns">
      <div class="findings-list" aria-label="Findings in time order">${results}</div>
      <section class="event-panel">
        <div class="event-title"><time>${stamp(r,e.at,'date')} · ${stamp(r,e.at)}</time>
          <span>${info(r,e)}</span>${action('bookmark',e.saved?'Starred':'Star','star','',e.saved)}</div>
        <div class="event-data">
          <div class="event-lines">
            ${r.camera ? `<div class="event-channel"><span>Motion</span><b>${values[0]}%</b>${plot('log-0',330,39,'Changed area')}</div>
              <div class="event-channel"><span>Light</span><b>${values[1]}%</b>${plot('log-1',330,39,'Brightness level')}</div>
              <div class="event-channel"><span>Trigger</span><b>${r.threshold}%</b></div>
              <div class="event-channel"><span>Audio</span><b>Off</b></div>` :
            channels.map((c,i)=>`<div class="event-channel" style="--cc:${c.color}">
              <span>${c.name}</span><b>${values[i+1]}<small>${c.unit}</small></b>
              ${plot('log-'+i,330,39,c.name+' level around the finding')}</div>`).join('')}
          </div>
          ${media(s,e)}
        </div>
        <div class="event-actions">
          ${hasImage(e) ? action('image','View image','camera') : ''}
          ${!r.camera && e.trail ? action('frame','Motion replay','motion') : ''}
          ${action('detail','All readings','trend')}
          ${action('event:'+(s.cursor-1),'Prev','left','',null,s.cursor===0)}${action('event:'+(s.cursor+1),'Next','right','',null,s.cursor===list.length-1)}
        </div>
      </section>
    </div>`;
  }

  function results(s) {
    const r = s.run;
    const list=matching(s);
    const event=list[s.cursor];
    const tabs = [['all','All · '+r.events.length], ...(r.camera ? [] : [...channels.map(c => [c.id,c.name]),['linked','2+ sensors']]),
      ...(r.port==='none'?[]:[['port','Port A']]), ['saved','Starred']];
    const gaps = r.rows.includes(null);
    return `${header('Findings','mark',range(r),action('sessions','Sessions','folder')+home())}
      <div class="review-results">
        <div class="filter-bar${r.camera?' camera-tabs':''}">${r.camera?'<span>Local camera</span>':''}${tabs.map(([key,label])=>action('channel:'+key,label,key==='saved'?'star':'','',s.channel===key)).join('')}</div>
        ${timeline(s,list,event)}
        ${event ? details(s,list,event) : `<div class="empty-result">${intro(r.events.length?'No matching findings':'No findings',
          r.events.length ? 'Select All to see the complete list.' : 'No sensor reached its trigger level.')}
          ${r.events.length ? action('channel:all','Show all','grid') : r.elapsed ? action('time:0','See readings','trend') : action('setup','New capture','rec')}</div>`}
      </div>
      <footer class="review-foot"><span>${r.camera?'Local camera':'Simulated readings'} · ${s.unsaved.has(r.id)?'Memory only':status(r)} · ${span(r.elapsed)}${gaps ? ' · Gaps' : ''}${r.part>1?' · Part '+r.part:''}</span>
        ${action('remove','Delete','trash')+action('download','Export','download','primary')}</footer>`;
  }

  function readings(s) {
    const r=s.run;
    const t=s.second;
    const current = r.rows[t];
    const columns = r.camera ? [['Motion','%'],['Brightness','%']] : [
      ['PKE','/ 100'],...channels.map(c=>[c.name,c.unit]),['Chip temp','°C'],['Power','mW'],['Wi-Fi','networks'],['BLE','devices'],
      ...(r.port==='none' ? []:[ports[r.port]]),
    ];
    return `${header('All readings','trend',test(s,r),back())}
      <div class="time-review">
        <div class="reading-date">${stamp(r,t,'date')} · ${stamp(r,t)}</div>
        <div class="reading-grid${r.camera?' camera-readings':''}">${columns.map(([label,unit],i) =>
          `<div><span>${label}</span><b>${current?current[i]:'–'} <small>${unit}</small></b></div>`).join('')}</div>
        <p>${current?r.camera?'Motion shows the area that changed. Light changes can affect the result.':'Sound and radio levels are relative. The temperature sensor measures the chip.':'The log has no readings for this second.'}</p>
      </div>
      <footer class="capture-buttons">
        ${[-60,-1,1,60].map(n => action('time:'+(t+n),(n>0?'+':'−')+Math.abs(n)+' s',n<0?'left':'right','',null,n<0?t===0:t===r.elapsed-1)).join('')}
      </footer>`;
  }

  function image(s) {
    const r = s.run, e = matching(s)[s.cursor];
    return `${header('Saved image','camera','Simulation',back())}
      <div class="frame-body">
        <div class="frame-grid">${plot('log-image',640,360,'Simulated grayscale image at the trigger time')}</div>
        <aside class="frame-info">
          <div class="section-title">${stamp(r,e.at)}<span>Simulated image</span></div>
          ${check('File type','BMP','camera')}
          ${check('Image size','640 × 360','grid')}
          <p>This image shows the test grid at the trigger time. Bright cells show changes. The browser took no photo.</p>
          <p>Export includes this image in the frames folder.</p>
        </aside>
      </div>
      <footer class="capture-buttons">
        ${action('detail','All readings','trend')+action('frame','Motion replay','motion','primary')}
      </footer>`;
  }

  const phase = ms => (ms > 0 ? '+' : '') + (ms / 1000).toFixed(2) + ' s';
  function frame(s) {
    const r = s.run, e = matching(s)[s.cursor];
    const color = Ghost.motionFrames(e);
    const frames = Ghost.replayFrames(e);
    const first = frames[0]?.ms || 0;
    const last = frames.at(-1)?.ms || 0;
    const modes = [['trails','Trails'],['camera','Camera'],['grid','Grid']];
    return `${header('Motion replay','motion',stamp(r,e.at,'date')+' · '+stamp(r,e.at),back())}
      <div class="frame-body">
        <div class="frame-grid">${plot('log-motion',768,432,color?'Local camera motion replay':'Motion grid replay')}
          ${frames.length > 1 ? `<div class="replay-seek"><span>${phase(first)}</span>
            <input type="range" data-replay-seek aria-label="Replay frame" min="0" max="${frames.length-1}" value="${s.frameIndex}">
            <span>${phase(last)}</span></div>` : ''}
        </div>
        <aside class="frame-info">
          <div class="section-title">${stamp(r,e.at)}<span>${test(s,r)}</span></div>
          ${color ? `<div class="replay-modes">${modes.map(([key,label])=>action('replayView:'+key,label,'','',s.replayView===key)).join('')}</div>` : ''}
          ${check('Time','<span data-phase></span>','clock')}
          ${check('Motion','<span data-area></span>','motion')}
          ${check('Brightness','<span data-light></span>','sun')}
          ${color ? '<p>Drag the time bar to check a frame. Reloading clears the images. Export keeps only readings and grids.</p>' :
            `<p>${info(r,e)}. Bright cells show changes. The grid cannot identify the cause.</p>
            <p>${r.camera?'Only the motion grid is available.':e.frame?'Export includes the simulated grid image.':'This simulation uses grids only.'}</p>`}
        </aside>
      </div>
      <footer class="capture-buttons frame-controls">
        ${action('position:2','Before','','',null,first>=0)+action('position:7','At trigger','','',null,!frames.some(f=>!f.ms))+
          action('position:12','After','','',null,last<=0)+action('freeze',s.replay?'Pause':'Replay',s.replay?'pause':'play','primary',null,frames.length<2)}
      </footer>`;
  }

  function remove(s) {
    return `${header('Delete session','trash',range(s.run),back())}
      <div class="empty-result">${intro('Delete this session?', 'The browser will remove the readings and findings for this session. You cannot undo this action.')}</div>
      <footer class="capture-buttons">${action('return','Keep session','left','primary')+action('confirm','Delete session','trash')}</footer>`;
  }

  const pages = { timer, setup, live, list:library, results, detail:readings, frame, image, remove };
  function captureScreen(s) {
    return `<div class="session-page page-${s.captureView}">${pages[s.captureView](s)}</div>`;
  }
  function drawCapture(canvas,s,{accent,ink,time}) {
    const type = canvas.dataset.plot.slice(4);
    if (type==='live') {
      if (s.liveReading) Ghost.motion.draw(canvas,s.liveReading,'live');
      return;
    }
    if (type === 'audio' && s.listen) {
      const graph = canvas.parentElement;
      graph.style.setProperty('--played',s.audioTime/50+'%');
      const clock = canvas.closest('.event-media').querySelector('[data-play-time]');
      const text = (s.audioTime/1000).toFixed(1)+' / 5 s';
      if (clock.textContent !== text) clock.textContent = text;
    }
    if (type !== 'motion' && canvas.dataset.drawn) return;
    const ctx=canvas.getContext('2d');
    const {width:w,height:h}=canvas;
    const run=s.run;
    const rows=run.rows;
    const selected=matching(s)[s.cursor];
    if (type==='motion') {
      if (!selected?.trail) return;
      const frames = Ghost.replayFrames(selected);
      const page = canvas.closest('.session-page');
      if (!frames.length) {
        if (canvas.dataset.drawn) return;
        canvas.dataset.drawn='empty';
        ctx.fillStyle=ink;
        ctx.font='500 '+(w>400 ? 28 : 18)+'px Plex, monospace';
        ctx.textAlign='center';
        ctx.fillText('No reading',w/2,h/2);
        for (const el of page.querySelectorAll('[data-area],[data-light],[data-phase]')) el.textContent='–';
        return;
      }
      const replay = s.captureView==='frame';
      const first = frames[0].ms;
      const duration = frames.at(-1).ms - first + (frames[0].image ? 1000 / 15 : 250);
      const play = replay ? s.replay : !matchMedia('(prefers-reduced-motion: reduce)').matches;
      const ms = play ? first + (replay ? s.replayMs : time * 1000) % duration : 0;
      const index = replay && !play ? Math.min(s.frameIndex,frames.length-1) : Ghost.replayIndex(frames,ms);
      if (canvas.dataset.drawn===String(index)) return;
      canvas.dataset.drawn=String(index);
      const frame = frames[index];
      const mode = replay ? s.replayView : 'trails';
      const image = mode==='grid' ? null : frame.image;
      Ghost.motion.draw(canvas,frame.reading,image && mode==='camera' ? 'raw' : s.night ? 'red' : 'trail',image);
      if (replay) {
        s.frameIndex=index;
        page.querySelector('[data-area]').textContent = frame.reading.level+'%';
        page.querySelector('[data-light]').textContent = frame.reading.light+'%';
        page.querySelector('[data-phase]').textContent = phase(frame.ms);
        const slider = page.querySelector('[data-replay-seek]');
        if (slider) {
          slider.value=index;
          slider.setAttribute('aria-valuetext',phase(frame.ms));
        }
      }
      return;
    }
    canvas.dataset.drawn='true';
    if (type==='audio') {
      // Use the same sample function as the speaker and WAV export.
      ctx.fillStyle=accent;
      for (let x=0;x<w;x+=5) {
        let peak=0;
        for (let i=0;i<32;i++) peak=Math.max(peak,Math.abs(Ghost.clipSample((x+i*5/32)*5/w,selected)));
        const size=Math.max(3,Math.min(1,peak*2.8)*h);
        ctx.fillRect(x,(h-size)/2,3,size);
      }
      return;
    }
    if (type==='image') {
      const frame=ctx.createImageData(w,h);
      let i=0;
      for (let y=0;y<h;y++) {
        for (let x=0;x<w;x++) {
          const pixel=Ghost.framePixel(x,y,selected);
          frame.data[i++]=pixel;
          frame.data[i++]=pixel;
          frame.data[i++]=pixel;
          frame.data[i++]=255;
        }
      }
      ctx.putImageData(frame,0,0);
      return;
    }
    if (type==='overview') {
      for(let x=0;x<w;x+=3) {
        const first = Math.floor(x/w*rows.length);
        const end = Math.ceil((x+3)/w*rows.length);
        let peak=0, gap=false;
        for (let i=first;i<end;i++) {
          if (rows[i]) peak=Math.max(peak,rows[i][0]);
          else gap=true;
        }
        ctx.fillStyle=gap ? '#ff986166' : accent+'77';
        if (rows.length) ctx.fillRect(x,h,2,-(gap ? h : Math.max(3,h*peak/100)));
      }
      return;
    }
    const i=Number(type);
    const c=channels[i];
    const color=s.night?accent:c.color;
    const index=selected.at;
    let path=false;
    ctx.beginPath();
    for(let dt=-8;dt<=8;dt++) {
      const row=rows[index+dt];
      if (!row) { path=false; continue; }
      const v = run.camera ? row[i]/100 : (row[i+1]-c.min)/(c.max-c.min);
      const x=(dt+8)*w/16, y=(h-4)*(1-Math.max(0,Math.min(1,v)))+2;
      if (!dt) { ctx.fillStyle=color; ctx.fillRect(x-3,y-3,6,6); }
      if (path) ctx.lineTo(x,y); else ctx.moveTo(x,y);
      path=true;
    }
    ctx.lineWidth=2.5;
    ctx.strokeStyle=color;
    ctx.stroke();
    ctx.fillStyle=ink+'88';
    ctx.fillRect(w/2,0,1,h);
  }

  Object.assign(Ghost,{captureScreen,drawCapture,timerSwitch});
})();
