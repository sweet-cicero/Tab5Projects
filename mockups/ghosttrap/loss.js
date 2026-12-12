'use strict';

(() => {
  const duration = 3000;
  // The sound generator compresses the original 5.6-second cue to fit the title.
  const timeScale = duration / 5600;

  function draw(canvas, state, elapsed, reduced) {
    if (elapsed >= duration) return false;
    const { portrait } = state;
    const width = portrait ? 720 : 1280;
    const height = portrait ? 1280 : 720;
    if (canvas.width !== width || canvas.height !== height) {
      canvas.width = width;
      canvas.height = height;
    }
    const ctx = canvas.getContext('2d', { alpha: false });
    ctx.save();
    window.GhostBootArt.iceCut(ctx, reduced ? duration : Math.max(0, elapsed), portrait);
    ctx.restore();
    return true;
  }

  Ghost.boot = { draw, timeScale };
})();
