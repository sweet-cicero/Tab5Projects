'use strict';

window.Ghost = (() => {
  const paths = {
    muted: '<path d="M3 9h4l5-4v14l-5-4H3zM16 9l6 6m-6 0 6-6"/>',
    sound: '<path d="M3 9h4l5-4v14l-5-4H3zM16 9q3 3 0 6m3-9q6 6 0 12"/>',
    grid: '<path d="M3 3h7v7H3zm11 0h7v7h-7zM3 14h7v7H3zm11 0h7v7h-7z"/>',
    notes: '<path d="M19 13v7a1 1 0 0 1-1 1H4a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1h7M17 4l3 3m-1.5-4.5 3 3L13 14l-4 1 1-4z"/>',
    left: '<path d="m15.5 5-7 7 7 7"/>',
    right: '<path d="m8.5 5 7 7-7 7"/>',
    tablet: '<rect x="2" y="5" width="20" height="14" rx="2"/><path d="M18.5 11v2"/>',
    play: '<path d="m6 4 13 8-13 8z"/>',
    stop: '<path d="M5 5h14v14H5z" fill="currentColor"/>',
    rotate: '<path d="M3 10V5h5m-5 0 3 3m15 6v5h-5m5 0-3-3"/><rect x="7" y="4" width="10" height="16" rx="1.5" transform="rotate(42 12 12)"/>',
    expand: '<path d="M8 4H4v4m12-4h4v4M8 20H4v-4m12 4h4v-4"/>',
    shrink: '<path d="M4 9h5V4m11 5h-5V4M4 15h5v5m11-5h-5v5"/>',
    close: '<path d="m5 5 14 14M5 19 19 5"/>',
    download: '<path d="M12 3v12m-5-5 5 5 5-5M3 16v5h18v-5"/>',
    star: '<path d="m12 2 3 6.5 7 1-5 5 1.2 7-6.2-3.4-6.2 3.4 1.2-7-5-5 7-1z"/>',
    pke: '<path d="M2 12h4l2-5 3 12 3-15 3 11 2-3h3"/>',
    radio: '<circle cx="12" cy="10" r="2.2" fill="currentColor"/><path d="m8 21 4-11 4 11m-6.5-3.5h5M7.6 5.7a6.2 6.2 0 0 0 0 8.6m8.8-8.6a6.2 6.2 0 0 1 0 8.6M4.5 3a10.3 10.3 0 0 0 0 14m15-14a10.3 10.3 0 0 1 0 14"/>',
    evp: '<rect x="9" y="2" width="6" height="13" rx="3"/><path d="M5 10v2a7 7 0 1 0 14 0v-2m-7 9v3m-4 0h8"/>',
    music: '<path d="M9 17V6l12-3v12M9 9l12-3"/><ellipse cx="6" cy="18" rx="3.1" ry="2.5"/><ellipse cx="18" cy="15" rx="3.1" ry="2.5"/>',
    camera: '<path d="M2 7h5l2-3h6l2 3h5v13H2z"/><circle cx="12" cy="13" r="4"/><path d="M18 10h.5"/>',
    rf: '<circle cx="12" cy="12" r="2" fill="currentColor"/><path d="m12 12 7.5-7.5M15 2.6a10 10 0 1 0 6.4 6.3M13 6a6 6 0 1 0 5 5"/>',
    port: '<g stroke="none"><path fill="#ff5558" d="M1 5h22v14h-4v-3h-2v3H7v-3H5v3H1z"/><path fill="#4d0b14" d="M3 7h18v9H3z"/><path fill="#fff" d="M5 10h2v3H5zm4 0h2v3H9zm4 0h2v3h-2zm4 0h2v3h-2z"/></g>',
    moon: '<path d="M21 14A9.2 9.2 0 0 1 10 3a9.2 9.2 0 1 0 11 11Z"/>',
    sun: '<circle cx="12" cy="12" r="4"/><path d="M12 2v3m0 14v3M2 12h3m14 0h3M5 5l2 2m10 10 2 2M5 19l2-2M17 7l2-2"/>',
    lock: '<rect x="5" y="10" width="14" height="11" rx="1"/><path d="M8 10V7a4 4 0 0 1 8 0v3m-4 4v3"/>',
    unlock: '<rect x="5" y="10" width="14" height="11" rx="1"/><path d="M8 10V7a4 4 0 0 1 8 0m-4 7v3"/>',
    folder: '<path d="M3 5h7l2 2h9v12H3zM3 10h18"/>',
    time: '<circle cx="12" cy="12" r="9.5"/><path d="M12 6v6l3 2"/>',
    battery: '<rect x="1" y="6" width="19" height="12" rx="1"/><path d="M23 10v4"/><path fill="currentColor" stroke="none" d="M3.5 8.5H16v7H3.5z"/>',
    signal: '<path d="M4 18v-2m5 2v-5m5 5V9m5 9V5" stroke-width="3" stroke-linecap="square"/>',
    sweep: '<path d="M3 10a9 9 0 0 1 15-5l2.5 2.5m0-5v5h-5M21 14a9 9 0 0 1-15 5l-2.5-2.5m0 5v-5h5"/>',
    zero: '<circle cx="12" cy="12" r="7"/><path d="M12 2v6m0 8v6M2 12h6m8 0h6"/>',
    bolt: '<path d="M14 2 4.5 13h6L9 22l10-12h-6z"/>',
    scan: '<path d="M3 8V4h5m8 0h5v4M3 16v4h5m8 0h5v-4M2 12h20"/>',
    log: '<path d="M8 6h13M8 12h13M8 18h13M3 6h.5M3 12h.5M3 18h.5"/>',
    tick: '<path d="m3 12 6 6L21 6"/>',
    rec: '<circle cx="12" cy="12" r="7" fill="currentColor"/>',
    reverse: '<path d="m12 5-9 7 9 7zm9 0-9 7 9 7z"/>',
    phones: '<path d="M3 16v-4a9 9 0 0 1 18 0v4M3 13h4v7H5a2 2 0 0 1-2-2zm18 0h-4v7h2a2 2 0 0 0 2-2z"/>',
    home: '<path d="m2 11 10-8 10 8M5 9v12h5v-7h4v7h5V9"/>',
    help: '<circle cx="12" cy="12" r="10"/><path d="M9 9a3 3 0 0 1 6 0c0 2-3 2.5-3 5m0 3h.01"/>',
    more: '<path d="M5 12h14M12 5v14"/>',
    less: '<path d="M5 12h14"/>',
    infinite: '<path d="M12 12c-2-3-4-5-6-5a5 5 0 0 0 0 10C10 17 14 7 18 7a5 5 0 0 1 0 10c-2 0-4-2-6-5Z"/>',
    card: '<path d="M4 22V7l5-5h11v20zM9 10V7m3 3V5m3 5V5m3 5V5"/>',
    temp: '<path d="M9 13V5a3 3 0 0 1 6 0v8a5 5 0 1 1-6 0zm3-4v8"/><circle cx="12" cy="17" r="1.4"/>',
    trash: '<path d="M3 6h18M9 6V3h6v3m-10 0 1 15h12l1-15m-9 4v7m4-7v7"/>',
    peak: '<path d="m2 18 7-11 4 7 3-4 6 8M2 4h20"/>',
    vibration: '<path d="M2 13h4l2-7 3 14 3-17 3 14 2-4h3"/>',
    motion: '<path d="M3 9V4h5m8 0h5v5M3 15v5h5m8 0h5v-5M7 12h10m-4-4 4 4-4 4"/>',
    trend: '<path d="M3 3v18h18M6 15l5-6 4 3 6-7"/>',
    arrow: '<path d="M3 12h17m-7-7 7 7-7 7"/>',
    mark: '<path d="M4 7V4h4m8 0h4v3M4 17v3h4m8 0h4v-3"/><circle cx="12" cy="12" r="4"/>',
    pause: '<path d="M8 4v16m8-16v16" stroke-width="4" stroke-linecap="butt"/>',
    radioWaves: '<path d="M3 10v4m4-8v12m5-16v20m5-16v12m4-8v4"/>',
    reset: '<path d="M3 4v6h6M3 10a9 9 0 1 1 1 7"/>',
    clock: '<circle cx="12" cy="12" r="9.5"/><path d="M12 6v6l3 2"/>',
  };
  function icon(key) {
    return '<svg class="ic" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linejoin="round" stroke-linecap="round" aria-hidden="true">' + paths[key] + '</svg>';
  }

  const concepts = [
    { id: 'radio', name: 'Signal Scope', color: '#64f5bf', ink: '#effbf7', base: '#071411',
      focus: 'The graph shows the last eight seconds. The large number shows the current PKE level.',
      try: 'Select Test spike. Select Hold to inspect the peak. Select Resume to continue.' },
    { id: 'radar', name: 'Peak Dial', color: '#ffb94f', ink: '#fff6e8', base: '#171511',
      focus: 'The arc follows the current reading. The white marker keeps the highest reading.',
      try: 'Select Test spike. When the level falls, compare the arc with the peak marker.' },
    { id: 'kit', name: 'Field Meter', color: '#d3f07f', ink: '#f5f8ee', base: '#151b18',
      focus: 'A light display and large digits make the reading easy to see at a distance.',
      try: 'Select Zero. Watch the level rise from the new baseline.' },
    { id: 'night', name: 'Trace View', color: '#6bd6ff', ink: '#edf6ff', base: '#08121e',
      focus: 'Four traces show when each sensor changes. Each trace has its own scale.',
      try: 'Select Test spike. Select Hold to compare the four traces. Select a trace to open its tool.' },
  ];

  const tools = [
    { id: 'home', name: 'Home' },
    { id: 'pke', name: 'PKE Meter' }, { id: 'evp', name: 'EVP Lab' },
    { id: 'music', name: 'Music Box' }, { id: 'camera', name: 'Trap Cam' },
    { id: 'rf', name: 'RF & Drain' }, { id: 'port', name: 'Port A' },
  ];

  // The single-file export supplies an embedded image for each name.
  const image = name => window.ghostImages?.[name] || 'ghosttrap/assets/' + name + '.webp';
  return { icon, concepts, tools, image };
})();
