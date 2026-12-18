// Quiz show sounds (FSD 11.2), synthesized with the Web Audio API: no audio files.
const Sound = (() => {
  let ctx, out;

  // Browsers allow audio only after a tap: call this from a click or touch handler.
  function unlock() {
    // iOS mutes Web Audio in silent mode unless the page declares media playback.
    if (navigator.audioSession) navigator.audioSession.type = 'playback';
    if (!ctx) {
      const Context = window.AudioContext || window.webkitAudioContext;
      if (!Context) return;
      ctx = new Context();
      out = ctx.createDynamicsCompressor();  // loud without clipping
      out.connect(ctx.destination);
    }
    if (ctx.state !== 'running') ctx.resume();
  }

  // One note: start and length in seconds, frequency in Hz, optionally sliding to "to".
  function tone(start, length, freq, type, volume, to) {
    const t = ctx.currentTime + start;
    const osc = ctx.createOscillator();
    const gain = ctx.createGain();
    osc.type = type;
    osc.frequency.setValueAtTime(freq, t);
    if (to) osc.frequency.linearRampToValueAtTime(to, t + length);
    gain.gain.setValueAtTime(0.0001, t);
    gain.gain.exponentialRampToValueAtTime(volume, t + 0.01);
    gain.gain.setValueAtTime(volume, t + length * 0.6);
    gain.gain.exponentialRampToValueAtTime(0.0001, t + length);
    osc.connect(gain).connect(out);
    osc.start(t);
    osc.stop(t + length);
  }

  const SOUNDS = {
    // Game show buzzer bell: one deep note that rings out.
    buzz() {
      tone(0, 0.7, 330, 'square', 0.25);
      tone(0, 0.7, 660, 'sine', 0.2);  // overtone, keeps it audible on small speakers
    },
    // Reaction game: countdown beeps and a short penalty buzz.
    tick() {
      tone(0, 0.15, 523, 'square', 0.25);
    },
    go() {
      tone(0, 0.4, 1047, 'square', 0.25);
    },
    penalty() {
      tone(0, 0.35, 165, 'sawtooth', 0.3);
    },
    // Buzzer Plus: light on (one or two), hit, next level, run over.
    lit() {
      tone(0, 0.12, 1320, 'sine', 0.45);
    },
    lit2() {
      tone(0, 0.1, 988, 'sine', 0.45);
      tone(0.11, 0.12, 1568, 'sine', 0.45);
    },
    hit() {
      SOUNDS.buzz();
    },
    level() {
      [523, 659, 784, 1047].forEach((f, i) => tone(i * 0.1, 0.2, f, 'triangle', 0.3));
    },
    over() {
      [392, 330, 262].forEach((f, i) => tone(i * 0.25, 0.4, f, 'triangle', 0.3));
    },
    // Victory: rising C major run and a held chord.
    correct() {
      [523, 659, 784].forEach((f, i) => tone(i * 0.11, 0.14, f, 'square', 0.25));
      for (const f of [1047, 784, 659]) tone(0.33, 0.7, f, 'triangle', 0.3);
    },
    // Loser: falling "wah wah wah waaah".
    wrong() {
      [311, 294, 277].forEach((f, i) => tone(i * 0.35, 0.3, f, 'sawtooth', 0.25, f * 0.96));
      tone(1.05, 0.9, 262, 'sawtooth', 0.25, 208);
    },
    // Game won: longer fanfare.
    winner() {
      [[0, 523], [0.15, 523], [0.3, 523], [0.45, 698], [0.9, 659], [1.1, 698]]
        .forEach(([start, f]) => tone(start, 0.2, f, 'square', 0.25));
      for (const f of [1047, 880, 698, 523]) tone(1.3, 1.2, f, 'triangle', 0.3);
    },
    // Reaction game won: the winning press, then the fanfare.
    buzzWinner() {
      SOUNDS.buzz();
      setTimeout(SOUNDS.winner, 700);
    },
  };

  function play(name) {
    if (ctx && SOUNDS[name]) SOUNDS[name]();
  }

  return { unlock, play };
})();
