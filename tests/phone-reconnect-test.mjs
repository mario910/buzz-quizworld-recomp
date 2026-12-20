import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {runInNewContext} from 'node:vm';
import {webcrypto} from 'node:crypto';

const path = process.argv[2] || new URL('../port/phone_web/script.inc', import.meta.url);
const script = readFileSync(path, 'utf8').trim().slice(7, -6);
const key = 'buzz-phone-v1';
const saved = new Map([[key, JSON.stringify({resume: 'reservation', name: 'Phone'})]]);
const elements = new Map();
const element = id => {
    if (!elements.has(id)) elements.set(id, {
        hidden: true, dataset: {bit:'1'}, classList: {add() {}, remove() {}, toggle() {}},
        addEventListener(event, callback) {this[event] = callback;}
    });
    return elements.get(id);
};

let inputStatus = 200, joinStatus = 200;
const requests = [];
const events = {};
const response = (status, data) => ({ok: status === 200, status, json: async () => data});
runInNewContext(script, {
    document: {
        getElementById: element, querySelectorAll: () => [element('red')], body: element('body'),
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
            return response(inputStatus, {});
        }
        return response(200, {players: []});
    }
});
const flush = () => new Promise(resolve => setImmediate(resolve));
const savedResume = () => JSON.parse(saved.get(key)).resume;

await flush();
assert.equal(element('identity').textContent, 'P2 · Phone');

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
