'use strict';

(() => {
  const { concepts, tools, icon, two, render, refresh, drawPlots } = Ghost;
  const session = Ghost.createSession();
  const { s } = session;
  const byId = id => document.getElementById(id);
  const reviewButton = name => document.querySelector('[data-review="' + name + '"]');
  const tablet = byId('tablet'), stage = byId('stage'), notes = byId('notes');
  const reduced = matchMedia('(prefers-reduced-motion: reduce)');
  const narrow = matchMedia('(max-aspect-ratio: 4/5)');
  const key = 'ghosttrap-review-v1';
  const review = { favorite: null, comments: {} };
  let compare = false, expanded = false, lost = false;
  let feedbackTimer, noticeTimer, previousAction, soundRequest = 0;
  let lastFrame = 0, lastPlot = 0, motionTime = 0;
  let rotation = narrow.matches ? 90 : 0;
  s.portrait = rotation % 180 === 90;

  try {
    const saved = JSON.parse(localStorage.getItem(key));
    if (saved && saved.comments) Object.assign(review, saved);
  } catch { /* The review still works when the browser blocks storage. */ }

  function notify(text) {
    const el = byId('notice');
    el.textContent = text;
    el.hidden = false;
    clearTimeout(noticeTimer);
    noticeTimer = setTimeout(() => el.hidden = true, 2550);
  }

  function feedback(text) {
    const el = tablet.querySelector('.feedback');
    el.textContent = text;
    el.hidden = false;
    clearTimeout(feedbackTimer);
    feedbackTimer = setTimeout(() => el.hidden = true, 2150);
  }

  function chooseRoute() {
    const [design, id] = location.hash.slice(1).split('/');
    const index = concepts.findIndex(c => c.id === design);
    s.design = index < 0 ? 0 : index;
    session.changeTool(tools.some(t => t.id === id) ? id : 'pke');
  }

  function setRoute() {
    const hash = '#' + concepts[s.design].id + '/' + s.tool;
    if (location.hash !== hash) {
      try { history.replaceState(null, '', hash); } catch { /* Some file viewers block URL changes. */ }
    }
  }

  function picker() {
    byId('concepts').innerHTML = concepts.map((item,i) => `
      <button class="choice" data-review="concept" data-index="${i}" style="--tint:${item.color}"
          aria-label="${two(i+1)} ${item.name}" aria-current="${i === s.design}" title="${item.name} (${i+1})">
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
    const arrow = document.querySelector('.pager').offsetWidth;
    const gap = parseFloat(getComputedStyle(document.querySelector('.stage-area')).columnGap);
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
    byId('concepts').style.width = innerWidth > 720 ? Math.min(bench.clientWidth - 52, Math.max(855, w * scale), 1190) + 'px' : '';
  }

  function paint(force = false) {
    const { dirty, notice } = session.changes();
    if (force || dirty) {
      const active = document.activeElement;
      const target = tablet.contains(active) ? [active.dataset.act, active.dataset.value] : null;
      const oldPanel = tablet.querySelector('.overlay');
      const newTool = tablet.dataset.tool && tablet.dataset.tool !== s.tool;
      render(tablet, s);
      if (newTool) tablet.querySelector('.workspace').classList.add('changed');
      if (s.panel && (!oldPanel || (s.panel === 'call' && !oldPanel.classList.contains('radio-call')))) {
        tablet.querySelector('[data-act="close"]').focus({ preventScroll: true });
      } else if (oldPanel && !s.panel) {
        const trigger = previousAction === 'call' ? reviewButton('call') : tablet.querySelector('[data-act="' + previousAction + '"]');
        (trigger || tablet.querySelector('[data-act="evidence"]'))?.focus({ preventScroll: true });
      } else if (target) {
        const match = [...tablet.querySelectorAll('[data-act]')].find(el => el.dataset.act === target[0] && el.dataset.value === target[1]);
        (match || tablet.querySelector('.call-controls .primary:enabled') || tablet.querySelector('[data-act="close"]'))?.focus({ preventScroll: true });
      }
      if (s.panel === 'call') byId('announce').textContent = tablet.querySelector('.dispatch p').textContent;
      drawPlots(tablet, s, reduced.matches ? 1.4 : motionTime);
      setRoute();
    } else refresh(tablet, s);
    if (notice) feedback(notice);
  }

  function currentConcept() {
    document.documentElement.style.setProperty('--highlight', concepts[s.design].color);
    document.querySelectorAll('.choice').forEach((el,i) => el.setAttribute('aria-current', String(i === s.design)));
    byId('announce').textContent = concepts[s.design].name + ', ' + tools.find(t => t.id === s.tool).name;
    session.tick(0);
    paint(true);
    fit();
  }

  function updateCompare() {
    const grid = byId('comparison-grid');
    grid.replaceChildren();
    concepts.forEach((c,i) => {
      const item = document.createElement('div');
      item.className = 'compare-item';
      item.dataset.review = 'concept';
      item.dataset.index = String(i);
      item.style.setProperty('--tint', c.color);
      item.innerHTML = `<div class="mini compare-preview" inert aria-hidden="true"><div class="tablet"></div></div>
        <button class="compare-open"><small>${two(i+1)}</small>${c.name}${icon('arrow')}</button>`;
      const preview = item.querySelector('.tablet');
      const sample = { ...s, design: i, portrait: false, panel: '' };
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
      if (lost) endLoss();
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
    if (lost) endLoss();
    s.design = (index + 4) % 4;
    if (compare) comparison(false);
    else currentConcept();
    session.cue('open');
  }

  function orient(angle) {
    if (s.locked) {
      notify('Unlock the orientation on the tablet first.');
      return;
    }
    if (lost) endLoss();
    rotation = angle;
    s.portrait = angle % 180 === 90;
    session.cue('select');
    currentConcept();
  }

  async function sound() {
    const request = ++soundRequest;
    if (s.sound) {
      s.sound = false;
      GhostSound.disable();
      if (lost) reviewButton('replay').innerHTML = icon('sound') + ' Replay with sound';
    } else {
      const ready = await GhostSound.enable();
      if (request !== soundRequest) return;
      if (!ready) { notify('The browser could not start audio. Check the sound settings.'); return; }
      s.sound = true;
      if (lost) Ghost.startLoss(s, reduced.matches);
      else if (s.panel === 'call') interact('call');
      else if (!['record','idle'].includes(s.mode)) {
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

  function startLoss() {
    if (compare) comparison(false);
    session.stopTape();
    session.tick(0);
    paint();
    lost = true;
    Ghost.startLoss(s, reduced.matches);
    reviewButton('loss').lastElementChild.textContent = 'Replay';
  }

  function endLoss() {
    lost = false;
    Ghost.stopLoss();
    reviewButton('loss').lastElementChild.textContent = 'Signal loss';
    reviewButton('loss').focus({ preventScroll: true });
    session.cue('restore');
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
    document.querySelectorAll('.favorite-mark').forEach((el,i) => el.hidden = i !== review.favorite);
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
    const text = concepts.map((c,i) => [
      two(i+1) + ' / ' + c.name + (i === review.favorite ? ' (Favorite)' : ''),
      review.comments[c.id] || 'No notes.',
    ].join('\n')).join('\n\n');
    const link = document.createElement('a');
    link.href = URL.createObjectURL(new Blob(['GhostTrap review\n\n',text,'\n'], { type: 'text/plain' }));
    link.download = 'GhostTrap-notes.txt';
    link.click();
    setTimeout(() => URL.revokeObjectURL(link.href), 1500);
  }

  function reviewAction(name,index) {
    switch (name) {
      case 'prev': select(s.design - 1); break;
      case 'next': select(s.design + 1); break;
      case 'concept': select(Number(index)); break;
      case 'compare': comparison(!compare); break;
      case 'rotate': orient((rotation + 90) % 360); break;
      case 'expand': expand(); break;
      case 'sound': sound(); break;
      case 'notes': showNotes(); break;
      case 'close': notes.close(); break;
      case 'export': downloadNotes(); break;
      case 'favorite': review.favorite = review.favorite === s.design ? null : s.design; favorite(); saveReview(); break;
      case 'call':
        if (lost) endLoss();
        interact('call');
        break;
      case 'loss': startLoss(); break;
      case 'replay': if (s.sound) startLoss(); else sound(); break;
      case 'restore': endLoss(); break;
    }
  }

  function interact(name, value) {
    if (!s.panel || name === 'call') previousAction = name;
    session.action(name, value);
    session.tick(0);
    paint();
  }

  document.addEventListener('click', e => {
    const button = e.target.closest('[data-review]');
    if (button) { reviewAction(button.dataset.review, button.dataset.index); return; }
    const pad = e.target.closest('[data-act]');
    if (pad && tablet.contains(pad) && !lost) interact(pad.dataset.act, pad.dataset.value);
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
  byId('compare-tool').addEventListener('change', e => {
    session.changeTool(e.target.value);
    session.tick(0);
    updateCompare();
    setRoute();
  });

  document.addEventListener('keydown', e => {
    if (notes.open || e.ctrlKey || e.metaKey || e.altKey || e.repeat) return;
    const key = e.key.toLowerCase();
    if (key === 'escape') {
      if (lost) endLoss();
      else if (compare) comparison(false);
      else if (s.panel) interact('close');
      else if (expanded) expand();
      return;
    }
    if (e.target.matches('input, textarea, select')) return;
    const shortcut = { arrowleft: 'prev', arrowright: 'next', s: 'sound', c: 'compare', r: 'rotate', f: 'expand', l: 'loss', n: 'notes', g: 'call' }[key];
    if (/^[1-4]$/.test(key)) select(Number(key) - 1);
    else if (shortcut && !(compare && ['rotate','expand','call'].includes(shortcut)) && !(expanded && shortcut === 'compare')) {
      e.preventDefault();
      reviewAction(shortcut);
    }
  });

  function animate(now) {
    const dt = lastFrame ? now - lastFrame : 0;
    lastFrame = now;
    if (!lost && !compare && !document.hidden) {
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
    lastFrame = 0;
    if (document.hidden) {
      GhostSound.stop();
      if (s.mode !== 'record') session.stopTape();
    }
  });
  window.addEventListener('hashchange', () => {
    if (lost) endLoss();
    chooseRoute();
    if (compare) comparison(false);
    else currentConcept();
  });
  narrow.addEventListener('change', () => {
    if (!s.locked) orient(narrow.matches ? 90 : 0);
  });
  window.addEventListener('resize', fit);
  new ResizeObserver(fit).observe(byId('workbench'));
  document.querySelectorAll('[data-icon]').forEach(el => el.innerHTML = icon(el.dataset.icon));
  byId('compare-tool').innerHTML = tools.map(t => '<option value="' + t.id + '">' + t.name + '</option>').join('');
  chooseRoute();
  picker();
  currentConcept();
  requestAnimationFrame(animate);
})();
