'use strict';

(() => {
  const { concepts, tools, icon, two, render, refresh, drawPlots } = Ghost;
  const session = Ghost.createSession();
  const { s } = session;
  const byId = id => document.getElementById(id);
  const reviewButton = name => document.querySelector('[data-review="' + name + '"]');
  const tablet = byId('tablet'), stage = byId('stage'), notes = byId('notes');
  const boot = byId('boot'), bootCanvas = boot.querySelector('canvas');
  const help = Ghost.createHelp(tablet, s, session.cue);
  const reduced = matchMedia('(prefers-reduced-motion: reduce)');
  const narrow = matchMedia('(max-aspect-ratio: 4/5)');
  const key = 'ghosttrap-review-v1';
  const review = { favorite: null, comments: {} };
  let cameraRequest = 0, pendingCamera = false;
  let compare = false, expanded = false, designsOpen = false, bootStart = 0;
  let feedbackTimer, noticeTimer, previousAction, soundRequest = 0;
  let lastFrame = 0, lastPlot = 0, motionTime = 0;
  let rotation = narrow.matches ? 90 : 0;
  s.portrait = rotation % 180 === 90;

  try {
    const saved = JSON.parse(localStorage.getItem(key));
    if (saved && saved.comments) Object.assign(review, saved);
  } catch { /* The review still works when the browser blocks storage. */ }

  function notify(text, duration = 2550) {
    const el = byId('notice');
    el.textContent = text;
    el.hidden = false;
    clearTimeout(noticeTimer);
    noticeTimer = setTimeout(() => { el.hidden = true; }, duration);
  }

  function escapeText(value) {
    return String(value ?? '').replace(/[&<>"']/g, ch => ({
      '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;',
    })[ch]);
  }

  function updateImportBanner(bundle) {
    const el = byId('import-banner');
    if (!el) return;
    const damaged = bundle?.damagedSessions || [];
    const recovered = bundle?.recoveredSessions || [];
    if (!damaged.length && !recovered.length) {
      el.hidden = true;
      el.innerHTML = '';
      return;
    }
    const lines = [];
    if (damaged.length) {
      const ids = damaged.map(d => escapeText(d.session)).join(', ');
      const reasons = damaged.map(d => `${escapeText(d.session)}: ${escapeText(d.reason)}`).join(' · ');
      lines.push(`<div class="import-banner-line"><span class="import-badge is-warning">Damaged session${damaged.length === 1 ? '' : 's'}</span><strong>${ids}</strong><span>${reasons}</span></div>`);
    }
    if (recovered.length) {
      const ids = recovered.map(r => escapeText(r.session)).join(', ');
      const reasons = recovered.map(r => `${escapeText(r.session)}: ${escapeText(r.reason)}`).join(' · ');
      lines.push(`<div class="import-banner-line"><span class="import-badge is-recovery">Recovered from LOG.BAK</span><strong>${ids}</strong><span>${reasons}</span></div>`);
    }
    el.className = 'import-banner ' + (damaged.length ? 'is-warning' : 'is-recovery');
    el.setAttribute('role', damaged.length ? 'alert' : 'status');
    el.innerHTML = `<div class="import-banner-body">${lines.join('')}</div><button type="button" class="import-banner-dismiss" data-review="dismiss-import-banner" aria-label="Dismiss import notice">${icon('close')}</button>`;
    el.hidden = false;
  }

  function feedback(text) {
    const el = tablet.querySelector('.feedback');
    if (!el) return;
    el.textContent = text;
    el.hidden = false;
    clearTimeout(feedbackTimer);
    feedbackTimer = setTimeout(() => {
      const current = tablet.querySelector('.feedback');
      if (current) current.hidden = true;
    }, 2150);
  }

  function toggleDesigns(on = !designsOpen) {
    designsOpen = on;
    document.body.classList.toggle('show-concepts', designsOpen);
    const btn = reviewButton('designs');
    if (btn) btn.setAttribute('aria-pressed', String(designsOpen));
    if (!designsOpen) {
      if (compare) comparison(false);
      if (s.design !== 3) {
        s.design = 3;
        currentConcept();
      }
    }
    fit();
  }

  function chooseRoute() {
    const [design, id] = location.hash.slice(1).split('/');
    const index = concepts.findIndex(c => c.id === design);
    s.design = index < 0 ? 3 : index;
    if (index >= 0 && index !== 3 && !designsOpen) {
      designsOpen = true;
      document.body.classList.add('show-concepts');
      reviewButton('designs')?.setAttribute('aria-pressed', 'true');
    }
    session.changeTool(tools.some(t => t.id === id) ? id : 'home');
  }

  function setRoute() {
    const hash = '#' + concepts[s.design].id + '/' + s.tool;
    if (location.hash !== hash) {
      try { history.replaceState(null, '', hash); } catch { /* Some file viewers block URL changes. */ }
    }
  }

  function picker() {
    byId('concepts').innerHTML = concepts.map((item, i) => `
      <button class="choice" data-review="concept" data-index="${i}" style="--tint:${item.color}"
          aria-label="${two(i + 1)} ${item.name}" aria-current="${i === s.design}" title="${item.name} (${i + 1})">
        <span class="mini"><img src="${Ghost.image(item.id + '-preview')}" alt=""></span>
        <span class="choice-text"><small>${two(i + 1)}</small>${item.name}</span>
        <span class="favorite-mark" ${review.favorite === i ? '' : 'hidden'}>${icon('star')}</span>
      </button>`).join('');
  }

  function fit() {
    if (compare) {
      const grid = byId('comparison-grid');
      const full = byId('comparison').clientWidth;
      const room = document.querySelector('main').clientHeight - 216;
      const wide = innerWidth > 720 && innerHeight > 550;
      grid.style.width = (wide ? Math.min(full, Math.max(528, (room * 16 / 9) - 12)) : full) + 'px';
      document.querySelector('.compare-head').style.width = grid.style.width;
      for (const el of grid.querySelectorAll('.tablet')) el.style.transform = 'scale(' + el.parentElement.clientWidth / 1280 + ')';
      return;
    }

    const bench = byId('workbench');
    const tray = document.querySelector('.transport');
    const arrow = designsOpen ? document.querySelector('.pager').offsetWidth : 0;
    const gap = parseFloat(getComputedStyle(document.querySelector('.stage-area')).columnGap) || 0;
    const margin = expanded ? 0 : arrow ? 2 * (gap + arrow + 18) : 20;
    const maxWidth = Math.min(bench.clientWidth - margin, expanded ? Infinity : 1440);
    const maxHeight = bench.clientHeight - tray.offsetHeight;
    const w = s.portrait ? 720 : 1280;
    const h = s.portrait ? 1280 : 720;
    const scale = Math.max(.05, Math.min(maxWidth / w, maxHeight / h));
    stage.style.width = w * scale + 'px';
    stage.style.height = h * scale + 'px';
    tablet.style.transform = 'scale(' + scale + ')';
    tray.style.width = Math.min(bench.clientWidth - 20, Math.max(innerWidth > 720 ? 698 : 370, w * scale)) + 'px';
    byId('dimensions').textContent = w + ' × ' + h + (rotation > 90 ? ' · ' + rotation + '°' : '');
    if (designsOpen) {
      byId('concepts').style.width = innerWidth > 720 ? Math.min(bench.clientWidth - 52, Math.max(855, w * scale), 1190) + 'px' : '';
    }
  }

  function paint(force = false) {
    const { dirty, notice } = session.changes();
    // Keep the help topic list open while the live clock advances.
    if (!force && dirty && s.helpOpen && s.captureView === 'live' && tablet.querySelector('.page-live')) {
      tablet.querySelector('.console').innerHTML = Ghost.captureScreen(s);
      refresh(tablet, s);
      drawPlots(tablet, s, reduced.matches ? 1.4 : motionTime);
    } else if (force || dirty) {
      const active = document.activeElement;
      const source = document.querySelector('.dimensions .demo');
      source.textContent = s.run?.tab5 && ['frame', 'detail', 'results', 'remove', 'image'].includes(s.captureView)
        ? (s.run.recoveredFromBackup || s.run.recovery ? 'Tab5 microSD · Recovered from LOG.BAK' : 'Tab5 microSD')
        : s.webcam || (s.run?.camera && ['frame', 'detail', 'results', 'remove'].includes(s.captureView))
        ? 'Local camera'
        : concepts[s.design].name;
      const target = tablet.contains(active) ? [active.dataset.act, active.dataset.value] : null;
      const list = tablet.querySelector('.findings-list, .session-items');
      const scroll = list?.scrollTop || 0;
      const oldPanel = tablet.querySelector('.overlay');
      const newTool = tablet.dataset.tool && tablet.dataset.tool !== s.tool;
      render(tablet, s);
      if (newTool) tablet.querySelector('.workspace')?.classList.add('changed');
      const nextList = tablet.querySelector('.findings-list, .session-items');
      if (nextList) {
        nextList.scrollTop = scroll;
        const chosen = nextList.querySelector('[aria-pressed=true]');
        const rowBounds = chosen?.getBoundingClientRect();
        const listBounds = nextList.getBoundingClientRect();
        if (chosen && (rowBounds.top < listBounds.top || rowBounds.bottom > listBounds.bottom)) {
          chosen.scrollIntoView({ block: 'nearest' });
        }
      }
      if (s.panel && !oldPanel) {
        tablet.querySelector('[data-act="close"]')?.focus({ preventScroll: true });
      } else if (oldPanel && !s.panel) {
        const trigger = tablet.querySelector('[data-act="' + previousAction + '"]');
        (trigger || tablet.querySelector('[data-act="evidence"]'))?.focus({ preventScroll: true });
      } else if (target) {
        const match = [...tablet.querySelectorAll('[data-act]')].find(el => el.dataset.act === target[0] && el.dataset.value === target[1]);
        (match || tablet.querySelector('[data-act="close"]'))?.focus({ preventScroll: true });
      }
      drawPlots(tablet, s, reduced.matches ? 1.4 : motionTime);
      setRoute();
      help.refresh();
    } else refresh(tablet, s);
    if (notice) feedback(notice);
  }

  function currentConcept() {
    document.documentElement.style.setProperty('--highlight', concepts[s.design].color);
    document.querySelectorAll('.choice').forEach((el, i) => el.setAttribute('aria-current', String(i === s.design)));
    byId('announce').textContent = concepts[s.design].name + ', ' + tools.find(t => t.id === s.tool).name;
    session.tick(0);
    paint(true);
    fit();
  }

  function updateCompare() {
    const grid = byId('comparison-grid');
    grid.replaceChildren();
    concepts.forEach((c, i) => {
      const item = document.createElement('div');
      item.className = 'compare-item';
      item.dataset.review = 'concept';
      item.dataset.index = String(i);
      item.style.setProperty('--tint', c.color);
      item.innerHTML = `<div class="mini compare-preview" inert aria-hidden="true"><div class="tablet"></div></div>
        <button class="compare-open"><small>${two(i + 1)}</small>${c.name}${icon('arrow')}</button>`;
      const preview = item.querySelector('.tablet');
      const sample = { ...s, design: i, portrait: false, panel: '', captureView: '', webcam: false };
      render(preview, sample);
      drawPlots(preview, sample, 1.4);
      grid.append(item);
    });
    byId('compare-tool').value = s.tool;
    fit();
  }

  function comparison(on) {
    compare = on;
    document.body.classList.toggle('comparing', on);
    reviewButton('compare').setAttribute('aria-pressed', String(on));
    reviewButton('compare').lastElementChild.textContent = on ? 'Back' : 'Compare';
    reviewButton('compare').setAttribute('aria-label', on ? 'Return to the tablet' : 'Compare concepts');
    byId('comparison').hidden = !on;
    if (on) {
      if (!boot.hidden) endBoot();
      stopCamera();
      if (s.listen || s.soundMenu) session.action('listen');
      session.closePanel();
      session.stopTape();
      GhostSound.stop();
      session.tick(0);
      updateCompare();
    } else {
      byId('comparison-grid').replaceChildren();
      currentConcept();
    }
  }

  function select(index) {
    s.design = (index + 4) % 4;
    if (compare) comparison(false);
    else currentConcept();
    if (boot.hidden) session.cue('open');
  }

  function orient(angle) {
    if (s.locked) {
      notify('Unlock the orientation on the tablet first.');
      return;
    }
    rotation = angle;
    s.portrait = angle % 180 === 90;
    if (boot.hidden) session.cue('select');
    currentConcept();
  }

  async function sound(replayBoot = false) {
    const request = ++soundRequest;
    if (s.sound) {
      if (s.listen || s.soundMenu) session.action('listen');
      s.sound = false;
      GhostSound.disable();
    } else {
      const ready = await GhostSound.enable();
      if (request !== soundRequest) return;
      if (!ready) notify('The browser could not start audio. Check the sound settings.');
      s.sound = ready;
      if (replayBoot && s.captureView !== 'live') startBoot();
      else if (ready && !boot.hidden) startBoot();
      else if (ready && !['record', 'idle'].includes(s.mode)) {
        const mode = s.mode;
        session.stopTape();
        session.action('play', mode);
      } else session.cue('open');
    }
    const toggle = reviewButton('sound');
    toggle.setAttribute('aria-pressed', String(s.sound));
    toggle.title = s.sound ? 'Turn off sound (S)' : 'Turn on sound (S)';
    toggle.firstElementChild.innerHTML = icon(s.sound ? 'sound' : 'muted');
    byId('sound-label').textContent = s.sound ? 'Sound on' : 'Sound off';
  }

  function startBoot() {
    help.resetGuide();
    if (compare) comparison(false);
    stopCamera();
    if (s.captureView) session.capture.action('home');
    session.changeTool('home');
    currentConcept();
    GhostSound.stop();
    tablet.hidden = true;
    boot.hidden = false;
    byId('announce').textContent = bootCanvas.getAttribute('aria-label');
    bootStart = performance.now();
    Ghost.boot.draw(bootCanvas, s, 0, reduced.matches);
    session.cue('boot');
  }

  function endBoot() {
    GhostSound.stop();
    boot.hidden = true;
    tablet.hidden = false;
    byId('announce').textContent = concepts[s.design].name + ', Home';
  }

  function expand() {
    expanded = !expanded;
    document.body.classList.toggle('expanded', expanded);
    const button = reviewButton('expand');
    button.innerHTML = icon(expanded ? 'shrink' : 'expand');
    button.title = expanded ? 'Return to review (F)' : 'Expand the display (F)';
    button.setAttribute('aria-label', expanded ? 'Return to review' : 'Expand the display');
    fit();
  }

  function saveReview() {
    try {
      localStorage.setItem(key, JSON.stringify(review));
      byId('save-status').textContent = 'This browser saves your notes on this device.';
    } catch {
      byId('save-status').textContent = 'Storage is unavailable. Download your notes before you close the page.';
    }
  }

  function favorite() {
    const selected = review.favorite === s.design;
    reviewButton('favorite').setAttribute('aria-pressed', String(selected));
    reviewButton('favorite').lastElementChild.textContent = selected ? 'Favorite' : 'Mark as favorite';
    document.querySelectorAll('.favorite-mark').forEach((el, i) => { el.hidden = i !== review.favorite; });
  }

  function showNotes() {
    const c = concepts[s.design];
    byId('note-concept').innerHTML = `<h3>${two(s.design + 1)} / ${c.name}</h3><p>${c.focus}</p><p>${c.try}</p>`;
    byId('feedback').value = review.comments[c.id] || '';
    favorite();
    saveReview();
    notes.showModal();
    notes.scrollTop = 0;
  }

  function downloadNotes() {
    const text = concepts.map((c, i) => [
      two(i + 1) + ' / ' + c.name + (i === review.favorite ? ' (Favorite)' : ''),
      review.comments[c.id] || 'No notes.',
    ].join('\n')).join('\n\n');
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob(['GhostTrap review\n\n', text, '\n'], { type: 'text/plain' }));
    link.download = 'GhostTrap-notes.txt';
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1500);
  }

  function openPicker(pickerId) {
    if (s.captureView === 'live') {
      notify('Stop Capture before opening a saved hunt.');
      return;
    }
    if (!boot.hidden) endBoot();
    if (compare) comparison(false);
    stopCamera();
    byId(pickerId)?.click();
  }

  function reviewAction(name, index) {
    const keepGuide = help.guideOpen && (name === 'rotate' || name === 'expand');
    if (s.helpOpen && !keepGuide) help.close(false);
    if (s.captureView === 'live' && ['boot', 'sound', 'compare', 'designs', 'open-sd', 'open-log'].includes(name)) {
      notify('Capture is active. Stop Capture first to use this control.');
      return;
    }
    switch (name) {
      case 'open-sd': openPicker('sd-picker'); break;
      case 'open-log': openPicker('log-picker'); break;
      case 'dismiss-import-banner':
        updateImportBanner(null);
        session.action('dismissImportBanner');
        paint();
        fit();
        break;
      case 'designs': toggleDesigns(); break;
      case 'guide': {
        const guide = byId('review-guide');
        const sectionName = notes.open ? 'notes' : 'compare';
        for (const section of guide.querySelectorAll('[data-view]')) section.hidden = section.dataset.view !== sectionName;
        guide.showModal();
        break;
      }
      case 'hide-guide': byId('review-guide').close(); break;
      case 'prev': select(s.design - 1); break;
      case 'next': select(s.design + 1); break;
      case 'concept': select(Number(index)); break;
      case 'compare': comparison(!compare); break;
      case 'rotate': orient((rotation + 90) % 360); break;
      case 'expand':
        expand();
        if (keepGuide) help.refresh();
        break;
      case 'sound': sound(); break;
      case 'notes': showNotes(); break;
      case 'close': notes.close(); break;
      case 'export': downloadNotes(); break;
      case 'favorite': review.favorite = review.favorite === s.design ? null : s.design; favorite(); saveReview(); break;
      case 'boot': if (s.sound) startBoot(); else sound(true); break;
    }
  }

  function stopCamera() {
    if (!s.webcam && !pendingCamera) return;
    cameraRequest++;
    pendingCamera = false;
    session.capture.interrupt();
    Ghost.motion.stop();
    session.action('local', 'off');
    session.tick(0);
    paint();
  }

  async function cameraTest() {
    if (s.webcam || pendingCamera) { stopCamera(); return; }
    const id = ++cameraRequest;
    pendingCamera = true;
    const ready = await Ghost.motion.start(() => {
      stopCamera();
      notify('The camera stopped. Select Use camera to try again.');
    });
    if (id !== cameraRequest) return;
    pendingCamera = false;
    if (!ready) { notify('Camera unavailable. Check camera permission or use Test motion.'); return; }
    interact('local', 'on');
  }

  function downloadSession() {
    const link = document.createElement('a');
    link.download = 'GhostTrap-' + new Date(s.run.start).toISOString().slice(0, 19).replaceAll(':', '-') + 'Z.zip';
    link.href = URL.createObjectURL(Ghost.archive(s.run));
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 8000);
  }

  byId('log-picker').addEventListener('change', async e => {
    const file = e.target.files[0];
    e.target.value = '';
    if (!file || s.captureView === 'live') return;
    try {
      const contents = await Ghost.openLog(file);
      if (s.captureView === 'live') return;
      session.closePanel();
      session.capture.importLog(contents);
      paint(true);
    } catch {
      notify('Invalid file. Open a Tab5 LOG.CSV, GhostTrap ZIP file, or session.json.');
    }
  });

  byId('sd-picker').addEventListener('change', async e => {
    const files = Array.from(e.target.files);
    e.target.value = '';
    if (!files.length || s.captureView === 'live') return;
    try {
      const bundle = await Ghost.openTab5Folder(files);
      if (s.captureView === 'live') return;
      session.closePanel();
      session.capture.importFolder(bundle);
      updateImportBanner(bundle);
      paint(true);
      fit();
      const summary = Ghost.formatTab5ImportSummary?.(bundle);
      if (summary) {
        byId('announce').textContent = summary;
        notify(summary, 6500);
      }
    } catch (err) {
      updateImportBanner(err?.damagedSessions?.length ? { damagedSessions: err.damagedSessions } : null);
      fit();
      notify(err?.message || 'No Tab5 GhostTrap files were found in that folder.', 6500);
    }
  });

  function interact(name, value) {
    if (name === 'help') { help.show(); session.cue('open'); return; }
    if (name === 'guide') { help.showGuide(); session.cue('open'); return; }
    if (name === 'webcam') { cameraTest(); return; }
    if (['tool', 'sessions', 'home', 'demo', 'testSensors'].includes(name) || (pendingCamera && name === 'setup')) stopCamera();
    if (name === 'download') { downloadSession(); return; }
    if (name === 'import') { openPicker('log-picker'); return; }
    if (name === 'importFolder') { openPicker('sd-picker'); return; }
    if (name === 'dismissImportBanner') updateImportBanner(null);
    if ((name === 'listenMode' || name === 'playRootEvp') && !s.sound) {
      const event = Ghost.matching(s)[s.cursor];
      // A different finding can become active while the browser starts audio.
      sound().then(() => {
        if (s.sound && !s.listen && !compare && !document.hidden) {
          if (name === 'playRootEvp' && s.captureView === 'list') interact('playRootEvp', value);
          else if (name === 'listenMode' && s.captureView === 'results' && Ghost.matching(s)[s.cursor] === event) interact('listenMode', value);
        }
      });
      return;
    }
    if (!s.panel) previousAction = name;
    session.action(name, value);
    session.tick(0);
    paint();
  }

  document.addEventListener('click', e => {
    const button = e.target.closest('[data-review]');
    if (button) { reviewAction(button.dataset.review, button.dataset.index); return; }
    const pad = e.target.closest('[data-act]');
    if (pad && tablet.contains(pad) && boot.hidden) interact(pad.dataset.act, pad.dataset.value);
    if (e.target.classList.contains('overlay') && s.panel) interact('close');
    if (e.target === notes) {
      const r = notes.getBoundingClientRect();
      if (e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom) notes.close();
    }
  });

  byId('feedback').addEventListener('input', e => {
    review.comments[concepts[s.design].id] = e.target.value;
    saveReview();
  });
  tablet.addEventListener('input', e => {
    if (!e.target.matches('[data-replay-seek]')) return;
    // Keep the slider in the document until the user releases it.
    const playing = s.replay;
    session.capture.action('seek', e.target.value);
    const freezeBtn = tablet.querySelector('[data-act="freeze"]');
    if (freezeBtn) {
      const maxIdx = Number(e.target.max) || 0;
      const idx = Number(e.target.value) || 0;
      const label = idx > 0 && idx < maxIdx ? 'Resume' : 'Replay';
      if (playing || freezeBtn.textContent.trim() !== label) freezeBtn.innerHTML = icon('play') + '<span>' + label + '</span>';
    }
    drawPlots(tablet, s, motionTime);
  });
  byId('compare-tool').addEventListener('change', e => {
    session.changeTool(e.target.value);
    session.tick(0);
    updateCompare();
    setRoute();
  });

  document.addEventListener('keydown', e => {
    if (notes.open || byId('review-guide').open || e.ctrlKey || e.metaKey || e.altKey || e.repeat) return;
    if (help.keydown(e)) return;
    const keyName = e.key.toLowerCase();
    if ((keyName === '?' || keyName === 'h') && !compare && boot.hidden) {
      e.preventDefault();
      interact('help');
      return;
    }
    if (keyName === 'escape') {
      if (compare) comparison(false);
      else if (s.panel) interact('close');
      else if (s.captureView === 'timer') interact('cancelTime');
      else if (s.captureView === 'setup') interact('cancelOptions');
      else if (s.captureView === 'limits') interact('cancelLimits');
      else if (s.captureView === 'rootImage') interact('closeRootEvid');
      else if (s.captureView === 'remove') interact('cancelDelete');
      else if (s.captureView === 'live') interact(s.asleep ? 'wake' : 'sleep');
      else if (s.captureView) interact(['detail', 'frame', 'image'].includes(s.captureView) ? 'return' : 'home');
      else if (expanded) expand();
      return;
    }
    if (e.target.matches('input, textarea, select')) return;
    const shortcut = { arrowleft: 'prev', arrowright: 'next', s: 'sound', c: 'compare', r: 'rotate', f: 'expand', b: 'boot', n: 'notes' }[keyName];
    if (designsOpen && /^[1-4]$/.test(keyName)) select(Number(keyName) - 1);
    else if (shortcut) {
      if (!designsOpen && ['prev', 'next', 'compare', 'notes'].includes(shortcut)) return;
      if ((compare && ['rotate', 'expand', 'boot'].includes(shortcut)) || (expanded && shortcut === 'compare')) return;
      e.preventDefault();
      reviewAction(shortcut);
    }
  });

  function animate(now) {
    const dt = lastFrame ? now - lastFrame : 0;
    lastFrame = now;
    if (!boot.hidden) {
      if (!Ghost.boot.draw(bootCanvas, s, now - bootStart, reduced.matches)) endBoot();
    } else if (!compare && !document.hidden) {
      motionTime += dt / 1000;
      const changed = session.tick(dt);
      if (changed) paint();
      if (now - lastPlot > 1000 / 30 && (!reduced.matches || changed)) {
        drawPlots(tablet, s, reduced.matches ? 1.4 : motionTime);
        lastPlot = now;
      }
    }
    requestAnimationFrame(animate);
  }

  document.addEventListener('visibilitychange', () => {
    if (s.captureView !== 'live') lastFrame = 0;
    if (document.hidden) {
      stopCamera();
      if (s.listen || s.soundMenu) session.action('listen');
      session.capture.checkpoint();
      GhostSound.stop();
      if (s.mode !== 'record') session.stopTape();
    }
  });
  window.addEventListener('pagehide', () => { stopCamera(); session.capture.checkpoint(); });
  window.addEventListener('pageshow', event => {
    if (event.persisted && s.run?.camera) paint(true);
  });
  window.addEventListener('hashchange', () => {
    stopCamera();
    if (!boot.hidden) endBoot();
    chooseRoute();
    if (compare) comparison(false);
    else currentConcept();
  });
  narrow.addEventListener('change', () => {
    if (!s.locked) orient(narrow.matches ? 90 : 0);
  });
  window.addEventListener('resize', fit);
  new ResizeObserver(fit).observe(byId('workbench'));
  document.querySelectorAll('[data-icon]').forEach(el => { el.innerHTML = icon(el.dataset.icon); });
  byId('compare-tool').innerHTML = tools.map(t => '<option value="' + t.id + '">' + t.name + '</option>').join('');
  chooseRoute();
  picker();
  if (s.tool === 'home') startBoot();
  else currentConcept();
  requestAnimationFrame(animate);
})();
