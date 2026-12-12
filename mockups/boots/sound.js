'use strict';

(() => {
  const cue = new Audio(new URL('entry.wav', document.currentScript.src).href);
  cue.preload = 'auto';
  let version = 0;

  function stop() {
    version++;
    cue.pause();
  }

  async function play(ms = 0) {
    stop();
    const request = version;
    if (ms >= 3000) return false;
    try {
      cue.currentTime = Math.max(ms, 0) / 1000;
      await cue.play();
      return request === version;
    } catch {
      return false;
    }
  }

  window.bootAudio = {play, stop};
})();
