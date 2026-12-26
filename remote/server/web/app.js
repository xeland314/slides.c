'use strict';

const $ = (id) => document.getElementById(id);
const OFFLINE = { running: false, file: '', slide: 0, count: 0, step: 0, steps: 0, rev: 0, title: '', notes: '', root: '' };

let token = localStorage.getItem('token');
let st = OFFLINE;
let connected = false;   // el puente responde (aunque slides no esté abierto)
let inFlight = 0;        // órdenes sin respuesta: no pisar lo ya mostrado
let session = 0;         // cambia al desemparejar: descarta respuestas antiguas

// ── API ──────────────────────────────────────────────────────────────────────

class ApiError extends Error {
  constructor(status, message, slides) {
    super(message);
    this.status = status;
    this.slides = slides;
  }
}

async function request(path, { body, signal } = {}) {
  const headers = {};
  if (token) headers.Authorization = 'Bearer ' + token;
  if (body) headers['Content-Type'] = 'application/json';
  let r;
  try {
    r = await fetch(path, {
      method: body ? 'POST' : 'GET', headers, cache: 'no-store',
      body: body && JSON.stringify(body), signal: signal || AbortSignal.timeout(6000),
    });
  } catch {
    throw new ApiError(0, 'No se pudo conectar con slides-remote');
  }
  if (r.ok) return r;
  const j = await r.json().catch(() => ({}));
  throw new ApiError(r.status, j.error || 'Error HTTP ' + r.status, j.status);
}

const getJSON = async (path) => (await request(path)).json();
const postJSON = async (path, body = {}) => (await request(path, { body })).json();

// ── Emparejamiento ───────────────────────────────────────────────────────────

function showConnect(message = '') {
  session++;
  token = null;
  localStorage.removeItem('token');
  stopEvents();
  clearShots();
  if ($('picker').open) $('picker').close();
  st = OFFLINE;
  $('app').hidden = true;
  $('connect').hidden = false;
  $('pair-error').textContent = message;
  $('pin').value = '';
  $('pin').focus();
}

function showApp() {
  $('connect').hidden = true;
  $('app').hidden = false;
  render();
  listen(session);
}

const unpaired = () => showConnect('Este equipo ya no está emparejado. Escribe el PIN nuevo.');

$('pair-form').addEventListener('submit', async (e) => {
  e.preventDefault();
  const device = $('device').value.trim() || 'Navegador';
  $('pair-error').textContent = '';
  try {
    const j = await postJSON('/api/pair', { pin: $('pin').value, device });
    token = j.token;
    localStorage.setItem('token', token);
    localStorage.setItem('device', device);
    showApp();
  } catch (err) {
    $('pair-error').textContent = err.message;
    $('pin').select();
  }
});

$('unpair').addEventListener('click', async () => {
  if (!confirm('¿Desemparejar este equipo? Para volver a usarlo hará falta un PIN nuevo.')) return;
  try {
    await postJSON('/api/unpair');
  } catch (err) {
    if (err.status !== 401) return flash(err.message); // sigue emparejado en el puente
  }
  showConnect();
});

// ── Estado en vivo ───────────────────────────────────────────────────────────

let events = null;
function stopEvents() {
  if (events) events.abort();
  events = null;
}

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));

// EventSource no admite cabeceras y el token no debe ir en la URL: se lee el
// flujo con fetch. Sin datos ni pings en 40 s, la conexión está muerta.
async function listen(own) {
  let wait = 500;
  while (own === session) {
    const ctrl = events = new AbortController();
    let dead;
    const alive = () => { clearTimeout(dead); dead = setTimeout(() => ctrl.abort(), 40000); };
    try {
      alive();
      const r = await request('/api/events', { signal: ctrl.signal });
      const reader = r.body.pipeThrough(new TextDecoderStream()).getReader();
      let buf = '';
      for (;;) {
        const { value, done } = await reader.read();
        if (done) break;
        alive();
        wait = 500;
        buf += value;
        for (let i; (i = buf.indexOf('\n\n')) >= 0; buf = buf.slice(i + 2)) {
          const data = buf.slice(0, i).split('\n').filter((l) => l.startsWith('data:'))
            .map((l) => l.slice(5)).join('\n');
          if (!data || own !== session) continue;
          connected = true;
          if (inFlight === 0) st = JSON.parse(data);
          render();
        }
      }
    } catch (err) {
      if (own !== session) return;
      if (err.status === 401) return unpaired();
    } finally {
      clearTimeout(dead);
      ctrl.abort();
    }
    if (own !== session) return;
    connected = false;
    st = OFFLINE;
    render();
    await sleep(wait);
    wait = Math.min(wait * 2, 5000);
  }
}

// ── Órdenes ──────────────────────────────────────────────────────────────────

let queue = Promise.resolve(); // de una en una: el navegador podría reordenarlas

function send(path, body, own = session) {
  inFlight++;
  const run = queue.then(async () => {
    if (own !== session) return false;
    try {
      const next = await postJSON(path, body);
      if (inFlight === 1 && own === session) st = next;
      return true;
    } catch (err) {
      if (own !== session) return false;
      if (err.status === 401) { unpaired(); return false; }
      if (err.slides) st = err.slides;
      throw err;
    } finally {
      inFlight--;
      if (own === session) render();
    }
  });
  queue = run.catch(() => {});
  return run;
}

function command(action, slide) {
  if (!hasDeck()) return;
  // Con <!-- pause -->, avanzar y retroceder pasan antes por las partes
  if ((action === 'next' && st.step < st.steps) || (action === 'prev' && st.step > 0)) {
    st = { ...st, step: st.step + (action === 'next' ? 1 : -1) };
    send('/api/command', { action }).catch((err) => flash(err.message));
    return render();
  }
  const last = st.count - 1;
  const target = Math.max(0, Math.min(last,
    { next: st.slide + 1, prev: st.slide - 1, first: 0, last }[action] ?? slide));
  // Sin moverse, solo first y goto cambian algo: vuelven a la primera parte
  if (target === st.slide && !(st.step && (action === 'first' || action === 'goto'))) return;
  // Las partes y las notas llegan con la respuesta
  st = { ...st, slide: target, step: 0, steps: target === st.slide ? st.steps : 0, title: '', notes: null };
  const body = action === 'goto' ? { action, slide: target } : { action };
  send('/api/command', body).catch((err) => flash(err.message));
  render();
}

const hasDeck = () => st.running && st.file !== '' && st.count > 0;

// ── Miniaturas ───────────────────────────────────────────────────────────────

const shots = new Map(); // clave → Promise<url>
const MAX_SHOTS = 24;

function clearShots() {
  for (const p of shots.values()) p.then(URL.revokeObjectURL, () => {});
  shots.clear();
}

// step null = diapositiva completa
function shot(slide, step, rev, width) {
  const key = `${rev}/${slide}/${step}/${width}`;
  let p = shots.get(key);
  if (p) {
    shots.delete(key); // vuelve al final: se borra antes la menos usada
  } else {
    p = request(`/api/preview?slide=${slide}&width=${width}` + (step === null ? '' : `&step=${step}`)).then(async (r) => {
      if (r.headers.get('X-Slides-Rev') !== String(rev)) throw new ApiError(0, 'La presentación cambió');
      return URL.createObjectURL(await r.blob());
    });
    p.catch(() => { if (shots.get(key) === p) shots.delete(key); });
  }
  shots.set(key, p);
  if (shots.size > MAX_SHOTS) {
    const [oldKey, old] = shots.entries().next().value;
    shots.delete(oldKey);
    old.then(URL.revokeObjectURL, () => {});
  }
  return p;
}

function showShot(which, slide, step, width) {
  const img = $('img-' + which), alt = $('alt-' + which);
  const want = hasDeck() && st.rev && slide < st.count ? `${st.rev}/${slide}/${step}` : '';
  alt.textContent = want || !hasDeck() ? ''
    : slide >= st.count ? 'Fin de la presentación' : 'Actualiza slides para ver las miniaturas';
  if (!want) {
    img.dataset.want = '';
    img.removeAttribute('src');
    return;
  }
  if (img.dataset.want === want) return;
  img.dataset.want = want;
  shot(slide, step, st.rev, width).then((url) => {
    if (img.dataset.want !== want) return;
    img.src = url;
    img.alt = 'Diapositiva ' + (slide + 1);
  }, () => {
    if (img.dataset.want === want) img.dataset.want = ''; // se reintenta con el próximo estado
  });
}

// ── Pantalla ─────────────────────────────────────────────────────────────────

let notesKey = '';

function render() {
  const deck = hasDeck();
  $('state').textContent = st.running ? 'Conectado' : connected ? 'Esperando a slides' : 'Sin conexión';
  $('state').className = st.running ? 'ok' : connected ? 'wait' : '';
  $('position').textContent = deck ? `${st.slide + 1} / ${st.count}` : '–';
  $('part').textContent = deck && st.steps ? `parte ${st.step + 1} de ${st.steps + 1}` : '';
  $('file').textContent = st.file;
  document.title = deck ? `${st.slide + 1}/${st.count} · ${st.name}` : 'C-Slides · Presentador';

  $('stage').hidden = !deck;
  $('message').hidden = deck;
  $('message').textContent = st.running ? 'No hay ninguna presentación abierta. Elige una en Presentaciones.'
    : connected ? 'slides no está abierto. En la computadora que presenta ejecuta: slides --remote charla.md'
      : 'Sin conexión con slides-remote. Reintentando…';

  for (const b of document.querySelectorAll('[data-cmd]')) {
    const back = b.dataset.cmd === 'first' || b.dataset.cmd === 'prev';
    b.disabled = !deck || (back ? st.slide <= 0 && !st.step
      : st.slide >= st.count - 1 && (b.dataset.cmd === 'last' || st.step >= st.steps));
  }
  $('open').disabled = !st.running;
  $('goto').disabled = !deck;
  $('goto').max = st.count;

  // Siguiente: lo que saldrá al avanzar, sea otra parte u otra diapositiva
  const part = (n) => (n < st.steps ? n : null);
  const more = st.step < st.steps;
  showShot('now', st.slide, part(st.step), 1280);
  showShot('next', more ? st.slide : st.slide + 1, more ? part(st.step + 1) : null, 720);

  if (st.notes !== null) {
    const text = (st.notes || '').trim();
    const key = `${st.file}/${st.slide}/${text}`;
    if (key !== notesKey) {
      notesKey = key;
      $('notes').textContent = text || 'Sin notas en esta diapositiva';
      $('notes').classList.toggle('empty', !text);
      $('notes').scrollTop = 0;
    }
  }
}

let flashTimer;
function flash(message) {
  $('state').textContent = message;
  $('state').className = '';
  clearTimeout(flashTimer);
  flashTimer = setTimeout(render, 4000);
}

// ── Cronómetro y hora ────────────────────────────────────────────────────────

// base: ms acumulados antes de la última puesta en marcha; since: 0 = en pausa
let timer = JSON.parse(sessionStorage.getItem('timer') || 'null') || { base: 0, since: Date.now() };
const saveTimer = () => { sessionStorage.setItem('timer', JSON.stringify(timer)); tick(); };
const elapsed = () => timer.base + (timer.since ? Date.now() - timer.since : 0);

function tick() {
  const s = Math.max(0, Math.floor(elapsed() / 1000)), two = (n) => String(n).padStart(2, '0');
  const h = Math.floor(s / 3600);
  $('elapsed').textContent = (h ? h + ':' : '') + two(Math.floor(s / 60) % 60) + ':' + two(s % 60);
  $('elapsed').classList.toggle('paused', !timer.since);
  $('timer-toggle').textContent = timer.since ? 'Pausar' : 'Seguir';
  $('clock').textContent = new Date().toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' });
}

function toggleTimer() {
  timer = timer.since ? { base: elapsed(), since: 0 } : { base: timer.base, since: Date.now() };
  saveTimer();
}
function resetTimer() {
  timer = { base: 0, since: timer.since ? Date.now() : 0 };
  saveTimer();
}

// ── Letra de las notas ───────────────────────────────────────────────────────

let notesSize = Number(localStorage.getItem('notes-size')) || 1.5;
function zoomNotes(step) {
  notesSize = Math.max(0.9, Math.min(4, notesSize + step));
  localStorage.setItem('notes-size', notesSize);
  $('notes').style.fontSize = notesSize + 'rem';
}

// ── Lista de presentaciones ──────────────────────────────────────────────────

let items = [];

function renderList() {
  const q = $('filter').value.trim().toLowerCase();
  const found = items.filter((p) => (p.title + '\n' + p.path).toLowerCase().includes(q));
  $('list').replaceChildren(...found.map((p) => {
    const li = document.createElement('li'), b = document.createElement('button'), path = document.createElement('small');
    b.type = 'button';
    b.textContent = p.title || p.name;
    path.textContent = p.path;
    b.append(path);
    if (p.path === st.file) b.setAttribute('aria-current', 'true');
    b.addEventListener('click', () => openDeck(p.path));
    li.append(b);
    return li;
  }));
  if (!$('picker-error').textContent && !found.length) $('list').textContent = 'Ninguna coincide.';
}

async function loadList(refresh) {
  const own = session;
  $('picker-error').textContent = '';
  try {
    const j = await getJSON('/api/presentations' + (refresh ? '?refresh=1' : ''));
    if (own !== session) return;
    items = j.items || [];
    $('picker-title').textContent = 'Presentaciones en ' + j.root;
  } catch (err) {
    if (own !== session) return;
    if (err.status === 401) return unpaired();
    items = [];
    $('picker-error').textContent = err.message;
  }
  renderList();
}

async function openDeck(path) {
  try {
    if (await send('/api/open', { path })) $('picker').close();
  } catch (err) {
    $('picker-error').textContent = err.message;
  }
}

function showPicker() {
  if (!st.running || $('picker').open) return;
  $('filter').value = '';
  $('list').textContent = 'Cargando…';
  $('picker').showModal();
  $('filter').focus();
  loadList(false);
}

$('open').addEventListener('click', showPicker);
$('filter').addEventListener('input', renderList);
$('refresh').addEventListener('click', () => loadList(true));
$('picker-close').addEventListener('click', () => $('picker').close());

// ── Botones y teclado ────────────────────────────────────────────────────────

for (const b of document.querySelectorAll('[data-cmd]'))
  b.addEventListener('click', () => command(b.dataset.cmd));
$('timer-toggle').addEventListener('click', toggleTimer);
$('timer-reset').addEventListener('click', resetTimer);
$('notes-minus').addEventListener('click', () => zoomNotes(-0.2));
$('notes-plus').addEventListener('click', () => zoomNotes(0.2));
$('goto-form').addEventListener('submit', (e) => {
  e.preventDefault();
  const n = parseInt($('goto').value, 10);
  $('goto').value = '';
  $('goto').blur();
  if (n >= 1) command('goto', n - 1);
});

const KEYS = {
  ArrowRight: () => command('next'), PageDown: () => command('next'), ' ': () => command('next'), Enter: () => command('next'),
  ArrowLeft: () => command('prev'), PageUp: () => command('prev'), Backspace: () => command('prev'),
  Home: () => command('first'), End: () => command('last'),
  r: resetTimer, o: showPicker, g: () => $('goto').focus(),
  '+': () => zoomNotes(0.2), '-': () => zoomNotes(-0.2),
};

document.addEventListener('keydown', (e) => {
  if ($('app').hidden || $('picker').open || e.ctrlKey || e.altKey || e.metaKey) return;
  if (e.target.matches('input')) {
    if (e.key === 'Escape') e.target.blur();
    return;
  }
  // Con un botón enfocado, Intro y espacio lo pulsan
  if (e.target.matches('button') && (e.key === ' ' || e.key === 'Enter')) return;
  const action = KEYS[e.key.length === 1 ? e.key.toLowerCase() : e.key];
  if (!action) return;
  e.preventDefault();
  action();
});

// ── Arranque ─────────────────────────────────────────────────────────────────

$('device').value = localStorage.getItem('device') || 'Navegador';
zoomNotes(0);
saveTimer();
setInterval(tick, 500);
if (token) showApp();
else showConnect();
