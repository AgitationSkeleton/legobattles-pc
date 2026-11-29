// SG-0151: the bot's /lbannounce path (/levels/admin, news_* commands), against
// `wrangler dev --port 8798 --var LEVELS_KEY:testkey --var MODERATORS:333333333333333333`:
//   SERVER=http://127.0.0.1:8798 node test/news_bot.mjs
const SERVER = process.env.SERVER || 'http://127.0.0.1:8798';
const KEY = process.env.LEVELS_KEY || 'testkey';
const CH = '1576133071181189151', MOD = '333333333333333333';
let failed = 0, passed = 0;
const check = (what, ok, detail) => {
  if (ok) { ++passed; console.log('  ok   ' + what); }
  else { ++failed; console.log('  FAIL ' + what + (detail !== undefined ? '  ' + JSON.stringify(detail).slice(0, 300) : '')); }
};
async function cmd(command, args, user = MOD, channel = CH, key = KEY) {
  const r = await fetch(SERVER + '/levels/admin', { method: 'POST',
    headers: { 'Content-Type': 'application/json', 'X-Levels-Key': key },
    body: JSON.stringify({ user_id: user, channel_id: channel, command, args }) });
  return { status: r.status, data: await r.json().catch(() => null) };
}
let r = await cmd('news_post', { title: 'Hi', text: 'x' }, MOD, CH, 'wrong');
check('a wrong bot key is refused', r.status === 403, r);
r = await cmd('news_post', { title: 'Hi', text: 'x' }, '444444444444444444');
check('a non-moderator is refused', r.data && !r.data.news, r);
r = await cmd('news_post', { title: 'Hi', text: 'x' }, MOD, '1573499790715523072');
check('another channel is refused', r.data && !r.data.news && /announcements channel/.test(r.data.reply), r);
r = await cmd('news_post', { title: 'Cup on Saturday', text: 'Sign up!\nBest of three.', by: 'Moddy' });
check('a moderator posts in the channel', r.data && r.data.ok && r.data.news && r.data.news.id > 0, r);
const id = r.data.news.id;
r = await cmd('news_edit', { id, title: 'Cup on Sunday', text: 'Moved a day.' });
check('edit', r.data.ok && r.data.news.title === 'Cup on Sunday' && r.data.news.edited > 0, r);
let list = await (await fetch(SERVER + '/news')).json();
check('the game sees the edit', list.news[0].id === id && list.news[0].text === 'Moved a day.' && list.news[0].by === 'Moddy', list);
r = await cmd('news_get', { id });
check('get', r.data.ok && r.data.news.title === 'Cup on Sunday', r);
r = await cmd('news_remove', { id });
check('remove', r.data.ok, r);
r = await cmd('news_remove', { id });
check('remove twice: refused', !r.data.ok, r);
list = await (await fetch(SERVER + '/news')).json();
check('gone from the list', !list.news.some((n) => n.id === id), list);
check('the outside cannot reach the internal route',
      (await fetch(SERVER + '/internal/news', { method: 'POST', body: '{"op":"post","title":"a","text":"b"}' })).status === 404);
console.log(`${passed} passed, ${failed} failed`);
process.exit(failed ? 1 : 0);
