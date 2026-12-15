'use strict';

(() => {
  const designs = [...window.primaryBoots, ...window.alternateBoots];
  const duration = 3000;
  const reducedMotion = matchMedia('(prefers-reduced-motion: reduce)');
  const get = id => document.getElementById(id);
  const preview = document.querySelector('#screen canvas');
  const strip = document.querySelector('nav');
  const title = document.querySelector('h2');
  const slider = get('time');
  const elapsed = get('elapsed');
  const toggle = get('toggle');
  const sound = get('sound');
  const all = get('all');
  const number = index => String(index + 1).padStart(2, '0');
  let selected = 0;
  let position = duration;
  let playing = false;
  let playlist = false;
  let audible = true;
  let generation = 0;
  let frame;
  let start;
  let expanded = false;
  let tabbed = false;

  function paint(canvas, index, ms) {
    const ctx = canvas.getContext('2d', { alpha: false });
    ctx.save();
    ctx.scale(canvas.width / 1280, canvas.height / 720);
    designs[index].draw(ctx, ms);
    ctx.restore();
  }

  function show(ms) {
    position = ms;
    paint(preview, selected, ms);
    const time = (ms / 1000).toFixed(3);
    elapsed.textContent = time;
    slider.value = Math.round(ms);
    slider.setAttribute('aria-valuetext', time + ' seconds');
    slider.style.setProperty('--progress', ms / duration * 100 + '%');
  }

  function label(button, text, icon) {
    button.querySelector('span').textContent = text;
    button.querySelector('use').setAttribute('href', '#' + icon);
  }

  function updateControls() {
    const action = playing ? 'Pause' : position === duration && generation ? 'Replay' : 'Play';
    label(toggle, action, action.toLowerCase());
    toggle.title = get('screen').title = action + ' (Space)';
    get('screen').setAttribute('aria-label', action + ' the boot screen');
    label(all, playlist ? 'Stop all' : 'Play all', playlist ? 'pause' : 'list');
    all.title = playlist ? 'Stop playback (A)' : 'Play all six boot screens (A)';
    label(sound, audible ? 'Sound on' : 'Sound off', audible ? 'unmuted' : 'muted');
    sound.setAttribute('aria-pressed', audible);
    sound.title = audible ? 'Turn off sound (S)' : 'Turn on sound (S)';
  }

  function select(index) {
    selected = (index + designs.length) % designs.length;
    for (const [i, button] of Array.from(strip.children).entries()) {
      if (i === selected) button.setAttribute('aria-current', 'true');
      else button.removeAttribute('aria-current');
    }
    title.replaceChildren(...strip.children[selected].lastChild.cloneNode(true).childNodes);
  }

  function stop() {
    // An earlier audio request can finish after a new selection.
    generation++;
    cancelAnimationFrame(frame);
    window.bootAudio.stop();
    playing = false;
    playlist = false;
    updateControls();
  }

  function tick(now) {
    const ms = Math.min(duration, Math.max(0, now - start));
    show(ms);
    if (ms < duration) frame = requestAnimationFrame(tick);
    else if (playlist && selected + 1 < designs.length) play(selected + 1, 0, true);
    else stop();
  }

  async function play(index, offset = 0, sequence = false) {
    stop();
    const id = generation;
    select(index);
    playing = true;
    playlist = sequence;
    updateControls();
    show(offset);
    if (audible && offset < duration) {
      const ok = await window.bootAudio.play(offset).catch(() => false);
      if (id !== generation) return;
      if (!ok) {
        audible = false;
        get('notice').textContent = 'Sound is unavailable. Select Sound to try again.';
        updateControls();
      }
    }
    start = performance.now() - offset;
    frame = requestAnimationFrame(tick);
  }

  function change(index) {
    if (!reducedMotion.matches) return play(index);
    stop();
    select(index);
    show(duration);
    updateControls();
  }

  function playOrPause() {
    if (playing) stop();
    else play(selected, position < duration ? position : 0);
  }

  function changeSound() {
    audible = !audible;
    get('notice').textContent = '';
    if (!audible) window.bootAudio.stop();
    else if (playing && position < duration) play(selected, position, playlist);
    updateControls();
  }

  function expand() {
    expanded = !expanded;
    document.body.classList.toggle('expanded', expanded);
    const button = get('size');
    const action = expanded ? 'Return to the boot screens' : 'Expand the preview';
    button.setAttribute('aria-label', action);
    button.title = action + (expanded ? ' (Esc)' : ' (F)');
    button.querySelector('use').setAttribute('href', expanded ? '#shrink' : '#expand');
    button.focus({ preventScroll: true });
  }

  for (const [index, design] of designs.entries()) {
    const button = document.createElement('button');
    button.className = 'choice';
    button.title = design.name + ' (' + (index + 1) + ')';
    const thumb = document.createElement('canvas');
    thumb.width = 448;
    thumb.height = 252;
    thumb.setAttribute('aria-hidden', 'true');
    const caption = document.createElement('span');
    caption.className = 'caption';
    const id = document.createElement('b');
    id.textContent = number(index) + ' ';
    caption.append(id, design.name);
    button.append(thumb, caption);
    button.onclick = () => change(index);
    strip.append(button);
  }

  slider.oninput = () => {
    if (playing) stop();
    show(Number(slider.value));
    updateControls();
  };
  toggle.onclick = get('screen').onclick = playOrPause;
  get('previous').onclick = () => change(selected - 1);
  get('next').onclick = () => change(selected + 1);
  sound.onclick = changeSound;
  get('size').onclick = expand;
  all.onclick = () => playlist ? stop() : play(0, 0, true);
  document.addEventListener('visibilitychange', () => {
    if (document.hidden && playing) stop();
  });
  document.addEventListener('pointerdown', () => { tabbed = false; });
  document.addEventListener('keydown', event => {
    // Keep Space available for buttons that the user selects with Tab.
    if (event.key === 'Tab') {
      tabbed = true;
      return;
    }
    if (event.altKey || event.metaKey || event.ctrlKey || event.repeat) return;
    const key = event.key.toLowerCase();
    if (key === ' ') {
      if (tabbed && event.target.matches('button')) return;
      playOrPause();
    } else if (key === 'arrowleft' || key === 'arrowright') {
      if (event.target === slider) return;
      change(selected + (key === 'arrowleft' ? -1 : 1));
    } else if (/^[1-6]$/.test(key)) change(Number(key) - 1);
    else if (key === 's') changeSound();
    else if (key === 'a') all.click();
    else if (key === 'f' || (key === 'escape' && expanded)) expand();
    else return;
    tabbed = false;
    event.preventDefault();
  });

  select(0);
  show(duration);
  // Canvas text does not update automatically when a local font loads.
  Promise.all(['600 16px Barlow', '700 16px Barlow', '800 16px Barlow', '500 16px Plex']
    .map(font => document.fonts.load(font))).then(() => {
    strip.querySelectorAll('canvas').forEach((canvas, index) => paint(canvas, index, duration));
    show(position);
  });
})();
