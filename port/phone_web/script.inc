R"BUZZ((() => {
  'use strict';
  const $ = id => document.getElementById(id);
  const store = {get(k) {try {return localStorage.getItem(k);} catch {return null;}}, set(k,v) {try {localStorage.setItem(k,v);} catch {}}, remove(k) {try {localStorage.removeItem(k);} catch {}}};
  const key = 'buzz-phone-v1';
  let saved; try {saved = JSON.parse(store.get(key) || 'null');} catch {}
  // No pairing key: the plain local address (QR code or a bookmark) is enough.
  // Older QR codes carried a key in the fragment; drop it so bookmarks stay clean.
  if (location.hash) history.replaceState(null, '', location.pathname);
  let session = null, held = 0, pending = 0, seq = 0;
  let busy = false, healthy = false, failedAt = 0, stopped = false, lobbyBusy = false, joining = false;
  // Ready but not yet a player: any number of phones can wait here. The first
  // button press takes the next free player place (first come, first served).
  let waiting = false, startup = false;
  const menuActions = [];
  const arrows = ['up', 'down', 'left', 'right'];
  let menuOpen = false;
  function browserLocale(browser) {
    for (const tag of [...(browser.languages || []), browser.language]) {
      if (!tag) continue;
      const parts = tag.toLowerCase().replace(/_/g, '-').split('-');
      const code = parts[0];
      if (code === 'pt' && (parts[1] === 'br' || (parts[1] === 'latn' && parts[2] === 'br'))) return 'pt-BR';
      if (code === 'nb' || code === 'nn') return 'no';
      if (Object.prototype.hasOwnProperty.call(phoneLocales, code)) return code;
    }
    return 'en';
  }
  // The language outlives a player reservation, including after Leave.
  const languageKey = 'buzz-phone-language';
  const picker = $('language');
  const preferred = store.get(languageKey);
  let t, connectionKey = 'connecting', messageKey = '', ping = null;
  for (const [code, row] of Object.entries(phoneLocales)) {
    const option = document.createElement('option');
    option.lang = option.value = code;
    option.textContent = row.nativeName;
    picker.appendChild(option);
  }
  picker.value = Object.prototype.hasOwnProperty.call(phoneLocales, preferred) ? preferred : '';

  function renderConnection() {
    $('connection').textContent = t[connectionKey].replace('{n}', session ? session.player + 1 : '');
  }
  function message(key) {
    messageKey = key;
    $('message').textContent = key ? t[key] : '';
  }
  function renderController() {
    const remote = !!session && menuOpen && !$('pause').hidden;
    $('remote').hidden = !remote;
    $('buttons').hidden = $('answer-hint').hidden = remote;
    $('pause').textContent = menuOpen ? '▶ ' + t.resume : 'Ⅱ ' + t.menu;
    $('latency').textContent = waiting ? t.waiting : ping === null ? t.connecting : t.ping + ' ' + ping + ' ms';
  }
  function applyLanguage() {
    const detected = browserLocale(navigator);
    const lang = picker.value || detected;
    t = phoneLocales[lang];
    document.documentElement.lang = lang;
    document.title = 'Buzz! · ' + t.tag;
    for (const id of arrows) $(id).setAttribute('aria-label', t[id]);
    picker.setAttribute('aria-label', t.language);
    $('automatic').textContent = t.automatic + ' · ' + phoneLocales[detected].nativeName;
    $('locale-name').textContent = t.nativeName;
    for (const node of document.querySelectorAll('[data-text]')) node.textContent = t[node.dataset.text];
    $('name').placeholder = t.name;
    renderConnection();
    renderController();
    message(messageKey);
  }
  picker.addEventListener('change', () => {
    if (picker.value) store.set(languageKey, picker.value);
    else store.remove(languageKey);
    applyLanguage();
  });
  window.addEventListener('languagechange', applyLanguage);
  applyLanguage();

  function joinError(status) {
    switch (status) {
      case 400: return 'invalid';
      case 401: return 'released';
      case 409: return 'full';
      case 423: return 'locked';
      case 425: return 'wait';
      default: return 'failed';
    }
  }
  $('pause').addEventListener('click', () => {
    if (!session || !healthy || $('pause').hidden) return;
    clearHeld();
    menuActions.push(menuOpen ? 'resume' : 'open');
    send();
  });
  const controls = [...arrows, 'accept', 'back'];
  for (const id of controls) $(id).addEventListener('click', () => {
    if (!session || !healthy || $('remote').hidden || menuActions.length >= 8) return;
    menuActions.push(id);
    send();
  });
  let attempt = '';
  const pointers = new Map(), buttons = [...document.querySelectorAll('.buzzer')];
  function connection(key, state) {connectionKey = key; renderConnection(); $('connection').className = state || '';}
  function remember(value) {saved = value; if(value) store.set(key, JSON.stringify(value)); else store.remove(key);}
  async function api(path, data, timeout = 1600) {
    const abort = new AbortController(), timer = setTimeout(() => abort.abort(), timeout);
    try {
      const response = await fetch('/api/' + path, {method:'POST', headers:{'X-Buzz-Controller':'1'}, body:new URLSearchParams(data), cache:'no-store', signal:abort.signal});
      const result = await response.json();
      if (!response.ok) {const e = new Error(t.failed); e.status = response.status; throw e;}
      return result;
    } finally {clearTimeout(timer);}
  }
  function showButtons(active) {healthy = active; controls.forEach(id => $(id).disabled = !active); $('buttons').classList.toggle('inactive', !active); buttons.forEach(b => b.disabled = !active);}
  function renderHeld() {buttons.forEach(b => b.classList.toggle('pressed', !!(held & Number(b.dataset.bit))));}
  function clearHeld() {menuActions.length = 0; held = 0; pending = 0; pointers.clear(); renderHeld();}
  function endSession(text) {
    clearHeld(); $('pause').hidden = true; session = null; stopped = true; showButtons(false);
    renderController(); connection(text, 'offline'); message('restore');
    $('retry').hidden = false;
  }
  async function send() {
    if (!session || busy || stopped) return;
    // One request in flight. Edges occurring while it is in flight are retained,
    // even when a finger lifts before the previous acknowledgement arrives.
    busy = true;
    const current = session, pressed = pending, state = held, sequence = ++seq;
    pending = 0;
    const start = performance.now();
    try {
      const menu = menuActions.shift();
      const result = await api('input', {control:current.control,seq:sequence,held:state,pressed,...(menu ? {menu} : {})}, 1000);
      if (session !== current) return;
      // A host handoff alone must preserve touches and pending answer edges.
      if (menuOpen !== !!result.menu || (menuOpen && $('pause').hidden !== !result.host)) clearHeld();
      else if (!result.host) menuActions.length = 0;
      menuOpen = !!result.menu;
      $('pause').hidden = !result.host;
      failedAt = 0;
      connection('connected', 'online');
      ping = Math.round(performance.now() - start);
      renderController();
      if (!document.hidden) showButtons(true);
    } catch(e) {
      if (session !== current) return;
      clearHeld(); showButtons(false);
      if (e.status === 401 || e.status === 409) {endSession('ended'); return;}
      // Never retry an unacknowledged press: its delivery is uncertain. The next
      // packet sends a neutral state; old sequence numbers cannot replay answers.
      connection('reconnecting', 'offline');
      if (!failedAt) failedAt = Date.now();
      if (Date.now() - failedAt > 10000) endSession('offline');
    } finally {
      busy = false;
      if (session && !stopped && (held !== state || pending || menuActions.length)) queueMicrotask(send);
    }
  }
  async function lobby() {
    if (session || (waiting && !startup) || lobbyBusy || joining) return;
    lobbyBusy = true;
    try {
      const data = await api('lobby', {});
      if (session || joining) return;
      startup = !!data.startup;
      if (waiting) {readyStatus(); return;}
      // No player picking: the first press after getting ready takes a free place.
      const full = data.players.every(p => p.reserved);
      connection(data.locked ? 'locked' : full ? 'full' : 'found', data.locked ? '' : 'online');
      $('join').disabled = data.locked;
    } catch(e) {connection('offline', 'offline'); $('join').disabled = true;}
    finally {lobbyBusy = false;}
  }
  async function releaseClaim(body) {
    try {await api('leave', body);}
    catch(e) {if (e.status !== 401) message('cancelError');}
  }
  // claim: called by the first button press while waiting. That press (and a
  // still-held button) is delivered once the player place is granted.
  async function join(resume, claim) {
    if (claim && startup && !(pending & 1)) {clearHeld(); return;}
    if(joining) return; joining = true; $('join').disabled = true; $('retry').hidden = true; message('');
    const name = $('name').value.trim();
    let request = '';
    try {
      if (claim) {
        // Keep one unpredictable identity across transport retries, even on HTTP LANs.
        if (!attempt) {
          attempt = Array.from(crypto.getRandomValues(new Uint8Array(16)), b => b.toString(16).padStart(2,'0')).join('');
          remember({name, attempt});
        }
        request = attempt;
      }
      const data = await api('join', {resume:resume || '', player:'auto', name, attempt:request});
      if (claim && request !== attempt) {
        await releaseClaim({control:data.control});
        return;
      }
      attempt = '';
      if (!claim) clearHeld();
      seq = 0; failedAt = 0; stopped = false; waiting = false; session = data;
      remember({resume:data.resume, name:data.name});
      message('');
      $('identity').textContent = 'P' + (data.player + 1) + ' · ' + data.name;
      $('lobby').hidden = true; $('controller').hidden = false;
      document.body.classList.add('playing');
      connection('connecting'); if (!claim) showButtons(false); send();
    } catch(e) {
      if (claim) {
        if (request !== attempt) {
          if (!e.status) await releaseClaim({attempt:request});
          return;
        }
        clearHeld();
        if (e.status === 425 && startup) {startup = false; readyStatus();}
        message(joinError(e.status));
        return;
      }
      message(joinError(e.status));
      if (e.status === 401) {
        getReady();
        message('released');
      }
      else if (resume) {$('retry').hidden = false;}
    } finally {joining = false; if(!session && !waiting) lobby();}
  }
  function readyStatus() {
    connection(startup ? 'startup' : 'ready', 'online');
    showButtons(!document.hidden);
  }
  function getReady() {
    const name = $('name').value.trim();
    $('pause').hidden = true; waiting = true; session = null; stopped = false; clearHeld(); remember({name,attempt});
    $('identity').textContent = name;
    $('lobby').hidden = true; $('controller').hidden = false; document.body.classList.add('playing'); message('');
    ping = null; menuOpen = false; renderController(); readyStatus();
  }
  $('join-form').addEventListener('submit', e => {e.preventDefault();
    if (!$('name').value.trim()) {
      message('invalid');
      $('name').focus();
      return;
    }
    getReady();});
  $('retry').addEventListener('click', () => {session = null; if(saved && saved.resume) join(saved.resume); else {$('controller').hidden = true; $('lobby').hidden = false; document.body.classList.remove('playing'); stopped = false; lobby();}});
  function pointerEnd(e) {
    if (!pointers.has(e.pointerId)) return;
    e.preventDefault(); pointers.delete(e.pointerId); held = 0; for(const bit of pointers.values()) held |= bit; renderHeld(); send();
  }
  buttons.forEach(b => {
    b.addEventListener('pointerdown', e => {
      e.preventDefault(); if (!$('remote').hidden || !healthy || (!session && !waiting) || stopped || (e.pointerType === 'mouse' && e.button !== 0)) return;
      const bit = Number(b.dataset.bit); pointers.set(e.pointerId, bit); b.setPointerCapture(e.pointerId);
      pending |= bit & ~held; held |= bit; renderHeld();
      if(navigator.vibrate) navigator.vibrate(15);
      if (waiting && !session) join('', true); else send();
    });
    b.addEventListener('pointerup', pointerEnd); b.addEventListener('pointercancel', pointerEnd); b.addEventListener('lostpointercapture', pointerEnd);
    b.addEventListener('contextmenu', e => e.preventDefault());
    // Keyboard and assistive-technology activation produces an isolated tap.
    b.addEventListener('click', e => {if (e.detail === 0 && healthy && $('remote').hidden) {pending |= Number(b.dataset.bit); if (waiting && !session) join('', true); else send();}});
  });
  function suspend() {clearHeld(); showButtons(false); send();}
  document.addEventListener('visibilitychange', () => {suspend(); if (!document.hidden && session && !stopped) {connection('reconnecting'); send();} else if (!document.hidden && waiting) showButtons(true);});
  window.addEventListener('blur', suspend);
  window.addEventListener('focus', () => {if(session && !stopped) send(); else if (waiting) showButtons(true);});
  window.addEventListener('pagehide', suspend);
  window.addEventListener('offline', () => {suspend(); connection('offline', 'offline');});
  window.addEventListener('online', () => {if(session && !stopped) send(); else if(waiting) readyStatus(); else lobby();});
  $('leave').addEventListener('click', async () => {
    if(!session) {
      if (waiting) {
        const cancelled = attempt;
        attempt = ''; waiting = false; clearHeld(); showButtons(false);
        remember({name:$('name').value.trim()});
        $('controller').hidden = true; $('lobby').hidden = false; document.body.classList.remove('playing'); message('');
        if (cancelled && !joining) await releaseClaim({attempt:cancelled});
        lobby();
      }
      return;
    }
    suspend(); const current = session;
    try {await api('leave', {control:current.control});} catch(e) {if(e.status !== 401) {message('leaveError'); return;}}
    session = null; remember({name:current.name}); stopped = false; $('controller').hidden = true; $('lobby').hidden = false; document.body.classList.remove('playing'); message(''); lobby();
  });
  $('screen').addEventListener('click', async () => {
    try {if(document.fullscreenElement) await document.exitFullscreen(); else await document.documentElement.requestFullscreen();}
    catch {message('screenError');}
  });
  setInterval(() => {if (session && !document.hidden) send();},200);
  setInterval(lobby,2500);
  if (saved && saved.name) $('name').value = saved.name;
  if (saved && saved.resume) join(saved.resume);
  else if (saved && saved.attempt) {attempt = saved.attempt; getReady();}
  else lobby();
})();)BUZZ"
