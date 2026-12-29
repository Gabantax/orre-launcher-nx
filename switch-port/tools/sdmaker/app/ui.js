'use strict';
const $ = id => document.getElementById(id);
const CHOICES = ['colosseum', 'xd', 'models', 'own3ds', 'pbr', 'extras'], PATHS = ['iso', 'xdiso', 'rom', 'wii', 'out'];
const t = (key, vars) => texts.text(key, vars);
const number = (n, digits = 0) => n.toLocaleString('en-US', { minimumFractionDigits: digits, maximumFractionDigits: digits });
const size = bytes => bytes >= 1e9 ? `${number(bytes / 1e9, 1)} GB` : `${number(bytes / 1e6, bytes < 1e7 ? 1 : 0)} MB`;
function time(ms) {
  const s = Math.max(0, Math.round(ms / 1000));
  if (s < 60) return t('seconds', { s });
  if (s < 3600) return t('minutes', { m: Math.floor(s / 60), s: s % 60 });
  return t('hours', { h: Math.floor(s / 3600), m: Math.floor(s % 3600 / 60) });
}

// ---- the first page
const options = () => Object.fromEntries([...CHOICES.map(id => [id, $(id).checked]), ...PATHS.map(id => [id, $(id).value])]);
let asked = 0;
async function look() {
  const mine = ++asked, chosen = options();
  const files = chosen.models || chosen.own3ds || chosen.pbr || chosen.extras;
  $('files').classList.toggle('off', !files);
  for (const el of $('files').querySelectorAll('input, button')) el.disabled = !files;
  const seen = await maker.look(chosen);
  if (mine !== asked) return;   // (typed on meanwhile)
  const space = { need: size(seen.need), free: seen.free === null ? '?' : size(seen.free) };
  for (const id of ['iso', 'xdiso', 'rom', 'wii']) {
    const one = seen[id];
    note(id, !one ? '' : one.problem ? t(one.problem) : one.warning ? `${one.name}. ${t(one.warning)}` : one.name, one && (one.problem ? 'bad' : 'good'));
  }
  if (seen.out?.problem) note('out', t(seen.out.problem, space), 'bad');
  else note('out', seen.chosen ? t(seen.need ? 'space' : 'spaceNone', space) : '');
  for (const id of CHOICES) $(`${id}-there`).hidden = !seen.parts[id];
  $('start').disabled = !seen.ready;
}
function choose() { $('work').hidden = true; $('choose').hidden = false; look(); }
function note(id, text, kind = '') { $(`${id}-note`).textContent = text; $(`${id}-note`).className = `note ${kind || ''}`; }

// ---- the page while it works
let steps = [], began = 0, ended = 0, ticking = 0, logged = [], logDue = false;
const LOG_LINES = 1500;

function begin(list) {
  began = Date.now(); ended = 0; logged = []; $('log').textContent = '';
  steps = list.map(({ id, what, step }) => {
    const li = document.createElement('li');
    li.innerHTML = '<div class="head"><span class="name"></span><span class="state"></span></div><div class="body"><div class="bar busy"><i></i></div><div class="doing"><span class="text"></span><span class="numbers"></span></div><div class="item"></div></div>';
    const part = name => li.querySelector(`.${name}`);
    const one = { id, li, title: t(`step-${step}`, { what: t(what) }), state: 'wait', from: 0, to: 0, now: {}, el: { state: part('state'), bar: part('bar'), text: part('text'), numbers: part('numbers'), item: part('item') } };
    part('name').textContent = one.title;
    return one;
  });
  $('steps').replaceChildren(...steps.map(one => one.li));
  $('choose').hidden = true; $('work').hidden = false; $('result').hidden = true;
  for (const id of ['back', 'open', 'again']) $(id).hidden = true;
  $('stop').hidden = false; $('stop').disabled = false; $('stop').textContent = t('stop');
  $('title').textContent = t('runTitle');
  scrollTo(0, 0);
  clearInterval(ticking);
  ticking = setInterval(draw, 500);   // (the times go on even while a tool says nothing)
  draw();
}
function step(event) {
  const one = steps.find(each => each.id === event.id);
  if (!one) return;
  if (event.state === 'run' && one.state !== 'run') { one.from = Date.now(); one.li.scrollIntoView({ block: 'nearest' }); }
  if (event.state !== 'run') one.to = Date.now();
  one.state = event.state;
  one.now = event;
}
function draw() {
  const now = ended || Date.now();
  for (const one of steps) {
    one.li.className = one.state;
    const { el, now: n } = one;
    el.state.textContent = one.state === 'run' ? t('since', { time: time(now - one.from) }) : one.state === 'done' || one.state === 'warn' ? t('took', { time: time(one.to - one.from) })
      : t({ wait: 'waiting', there: 'there', failed: 'failedStep', stopped: 'stoppedStep' }[one.state]);
    if (one.state !== 'run') continue;
    const known = n.total > 0 && n.done !== undefined, share = known ? Math.min(1, n.done / n.total) : 0;
    el.bar.classList.toggle('busy', !known || !n.done);   // (moving until the first is done: that can take minutes)
    el.bar.firstElementChild.style.width = known && n.done ? `${share * 100}%` : '';
    el.text.textContent = n.key ? t(n.key, n.vars) : '';
    const say = n.bytes ? size : number;
    el.numbers.textContent = known ? [`${Math.floor(share * 100)} %`, t('of', { done: say(n.done), total: say(n.total) }), n.bytes && n.rate > 0 && t('perSecond', { rate: size(n.rate) }),
      n.left > 0 && t('left', { time: time(n.left * 1000) })].filter(Boolean).join(' · ') : '';
    el.item.textContent = n.item || '';
  }
  const at = steps.findIndex(one => one.state === 'run'), over = steps.filter(one => !['wait', 'run'].includes(one.state)).length;
  $('overall').textContent = t('total', { at: Math.min(steps.length, at < 0 ? Math.max(over, 1) : at + 1), count: steps.length, time: time(now - began) });
  if (!ended) {
    const n = steps[at]?.now || {};
    maker.progress((over + (n.total > 0 && n.done !== undefined ? Math.min(1, n.done / n.total) : 0)) / Math.max(1, steps.length));
  }
}
function log(text) {
  logged.push(text);
  if (logged.length > LOG_LINES) logged.splice(0, logged.length - LOG_LINES);
  if (logDue) return;
  logDue = true;
  setTimeout(() => {
    logDue = false;
    const box = $('log'), bottom = box.scrollHeight - box.scrollTop - box.clientHeight < 40;
    box.textContent = logged.join('\n');
    if (bottom) box.scrollTop = box.scrollHeight;
  }, 250);
}
function end(event) {
  ended = Date.now();
  $('choose').hidden = true; $('work').hidden = false;   // (it may fail before the first step)
  clearInterval(ticking);
  for (const one of steps) if (one.state === 'run') { one.state = event.state === 'stopped' ? 'stopped' : 'failed'; one.to = ended; }
  if (event.state === 'stopped') for (const one of steps) if (one.state === 'failed') one.state = 'stopped';
  draw();
  $('title').textContent = t({ done: 'doneTitle', stopped: 'stoppedTitle', failed: 'failedTitle' }[event.state]);
  const lines = [];
  let text = '';
  if (event.state === 'done') {
    text = t('copy');
    if (steps.some(one => one.id === 'models-file')) lines.push(t('copyModels'));
    if (steps.some(one => /^(own3ds|pbr)-file$/.test(one.id))) lines.push(t('copyLooks'));
    for (const each of event.warnings) lines.push(t(each.key, each.vars));
  } else if (event.state === 'stopped') text = t('goesOnLater');
  else {
    const at = steps.find(one => one.id === event.step);
    text = event.full ? t('diskFull') : [at && t('failedAt', { step: at.title }), event.message].filter(Boolean).join(' ');
    lines.push(t('goesOnLater'), t('logAt'));
    $('log-box').open = true;
  }
  $('result-text').textContent = text;
  $('result-list').replaceChildren(...lines.map(line => Object.assign(document.createElement('li'), { textContent: line })));
  $('result').hidden = false;
  $('stop').hidden = true; $('back').hidden = false;
  $('open').hidden = event.state !== 'done'; $('again').hidden = event.state === 'done';
  scrollTo(0, 0);
}

(async () => {
  maker.onEvent(event => { ({ begin: () => begin(event.steps), step: () => step(event), log: () => log(event.text), end: () => end(event) })[event.type]?.(); });
  const first = await maker.first();
  for (const el of document.querySelectorAll('[data-t]')) el.textContent = t(el.dataset.t);
  for (const id of ['colosseum', 'xd']) $(`${id}-about`).textContent = t(`${id}About`, { size: size(first.downloads[id]) });
  $('version').textContent = first.version;
  for (const id of CHOICES) { $(id).checked = first.settings[id]; $(id).addEventListener('change', look); }
  for (const id of PATHS) { $(id).value = first.settings[id]; $(id).addEventListener('input', look); }
  for (const button of document.querySelectorAll('[data-pick]')) button.addEventListener('click', async () => {
    const id = button.dataset.pick, file = await maker.pick(id, $(id).value);
    if (file) { $(id).value = file; look(); }
  });
  const go = async () => { $('start').disabled = true; if (!await maker.start(options())) choose(); };
  $('start').addEventListener('click', go);
  $('again').addEventListener('click', go);
  $('stop').addEventListener('click', () => { $('stop').disabled = true; $('stop').textContent = t('stopping'); maker.stop(); });
  $('back').addEventListener('click', choose);
  $('open').addEventListener('click', () => maker.open($('out').value));
  look();
})();
