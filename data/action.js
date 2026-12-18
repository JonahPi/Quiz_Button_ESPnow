// Buzzer Plus on /master: setup, run and result (FSD_BuzzerPlus.md).
const Action = (() => {
  const $ = id => document.getElementById(id);
  const skipped = new Set();  // buzzers the player has unticked

  const slotName = (state, slot) => {
    if (slot === 0) return 'Hub';
    const d = state.devices.find(d => d.id === slot);
    return d ? 'Buzzer ' + d.mac.slice(-5) : 'Buzzer ' + slot;
  };
  const seconds = ms => (ms / 1000).toFixed(3) + ' s';
  const clock = s => Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');
  const selected = () => [...$('apBuzzers').querySelectorAll('input')].filter(b => b.checked).map(b => Number(b.value));

  function checkStart() {
    const n = selected().length;
    $('apStart').disabled = n < 3 || n > 8;
    $('apHint').textContent = n < 3 ? 'At least 3 buzzers are needed.' : n > 8 ? 'At most 8 buzzers.' : '';
  }

  // Rebuilt on every state; the unticked ones are remembered.
  function buzzerList(state) {
    const slots = [{ id: 0, online: true }, ...state.devices];
    $('apBuzzers').replaceChildren(...slots.map(d => {
      const label = document.createElement('label');
      const box = document.createElement('input');
      box.type = 'checkbox';
      box.value = d.id;
      box.checked = d.online && !skipped.has(d.id);
      box.disabled = !d.online;
      box.onchange = () => { box.checked ? skipped.delete(d.id) : skipped.add(d.id); checkStart(); };
      label.append(box, ' ' + slotName(state, d.id) + (d.online ? '' : ' (offline)'));
      return label;
    }));
  }

  function render(state) {
    const a = state.action;
    const running = !['IDLE', 'OVER'].includes(a.phase);
    $('apSetup').hidden = running;
    $('apStop').hidden = !running;
    $('apStop').disabled = false;
    $('apResult').hidden = a.phase !== 'OVER';
    for (const el of $('apSetup').querySelectorAll('select, input[type=number]')) el.disabled = false;
    buzzerList(state);
    checkStart();
    $('apMinutes').parentElement.hidden = $('apKind').value !== 'workout';

    const status = a.workout ? 'Time ' + clock(a.leftS) : '❤'.repeat(a.lives) + '♡'.repeat(3 - a.lives);
    $('banner').textContent = {
      IDLE: 'Buzzer Plus',
      COUNTDOWN: a.countdown || 'GO!',
      PAUSED: 'Paused: ' + a.missing.map(s => slotName(state, s)).join(', ') + ' is not answering',
      BREAK: 'Level ' + a.level,
      OVER: 'Score ' + a.score,
    }[a.phase] ?? 'Level ' + a.level + ' · ' + a.score + ' points · ' + status;

    if (a.phase !== 'OVER') return;
    const lines = [
      'Level reached: ' + a.level,
      'Hits: ' + a.hits + ', missed lights: ' + a.misses + ', wrong buzzer: ' + a.wrong,
      'Duration: ' + clock(a.durationS) + ', ' + (a.workout ? 'workout' : 'challenge') + ', ' +
        ['easy', 'normal', 'hard'][a.difficulty] + ', two lights from level ' + a.doubleLevel,
      a.avgMs ? 'Reaction time: average ' + seconds(a.avgMs) + ', best ' + seconds(a.bestMs) : '',
      ...a.buzzers.map(b => slotName(state, b.id) + ': ' + seconds(b.avgMs) + ' (' + b.hits + ' hits)'),
    ];
    $('apResult').textContent = lines.filter(Boolean).join('\n');
  }

  function init(send) {
    $('apKind').onchange = () => { $('apMinutes').parentElement.hidden = $('apKind').value !== 'workout'; };
    $('apStop').onclick = () => send('actionStop');
    $('apStart').onclick = () => send('actionStart', {
      workout: $('apKind').value === 'workout',
      minutes: Number($('apMinutes').value),
      difficulty: Number($('apDifficulty').value),
      doubleLevel: Number($('apDouble').value) || 6,
      mask: selected().reduce((m, slot) => m | (1 << slot), 0),
    });
  }

  return { init, render };
})();
