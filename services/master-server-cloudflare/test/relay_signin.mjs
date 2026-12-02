// The relay with sign-in on: a signed-in joiner who has not told the server
// it joined (it cannot: the game reports /join only once it is in the lobby,
// and a joiner who needs the relay gets there only through it) is let in
// while the lobby has room. Against a local `wrangler dev`, never a live one:
//   node test/signin.mjs --make-key DEVKEY.json      (once: writes a dev key)
//   npx wrangler dev --port 8797 --var REQUIRE_SIGNIN:1 --var "AUTH_SIGNING_KEY:$(cat DEVKEY.json)"
//   SERVER=http://127.0.0.1:8797 KEY=DEVKEY.json node test/relay_signin.mjs
import { readFileSync } from 'node:fs';
import crypto from 'node:crypto';
import net from 'node:net';

const SERVER = process.env.SERVER || 'http://127.0.0.1:8797';
const priv = crypto.createPrivateKey({ key: JSON.parse(readFileSync(process.env.KEY, 'utf8')), format: 'jwk' });
const V = '0.4.29';
let failed = 0, passed = 0;
const check = (what, ok, detail) => {
  if (ok) { ++passed; console.log('  ok   ' + what); }
  else { ++failed; console.log('  FAIL ' + what + (detail !== undefined ? '  ' + JSON.stringify(detail).slice(0, 300) : '')); }
};
const b64u = (b) => Buffer.from(b).toString('base64url');
function token(sub, name) {
  const iat = Math.floor(Date.now() / 1000);
  const body = 'v1.' + b64u(JSON.stringify({ sub, uid: 'LB-TEST0000', name, aud: 'main', iat, exp: iat + 86400 }));
  return body + '.' + b64u(crypto.sign(null, Buffer.from(body), priv));
}
async function call(path, body) {
  const r = await fetch(SERVER + path, { method: 'POST', headers: { 'Content-Type': 'application/json' },
                                         body: JSON.stringify(body) });
  let data = null;
  try { data = await r.json(); } catch { /* none */ }
  return { status: r.status, data };
}
// The status line of a WebSocket upgrade, then the socket is dropped.
function upgradeStatus(path) {
  const u = new URL(SERVER + path);
  return new Promise((resolve) => {
    const sock = net.connect(Number(u.port || 80), u.hostname, () => {
      const CRLF = String.fromCharCode(13, 10);
      sock.write(['GET ' + u.pathname + u.search + ' HTTP/1.1', 'Host: ' + u.host,
                  'Upgrade: websocket', 'Connection: Upgrade',
                  'Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==', 'Sec-WebSocket-Version: 13',
                  '', ''].join(CRLF));
    });
    let got = '';
    sock.on('data', (d) => {
      got += d;
      const end = got.indexOf(String.fromCharCode(13));
      if (end >= 0) { sock.destroy(); resolve(got.slice(0, end)); }
    });
    sock.on('error', () => resolve(''));
  });
}
const ta = token('111111111111111111', 'Alice');
const tb = token('222222222222222222', 'Bob');
const tc = token('333333333333333333', 'Carol');
const td = token('444444444444444444', 'Dave');

let r = await call('/announce', { auth: ta, version: V, name: 'LEGO Battles', host_name: 'Alice', port: 28700, max_players: 3 });
check('a signed-in host announces', r.status === 200 && r.data.code, r);
const { code, token: lt } = r.data;
// The host's socket stays open: a joiner with no host in the room gets 404.
const openWs = (path) => new Promise((resolve) => {
  const ws = new WebSocket(SERVER.replace(/^http/, 'ws') + path);
  ws.onopen = () => resolve(ws);
  ws.onerror = () => resolve(null);
});
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const host = await openWs(`/relay/${code}?role=host&token=${lt}&v=${V}&auth=${ta}`);
check('the host opens the relay', host && host.readyState === WebSocket.OPEN);
await sleep(200);
let s;
s = await upgradeStatus(`/relay/${code}?role=join&v=${V}&auth=${tb}`);
check('a signed-in joiner who has not joined yet gets in (was 403)', / 101 /.test(s), s);
s = await upgradeStatus(`/relay/${code}?role=join&v=${V}`);
check('a joiner without a sign-in is refused', / 401 /.test(s), s);

// A full lobby: two places, the second taken by Carol.
r = await call('/announce', { auth: td, version: V, name: 'LEGO Battles', host_name: 'Dave', port: 28701, max_players: 2 });
const small = r.data.code;
const host2 = await openWs(`/relay/${small}?role=host&token=${r.data.token}&v=${V}&auth=${td}`);
await sleep(200);
r = await call('/join', { auth: tc, version: V, code: small, name: 'Carol' });
check('Carol joins the two-player lobby', r.status === 200, r);
s = await upgradeStatus(`/relay/${small}?role=join&v=${V}&auth=${tc}`);
check('Carol, a member, gets in', / 101 /.test(s), s);
s = await upgradeStatus(`/relay/${small}?role=join&v=${V}&auth=${tb}`);
check('Bob is refused from the full lobby (403)', / 403 /.test(s), s);

host?.close(); host2?.close();
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
