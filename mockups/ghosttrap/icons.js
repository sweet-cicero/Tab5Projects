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
    port: '<path d="M8 2v5m8-5v5M5 7h14v5l-4 5H9l-4-5zM12 17v5M5 10h14"/>',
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
    case: '<path d="M2 7h20v13H2zm6 0V4h8v3m-14 5h20M7 10v4m10-4v4"/>',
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
    { id: 'radio', name: 'Radio Link', color: '#78fbc2', ink: '#daffeb', base: '#04130f',
      focus: 'The operator and the unknown caller flank the radio dial. The trace responds when a new word arrives.',
      try: 'Select Scan word. Open the word log to check the last four results.' },
    { id: 'radar', name: 'Echo Radar', color: '#ffb552', ink: '#fff0d9', base: '#17100a',
      focus: 'The radar places changes in sound, vibration, and radio signals on a floor plan. The positions are illustrative.',
      try: 'Select a marker to inspect a signal. Select Test spike to see the radar response.' },
    { id: 'kit', name: 'Field Kit', color: '#e3e9a0', ink: '#fcf9df', base: '#1a1e13',
      focus: 'The equipment list stays beside the selected instrument. A bright bar marks the active tool.',
      try: 'Open Music Box. Arm the sensor. After three seconds, select Test step to trigger a photo.' },
    { id: 'night', name: 'Night Watch', color: '#8ad9ff', ink: '#f0faff', base: '#051424',
      focus: 'The camera fills the display. The controls stay near the edges to keep the center clear.',
      try: 'Open Trap Cam. Select a filter and take a photo. Open Evidence to inspect the photo.' },
  ];

  const tools = [
    { id: 'pke', name: 'PKE Hub' }, { id: 'evp', name: 'EVP Lab' },
    { id: 'music', name: 'Music Box' }, { id: 'camera', name: 'Trap Cam' },
    { id: 'rf', name: 'RF & Drain' }, { id: 'port', name: 'Port A' },
  ];

  // The single-file export supplies an embedded image for each name.
  const image = name => window.ghostImages?.[name] || 'ghosttrap/assets/' + name + '.webp';
  return { icon, concepts, tools, image };
})();
