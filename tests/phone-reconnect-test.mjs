import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import {webcrypto} from 'node:crypto';

const path = process.argv[2] || new URL('../port/phone_web/script.inc', import.meta.url);
const catalog = readFileSync(new URL('../port/phone_web/locales.inc', import.meta.url), 'utf8')
    .replaceAll('R"BUZZ(', '').replaceAll(')BUZZ"', '');
const script = catalog + readFileSync(path, 'utf8').trim().slice(7, -6);
const key = 'buzz-phone-v1';
const saved = new Map([[key, JSON.stringify({resume: 'reservation', name: 'Phone'})]]);
const elements = new Map();
const element = id => {
    if (!elements.has(id)) elements.set(id, {
        setPointerCapture() {}, appendChild() {}, setAttribute() {}, hidden: true, dataset: {bit:'1'}, classList: {add() {}, remove() {}, toggle() {}},
        addEventListener(event, callback) {this[event] = callback;}
    });
    return elements.get(id);
};

let inputStatus = 200, joinStatus = 200, host = false, menuOpen = false;
const requests = [];
const events = {};
const response = (status, data) => ({ok: status === 200, status, json: async () => data});
const flush = () => new Promise(resolve => setImmediate(resolve));
// Compare every phone locale with the game's UI registry and exercise browser
// negotiation without loading a real game or relying on the machine locale.
const registry = readFileSync(new URL('../port/mod_strings.h', import.meta.url), 'utf8');
const codes = Array.from(registry.matchAll(/^\s*\{"([a-z]{2}(?:-BR)?)",/gm), m => m[1]);
const translations = runInNewContext(catalog + '\nphoneLocales');
assert.deepEqual(Object.keys(translations).sort(), codes.sort());
const html = readFileSync(new URL('../port/phone_web/page.inc', import.meta.url), 'utf8');
for (const [,key] of html.matchAll(/data-text="(\w+)"/g)) assert.ok(translations.en[key],key);
for (const code of codes) {
    const row = translations[code];
    assert.deepEqual(Object.keys(row), Object.keys(translations.en), code);
    for (const [k,v] of Object.entries(row)) assert.ok(v.trim(), code + '.' + k);
    assert.equal(row.connected.split('{n}').length,2);
}
for (const [languages,expected] of [
    ...codes.map(code=>[[code],code]), [['ar','pl-PL','en'],'pl'], [['pt-BR'],'pt-BR'],
    [['pt-PT'],'pt'], [['nn-NO'],'no'], [['nb'],'no'], [['zh-Hant-TW'],'zh'],
    [['de-AT','pl-PL'],'de'], [['ar'],'en'], [[], 'fr']
]) {
    const doc = {createElement:()=>({}), documentElement:{},getElementById:element,querySelectorAll:()=>[],addEventListener(){}};
    runInNewContext(script, {
        document:doc,navigator:{languages,language:languages.length?languages[0]:'fr-CA'},
        location:{hash:''},window:{addEventListener(){}},setInterval(){},AbortController,
        setTimeout,clearTimeout,URLSearchParams,fetch:async()=>response(200,{players:[{}]})
    });
    await flush();
    assert.equal(doc.documentElement.lang,expected);
    assert.equal(element('connection').textContent,translations[expected].found);
    assert.equal(element('name').placeholder,translations[expected].name);
}
for (const [stored,expected] of [['pt-BR','pt-BR'],['invalid','pl'],['constructor','pl']]) {
    const doc = {createElement:()=>({}),documentElement:{},getElementById:element,querySelectorAll:()=>[],addEventListener(){}};
    runInNewContext(script, {
        document:doc,navigator:{languages:['pl-PL']},
        localStorage:{getItem:k=>k==='buzz-phone-language'?stored:null},
        location:{hash:''},window:{addEventListener(){}},setInterval(){},AbortController,
        setTimeout,clearTimeout,URLSearchParams,fetch:async()=>response(200,{players:[{}]})
    });
    await flush();
    assert.equal(doc.documentElement.lang,expected);
}
elements.clear();
console.log('PASS phone locales, regional variants and fallback order');
runInNewContext(script, {
    navigator: {languages:['en-GB']},
    document: {
        createElement:()=>({}), documentElement: {},
        getElementById: element, querySelectorAll: selector => selector === '.buzzer' ? [element('red')] : [], body: element('body'),
        addEventListener() {}
    },
    window: {addEventListener(event, callback) {events[event] = callback;}},
    localStorage: {
        getItem: name => saved.get(name),
        setItem: (name, value) => saved.set(name, value),
        removeItem: name => saved.delete(name)
    },
    location: {hash: ''}, crypto:webcrypto, performance, AbortController, URLSearchParams, queueMicrotask,
    setTimeout, clearTimeout, setInterval() {},
    fetch: async (route, {body}) => {
        requests.push({route, body});
        if (route === '/api/join') {
            if (joinStatus === 0) throw new Error('Offline');
            return response(joinStatus, {player: 1, resume: 'reservation', control: 'active', name: 'Phone'});
        }
        if (route === '/api/input') {
            if (inputStatus === 0) throw new Error('Offline');
            if(body.get('menu')==='open') menuOpen=true;
            if(body.get('menu')==='resume') menuOpen=false;
            return response(inputStatus, {host, menu:menuOpen});
        }
        return response(200, {players: []});
    }
});

const savedResume = () => JSON.parse(saved.get(key)).resume;

await flush();
assert.equal(element('identity').textContent, 'P2 · Phone');
const language = element('language');
const beforeSwitch = requests.length;
const reservation = saved.get(key);
language.value = 'pt-BR';
language.change();
assert.equal(saved.get('buzz-phone-language'),'pt-BR');
assert.equal(element('connection').textContent,translations['pt-BR'].connected.replace('{n}',2));
assert.equal(element('locale-name').textContent,'Português (BR)');
assert.equal(saved.get(key),reservation);
assert.equal(requests.length,beforeSwitch);
language.value = '';
language.change();
assert.equal(saved.has('buzz-phone-language'),false);
assert.equal(element('connection').textContent,'Connected · Player 2');

// Becoming the menu host during a press must not release a held buzzer.
assert.equal(element('pause').hidden,true);
host = true;
const touch = {pointerId:1, pointerType:'touch', preventDefault() {}};
element('red').pointerdown(touch);
await flush();
assert.equal(requests.at(-1).body.get('held'),'1');
element('red').pointerup(touch);
await flush();
assert.equal(requests.at(-1).body.get('held'),'0');
assert.equal(element('pause').hidden,false);
element('pause').click();
await flush();
assert.equal(requests.at(-1).body.get('menu'),'open');
assert.equal(requests.at(-1).body.get('pressed'),'0');
assert.match(element('pause').textContent,/Resume/);
assert.equal(element('remote').hidden,false);
assert.equal(element('buttons').hidden,true);
const firstAction=requests.length;
element('red').click({detail:0});
const actions=['right','accept','down','left','up','back'];
for (const id of actions) element(id).click();
await flush();
assert.deepEqual(requests.slice(firstAction).map(r=>r.body.get('menu')),actions);
assert.ok(requests.slice(firstAction).every(r=>r.body.get('pressed')==='0' && r.body.get('held')==='0'));

element('pause').click();
await flush();
assert.equal(requests.at(-1).body.get('menu'),'resume');
assert.equal(element('remote').hidden,true);
assert.equal(element('buttons').hidden,false);

inputStatus = 0;
events.online();
await flush();
assert.match(element('connection').textContent, /Reconnecting/);
assert.equal(savedResume(), 'reservation');
inputStatus = 200;
events.online();
await flush();
assert.match(element('connection').textContent, /Connected · Player 2/);

inputStatus = 401;
events.online();
await flush();
assert.equal(savedResume(), 'reservation');
assert.equal(element('retry').hidden, false);
assert.equal(requests.filter(request => request.route === '/api/join').length, 1);

joinStatus = 0;
element('retry').click();
await flush();
assert.equal(savedResume(), 'reservation');
assert.equal(element('retry').hidden, false);

joinStatus = inputStatus = 200;
element('retry').click();
await flush();
assert.equal(requests.findLast(request => request.route === '/api/join').body.get('resume'), 'reservation');
assert.match(element('connection').textContent, /Connected · Player 2/);

inputStatus = 401;
events.online();
await flush();
joinStatus = 401;
element('retry').click();
await flush();
assert.equal(savedResume(), undefined);
assert.match(element('connection').textContent, /^Ready/);
console.log('PASS phone webpage / transport retry, stale control recovery, released place');

events.offline();
assert.equal(element('red').disabled,true);
events.online();
await flush();
assert.equal(element('red').disabled,false);
assert.match(element('connection').textContent,/^Ready/);

joinStatus=0;
element('red').click({detail:0});
await flush();
const attempt=requests.at(-1).body.get('attempt');
assert.match(attempt,/^[0-9a-f]{32}$/);
joinStatus=200;
const start=requests.length;
element('red').click({detail:0});
assert.equal(requests.at(-1).body.get('attempt'),attempt);
// Leave before the successful response gets back to the controller.
element('leave').click();
await flush();
assert.equal(element('controller').hidden,true);
assert.equal(element('lobby').hidden,false);
assert.equal(savedResume(),undefined);
assert.equal(requests.slice(start).some(r=>r.route==='/api/input'),false);
assert.ok(requests.slice(start).some(r=>r.route==='/api/leave'&&r.body.get('control')==='active'));
element('join-form').submit({preventDefault(){}});
joinStatus=0;
element('red').click({detail:0});
const lost=requests.at(-1).body.get('attempt');
assert.notEqual(lost,attempt);
await flush();
await element('leave').click();
assert.ok(requests.some(r=>r.route==='/api/leave'&&r.body.get('attempt')===lost));
joinStatus=200;
element('join-form').submit({preventDefault(){}});
element('red').click({detail:0});
await flush();
assert.equal(savedResume(),'reservation');
console.log('PASS phone webpage / Ready after Wi-Fi loss, retry identity, cancelled join');
