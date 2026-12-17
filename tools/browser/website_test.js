// The website in headless Chromium (docs/website.md): a visitor looks at the
// example games, a category and a game's page; liking asks them to log in;
// the first account becomes the administrator and comes back to the game to
// like it; a person's page; starting a community and posting in it; another
// person's rude post is reported, and the administrator removes it and bans
// its author on the Moderation page. tools/browser/website_test.sh prepares
// the platform (with --first-account-admin and --examples).
//
// Usage: node website_test.js <platform-url> <out-dir> [--phone]
// Then avatars and Pixels: the catalog, buying and wearing an item, changing
// the skin, the daily reward.
// Posts with pictures, mentions, links, replies, reactions and notifications.
// Groups: starting one, a join request accepted, a role of its own given to a
// member, the shout (on the page and on home pages), the log, the main group
// on a person's page, a report about a group.
// Screenshots: visitor.png, game.png, person.png, community.png, thread.png, moderation.png, catalog.png,
// avatar.png, pixels.png, groups.png, group.png in out-dir.
const { chromium } = require('playwright');
const path = require('path');

const root = path.resolve(__dirname, '../..');

function parse(argv) {
  const o = { url: argv[0], out: argv[1], phone: false };
  for (let i = 2; i < argv.length; ++i) {
    if (argv[i] === '--phone') o.phone = true;
    else throw new Error('unknown option ' + argv[i]);
  }
  if (!o.url || !o.out) throw new Error('usage: node website_test.js <platform-url> <out-dir> [--phone]');
  o.url = o.url.replace(/\/$/, '');
  return o;
}

async function main() {
  const o = parse(process.argv.slice(2));
  const browser = await chromium.launch();
  const context = await browser.newContext({
    viewport: o.phone ? { width: 390, height: 844 } : { width: 1100, height: 820 },
    isMobile: o.phone, hasTouch: o.phone,
  });
  const page = await context.newPage();
  // Waits until fn() is true in the page. (Not waitForFunction: it polls with eval, which the
  // page's content security policy refuses when the browser player is there.)
  const until = async (fn, seconds = 20) => {
    const end = Date.now() + seconds * 1000;
    while (Date.now() < end) {
      if (await page.evaluate(fn)) return;
      await page.waitForTimeout(50);
    }
    throw new Error('timed out waiting for ' + String(fn).slice(0, 80));
  };
  const lines = [];
  const started = Date.now();
  const log = (text) => console.log(`[${((Date.now() - started) / 1000).toFixed(1)} s] ${text}`);
  page.on('console', (m) => {
    lines.push(m.text());
    if (/CSP|ERROR|error/.test(m.text())) log(m.text());
  });
  page.on('pageerror', (e) => { lines.push('PAGE ERROR: ' + e.message); log('PAGE ERROR: ' + e.message); });
  const prefix = o.phone ? 'phone-' : '';
  const shot = async (name) => {
    await page.waitForTimeout(250); // the drawer finishes sliding away
    await page.screenshot({ path: path.join(o.out, prefix + name), fullPage: true }).catch(() => {});
  };
  const text = async (sel) => (await page.textContent(sel)) || '';
  const visible = (sel) => page.waitForSelector(sel, { state: 'visible', timeout: 20000 });
  const waitFor = async (what, check, seconds = 20) => {
    const until = Date.now() + seconds * 1000;
    while (Date.now() < until) {
      if (await check()) return;
      if (await page.isVisible('#message')) throw new Error(`${what}: the page says "${await text('#message')}"`);
      await page.waitForTimeout(100);
    }
    throw new Error(what + ': timed out');
  };
  const api = async (method, p, token, body) => {
    const res = await fetch(o.url + '/api/v1' + p, {
      method,
      headers: { ...(token ? { Authorization: 'Bearer ' + token } : {}), 'Content-Type': 'application/json' },
      body: body ? JSON.stringify(body) : undefined,
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(`${method} ${p}: ${res.status} ${JSON.stringify(data)}`);
    return data;
  };
  const fits = async (where) => {
    const wide = await page.evaluate(() => document.documentElement.scrollWidth - window.innerWidth);
    if (wide > 1) throw new Error(`${where}: the page is ${wide} px wider than the screen`);
  };
  // A page from the top bar or the sidebar (on a phone, the sidebar opens from the menu button).
  const openPage = async (name) => {
    const top = `#nav a[data-page=${name}]`;
    if (await page.isVisible(top)) return page.click(top);
    await openSide();
    await page.click(`#side a[data-page=${name}]`);
  };
  // On narrow screens the sidebar is a drawer behind the menu button.
  const openSide = async () => {
    const narrow = await page.isVisible('#menu-button');
    const open = await page.evaluate(() => document.body.classList.contains('menu-open'));
    if (narrow && !open) await page.click('#menu-button');
    await until(() => getComputedStyle(document.getElementById('side')).visibility === 'visible' &&
      getComputedStyle(document.getElementById('side')).transform === 'none' || innerWidth > 1024);
  };
  // The answer to a dialog from ask(): its button.
  const confirm = async () => {
    await visible('#confirm-dialog[open]');
    await page.click('#confirm-yes');
  };
  let failure = '';

  try {
    // A visitor: the example games with their pictures, no logging in needed.
    await page.goto(o.url + '/');
    await visible('#catalog');
    await waitFor('the examples', async () => (await page.$$('#games li')).length === 2, 60);
    await waitFor('the pictures', () => page.$$eval('#games img', (imgs) => imgs.length === 2 && imgs.every((i) => i.complete && i.naturalWidth === 320)));
    if (!(await page.isVisible('#welcome'))) throw new Error('no welcome for visitors');
    if (await page.isVisible('#side a[data-page=friends]')) throw new Error('visitors see Friends');
    await page.click('#types .chip[data-type=platformer]');
    await waitFor('the platformers', async () => (await page.$$eval('#games .title', (t) => t.map((x) => x.textContent))).join() === 'Example Platformer');
    await fits('catalog');
    await shot('visitor.png');
    log('Visitor: two example games with pictures; the Platformers category has one');

    // The game's page; liking needs an account.
    await page.click('#games a.open');
    await visible('#details');
    await waitFor('the description', async () => (await text('#details-description')).includes('coin'));
    if ((await text('#details-owner')) !== 'Pixel_Examples') throw new Error('owner: ' + (await text('#details-owner')));
    const gameHash = await page.evaluate(() => location.hash);
    await page.click('#details-like');
    await visible('#login');
    if (!(await page.isVisible('#first-account'))) throw new Error('no note about the first account');

    // The first account: the administrator, back on the game's page.
    await page.fill('#username', 'Owner');
    await page.fill('#password', 'owner-pass-123');
    await page.click('#register');
    await visible('#details');
    await waitFor('the administrator note', async () => (await text('#notice')).includes('administrator'));
    if ((await page.evaluate(() => location.hash)) !== gameHash) throw new Error('not back on the game');
    await until(() => document.body.classList.contains('admin'));
    await page.click('#details-like');
    await waitFor('the like', async () => (await text('#details-likes')) === '1' &&
      (await page.getAttribute('#details-like', 'aria-pressed')) === 'true');
    await fits('game');
    await shot('game.png');
    log('Liking asked to log in; the first account is the administrator and liked the game');

    // A person's page: their games.
    await page.click('#details-owner');
    await visible('#person');
    await waitFor('their games', async () => (await page.$$('#person-games li')).length === 2);
    if (!(await text('#person-bio')).includes('example games')) throw new Error('bio: ' + (await text('#person-bio')));
    await waitFor('their actions', async () => (await text('#person-actions')).includes('Add friend'));
    await fits('person');
    await shot('person.png');
    await waitFor('their main group', async () => (await text('#person-main-group')).includes('Project Pixel Makers'));
    if (!(await text('#person-groups')).includes('Project Pixel Makers')) throw new Error('groups: ' + (await text('#person-groups')));
    log("Pixel_Examples's page: bio, two games, Add friend, the example group as their main group");

    // A community: start it and post.
    await openPage('communities');
    await visible('#communities-page');
    await page.click('#community-new');
    await visible('#community-form');
    await page.fill('#community-name', 'Coin Collectors');
    await page.fill('#community-description', 'Every coin, every level.\nShare your routes.');
    await page.click('#community-emblems .pick:nth-child(6)');
    await page.click('#community-form button[type=submit]');
    await visible('#community');
    await waitFor('the community', async () => (await text('#community-title')) === 'Coin Collectors');
    if ((await page.getAttribute('#community-emblem', 'class')).indexOf('av5') < 0) throw new Error('the picture');
    await page.fill('#post-body', 'Welcome! Post your best times here.');
    await page.click('#post-form button[type=submit]');
    await waitFor('the post', async () => (await text('#posts')).includes('best times'));

    // Someone else joins and writes something rude (through the API).
    const id = (await page.evaluate(() => location.hash)).split('=')[1];
    const rude = await api('POST', '/accounts', null, { username: 'Rude', password: 'rude-pass-123' });
    const kind = await api('POST', '/accounts', null, { username: 'Kind', password: 'kind-pass-123' });
    if (rude.user.role !== 'user') throw new Error('the second account is an administrator too');
    await api('POST', `/communities/${id}/members`, rude.token);
    await api('POST', `/communities/${id}/members`, kind.token);
    const post = await api('POST', `/communities/${id}/posts`, rude.token, { body: 'This community is stupid and so are you' });
    await api('POST', `/communities/${id}/posts/${post.post.id}/reports`, kind.token, { reason: 'Insulting people' });
    // The word list keeps the worst words out altogether.
    const refused = await fetch(o.url + `/api/v1/communities/${id}/posts`, {
      method: 'POST', headers: { Authorization: 'Bearer ' + rude.token, 'Content-Type': 'application/json' },
      body: JSON.stringify({ body: 'shut up b1tch' }),
    });
    if (refused.status !== 400) throw new Error('a post with a blocked word was accepted');
    await page.reload();
    await waitFor('the rude post', async () => (await text('#posts')).includes('stupid'));
    await page.click('#tab-members');
    await waitFor('the members', async () => (await page.$$('#member-list li')).length === 3);
    if (!(await text('#member-list')).includes('Owner')) throw new Error('members: ' + (await text('#member-list')));
    await page.click('#tab-posts');
    await fits('community');
    await shot('community.png');
    log('Community started, posted in; three members; a rude post reported, a blocked word refused');

    // Posts 2.0 (docs/website.md#replies-pictures-and-reactions): a post with a picture
    // (checked as it is added), a mention chosen from the suggestions and a link.
    await page.setInputFiles('#post-picture-input', path.join(root, 'docs/images/layers.png'));
    await waitFor('the picture checked', async () => (await page.$$('#post-pictures li:not(.checking)')).length === 1, 30);
    await page.click('#post-body');
    await page.keyboard.type('The hills route, found by @Ki');
    await visible('#post-mentions button:has-text("@Kind")');
    await page.click('#post-mentions button:has-text("@Kind")');
    await page.keyboard.type('. The map: https://example.com/hills-map');
    if ((await page.inputValue('#post-body')) !== 'The hills route, found by @Kind . The map: https://example.com/hills-map') {
      throw new Error('the mention: ' + (await page.inputValue('#post-body')));
    }
    await page.click('#post-form button[type=submit]');
    await waitFor('the post with a picture', async () => (await text('#posts')).includes('hills route'));
    const route = (await api('GET', `/communities/${id}/posts`)).posts.find((p) => p.body.includes('hills route'));
    if (!route || !route.pictures || route.pictures.length !== 1 || JSON.stringify(route.mentions) !== '["Kind"]') {
      throw new Error('the post: ' + JSON.stringify(route));
    }
    if (route.pictures[0].width !== 1440) throw new Error('the picture was not made smaller: ' + JSON.stringify(route.pictures));
    if (!(await page.isVisible(`[data-post="${route.id}"] a.mention[href="#user=Kind"]`))) throw new Error('the mention is not a link');
    await until(() => [...document.querySelectorAll('#posts .post-picture img')].some((i) => i.complete && i.naturalWidth > 0));
    // The picture made bigger; a link to another website asks first.
    await page.click(`[data-post="${route.id}"] .post-picture`);
    await until(() => document.getElementById('picture-dialog').open && document.getElementById('picture-full').naturalWidth === 1440);
    await page.click('#picture-close');
    await page.click(`[data-post="${route.id}"] a.outside`);
    await visible('#confirm-dialog[open]');
    if (!(await text('#confirm-text')).includes('https://example.com/hills-map')) throw new Error('leaving: ' + (await text('#confirm-text')));
    await page.click('#confirm-dialog button:has-text("Cancel")');
    // Kind replies and reacts; the owner sees the notification, opens it, reacts and replies.
    const kindsReply = await api('POST', `/communities/${id}/posts`, kind.token, { body: 'Thanks @Owner! It took me an hour.', replyTo: route.id });
    await api('PUT', `/communities/${id}/posts/${route.id}/reactions/like`, kind.token);
    await page.reload();
    await waitFor('the notifications badge', async () => (await text('#notifications-badge')) === '1');
    await openPage('notifications');
    await visible('#notifications-page');
    await waitFor('the notification', async () => (await text('#notification-list')).includes('replied to your post'));
    await waitFor('seen', async () => !(await page.isVisible('#notifications-badge')));
    await page.click('#notification-list a:has-text("Open")');
    await visible('#post-thread-panel');
    await waitFor('the reply shown', () => page.isVisible(`#post-thread [data-post="${kindsReply.post.id}"].focus`));
    const top = '#post-thread > li:first-child';
    await page.click(`${top} .react`);
    await page.click(`${top} .reaction-picker [aria-label=Love]`);
    await waitFor('the reactions', async () => (await page.getAttribute(`${top} .reactions .reaction[aria-pressed=true]`, 'aria-label')) === 'Love: 1 (yours)');
    if ((await page.getAttribute(`${top} .reactions .reaction[aria-pressed=false]`, 'aria-label')) !== 'Like: 1') throw new Error("Kind's like");
    await page.click(`${top} button:has-text("Reply")`);
    await page.keyboard.type('Great, see you there.');
    await page.click(`${top} .reply-form button[type=submit]`);
    await waitFor('the reply', async () => (await text('#post-thread')).includes('see you there') && (await text('#post-thread')).includes('2 replies'));
    await fits('a thread');
    await shot('thread.png');
    const thread = await api('GET', `/communities/${id}/posts/${route.id}`);
    if (thread.replyCount !== 2 || thread.post.reactions.love !== 1 || thread.post.reactions.like !== 1) throw new Error('the thread: ' + JSON.stringify(thread));
    const kindsNotes = (await api('GET', '/me/notifications', kind.token)).notifications;
    if (kindsNotes.length !== 1 || kindsNotes[0].kind !== 'mention') throw new Error("Kind's notifications: " + JSON.stringify(kindsNotes));
    await page.click('#post-thread-back');
    await visible('#posts-panel');
    log('Posts 2.0: a post with a picture, a mention and a link (asks before leaving); a notification opened; a reaction; a reply');

    // Moderation: the report is there; remove the post and ban its author.
    await waitFor('the reports badge', async () => (await text('#reports-badge')) === '1', 30);
    await openPage('moderation');
    await visible('#moderation');
    await waitFor('the report', async () => (await text('#content-reports')).includes('Insulting people'));
    if (!(await text('#content-reports')).includes('stupid')) throw new Error('no copy of the post');
    await fits('moderation');
    await shot('moderation.png');
    await page.click('#content-reports button:has-text("Ban Rude")');
    await visible('#confirm-dialog[open]');
    await page.fill('#confirm-note', 'insults');
    await confirm();
    await waitFor('resolving', async () => (await text('#notice')).includes('Done'));
    await waitFor('the empty list', () => page.isVisible('#no-content-reports'));
    await waitFor('the log', async () => (await text('#audit-list')).includes('ban user'));
    const gone = await api('GET', `/communities/${id}/posts`);
    if (gone.posts.some((p) => p.body.includes('stupid'))) throw new Error('the post is still there');
    const banned = await fetch(o.url + '/api/v1/me', { headers: { Authorization: 'Bearer ' + rude.token } });
    if (banned.status !== 401) throw new Error('the author can still use the website');
    log('Moderation: removed the post and banned its author');

    // Pixels: none to start; the daily reward; the administrator gives some on the Moderation page.
    await page.click('#pixels-link');
    await visible('#pixels-page');
    if ((await text('#pixels-balance')) !== '0') throw new Error('a new account has Pixels: ' + (await text('#pixels-balance')));
    await page.click('#claim-daily');
    await waitFor('the daily reward', async () => (await text('#pixels-balance')) === '50');
    await openPage('moderation');
    await visible('#moderation');
    await page.fill('#grant-name', 'Owner');
    await page.fill('#grant-amount', '150');
    await page.fill('#grant-note', 'For the test');
    await page.click('#grant-form button[type=submit]');
    await waitFor('the gift', async () => (await text('#pixels-balance')) === '200');

    // The catalog shows everything on you; buy, wear, change the skin.
    await openPage('items');
    await visible('#items-page');
    await waitFor('the catalog', async () => (await page.$$('#item-list canvas')).length > 60, 30);
    await page.click('[data-item=hat_cowboy]');
    await visible('#item-dialog[open]');
    if (!(await text('#item-price')).includes('120')) throw new Error('price: ' + (await text('#item-price')));
    await page.click('#item-buy');
    await visible('#confirm-dialog[open]');
    if ((await page.getAttribute('#confirm-yes', 'class') || '').includes('danger')) throw new Error('buying asks with a red button');
    await page.click('#confirm-yes');
    await waitFor('the purchase', async () => (await text('#notice')).includes('is yours'));
    await waitFor('the balance', async () => (await text('#pixels-balance')) === '80');
    await page.click('#item-wear');
    await waitFor('wearing it', async () => (await text('#notice')).includes('You are wearing'));
    if (!(await api('GET', '/users/Owner/avatar')).look.includes('hat_cowboy')) throw new Error('not wearing the hat');
    await fits('catalog');
    await shot('catalog.png');
    await openPage('avatar');
    await visible('#avatar-page');
    await page.waitForSelector('#avatar-preview canvas');
    await page.click('#wardrobe-slots .chip[data-slot=skin]');
    await page.click('#wardrobe .tile.skin:nth-child(6)');
    await page.click('#avatar-save');
    await waitFor('saving the avatar', async () => (await text('#notice')).includes('Saved'));
    const look = (await api('GET', '/users/Owner/avatar')).look;
    if (!look.startsWith('s5;') || !look.includes('hat_cowboy')) throw new Error('the look: ' + look);
    await fits('avatar');
    await shot('avatar.png');
    await page.click('#pixels-link');
    await visible('#pixels-page');
    if (await page.isVisible('#pixel-history')) throw new Error('the Pixels page shows a history');
    await visible('#plus-tip');
    await fits('pixels');
    await shot('pixels.png');
    log(`Pixels from the daily reward and a gift, buying and wearing a hat, a new skin saved: ${look}`);

    // Home: hello, a friend, what you played, what to play next.
    const ownerToken = await page.evaluate(() => sessionStorage.getItem('px.token'));
    const examples = (await api('GET', '/games')).games;
    const platformer = examples.find((g) => g.gameType === 'platformer');
    await api('POST', `/games/${platformer.id}/join`, ownerToken); // a play, as if from the app
    await api('POST', '/friends/requests', kind.token, { username: 'Owner' });
    await api('POST', '/friends/requests/Kind/accept', ownerToken);
    await api('PATCH', '/me', kind.token, { status: 'Collecting every coin' });
    await openPage('home');
    await visible('#home');
    await waitFor('the hello', async () => (await text('#home-hello')) === 'Hey, Owner!');
    await waitFor('the friend', async () => (await page.$$('#home-friends li')).length === 1);
    if (!(await text('#home-friends')).includes('Kind')) throw new Error('friends: ' + (await text('#home-friends')));
    await waitFor('their avatar', async () => (await page.$$('#home-friends canvas')).length === 1);
    await waitFor('continue', async () => (await page.$$('#home-continue li')).length === 1);
    if (!(await text('#home-continue')).includes(platformer.title)) throw new Error('continue: ' + (await text('#home-continue')));
    await waitFor('recommended', async () => (await page.$$('#home-recommended li')).length === 1);
    if (await page.isVisible('#home-daily')) throw new Error('the daily reward was claimed already');
    await fits('home');
    await shot('home.png');
    log('Home: hello, a friend with their avatar, Continue and Recommended');

    // Charts: rows, then one chart ranked.
    await openPage('charts');
    await visible('#charts');
    await waitFor('the charts', async () => (await page.$$('#chart-list .game-row')).length >= 3);
    if ((await page.$$('[data-chart=trending] li')).length !== 1) throw new Error('trending: one game was played');
    await fits('charts');
    await shot('charts.png');
    await page.click('a[href="#chart=played"]');
    await waitFor('the ranks', async () => (await page.$$('#chart-ranks li')).length === 2);
    if ((await text('#chart-ranks li:first-child .rank')) !== '1') throw new Error('no rank');
    await page.click('#chart-types .chip[data-type=topdown]');
    await waitFor('one kind', async () => (await page.$$('#chart-ranks li')).length === 1);
    await page.click('#chart-types .chip[data-type=""]');
    log('Charts: trending, most played and the rest; one chart ranked, one kind');

    // Your page: a status, a banner, a favourite game, friends hidden.
    await openPage('you');
    await visible('#you');
    await page.fill('#status', 'Testing everything');
    await page.click('#banner-picker .swatch:nth-child(5)');
    await waitFor('the choices', async () => (await page.$$('#favorite-add option')).length >= 2);
    await page.selectOption('#favorite-add', String(platformer.id));
    await waitFor('the favourite', async () => (await page.$$('#favorite-list li')).length === 1);
    await page.uncheck('#show-friends');
    await page.click('#save-profile');
    await waitFor('saving', async () => (await text('#notice')).includes('Saved'));
    await page.click('#you-public');
    await visible('#person');
    await waitFor('the status', async () => (await text('#person-status')) === 'Testing everything');
    if (!(await page.getAttribute('#person-banner', 'class')).includes('b4')) throw new Error('the banner');
    await waitFor('the favourites', async () => (await page.$$('#person-favorites li')).length === 1);
    if (!(await text('#person-stats')).includes('1 friend')) throw new Error('stats: ' + (await text('#person-stats')));
    const seen = await api('GET', '/users/Owner', kind.token);
    if (seen.profile.friendList) throw new Error('friends shown to others');
    if (!seen.profile.liked || seen.profile.liked.length !== 1) throw new Error('liked games not shown');
    await fits('profile');
    await shot('profile.png');
    log('Your page: status, banner, a favourite game; friends hidden from others');

    // Community settings: asking to join, rules, a banner, the game it is about, a pinned post.
    const coins = (await api('GET', '/communities?search=Coin')).communities[0];
    await page.goto(o.url + `/play#community=${coins.id}`);
    await visible('#community');
    await waitFor('the community', async () => (await text('#community-title')) === 'Coin Collectors');
    await page.click('#community-actions button:has-text("Edit")');
    await visible('#community-edit');
    await page.check('input[name=join-mode][value=approval]');
    await page.fill('#edit-community-rules', 'Be kind.\nShare your routes.');
    await page.click('#edit-community-banner .swatch:nth-child(3)');
    await waitFor('the games', async () => (await page.$$('#edit-community-game option')).length >= 3);
    await page.selectOption('#edit-community-game', String(platformer.id));
    await page.click('#community-edit button[type=submit]');
    await waitFor('saved', async () => (await text('#notice')).includes('Saved'));
    await visible('#community-rules-box');
    await visible('#community-game');
    const newbie = await api('POST', '/accounts', null, { username: 'Newbie', password: 'newbie-pass-123' });
    const asked = await fetch(o.url + `/api/v1/communities/${coins.id}/members`, {
      method: 'POST', headers: { Authorization: 'Bearer ' + newbie.token } });
    if (asked.status !== 202) throw new Error('asking to join: ' + asked.status);
    await page.reload();
    await visible('#tab-requests');
    await waitFor('the badge', async () => (await text('#requests-badge')) === '1');
    await page.click('#tab-requests');
    await waitFor('the request', async () => (await text('#request-list')).includes('Newbie'));
    await page.click('#request-list button:has-text("Accept")');
    await waitFor('accepted', async () => (await text('#notice')).includes('member now'));
    await page.click('#tab-posts');
    await page.click('#posts li:has-text("best times") button:has-text("Pin")');
    await waitFor('pinned', async () => (await page.$$('#pinned li')).length === 1);
    if ((await page.$$('#posts li:has-text("best times")')).length !== 0) throw new Error('the pinned post twice');
    await fits('community settings');
    await shot('community-settings.png');
    const games = await api('GET', `/games/${platformer.id}/communities`);
    // (The example community is about the example platformer too.)
    if (!games.communities.some((c) => c.name === 'Coin Collectors')) throw new Error('the game does not list its community');
    log('Community: ask to join, a request accepted, rules, a banner, the game, a pinned post');

    // Groups (docs/website.md#groups): start one that people ask to join.
    await openPage('groups');
    await visible('#groups-page');
    await waitFor('the example group', async () => (await text('#group-list')).includes('Project Pixel Makers'));
    await page.click('#group-new');
    await visible('#group-form');
    await page.fill('#group-name', 'Speed Runners');
    await page.fill('#group-description', 'We finish levels fast.\nPost your times in the shout.');
    await page.click('#group-emblems .pick:nth-child(4)');
    await page.check('input[name=new-group-join][value=approval]');
    await page.click('#group-form button[type=submit]');
    await visible('#group');
    await waitFor('the group', async () => (await text('#group-title')) === 'Speed Runners');
    await waitFor('its notice', async () => (await text('#notice')).includes('is yours'));
    if (!(await page.getAttribute('#group-emblem', 'class')).includes('av3')) throw new Error('the emblem');
    if (!(await text('#group-meta')).includes('your role: Owner')) throw new Error('meta: ' + (await text('#group-meta')));
    const runners = Number((await page.evaluate(() => location.hash)).split('=')[1]);
    // Kind asks to join; the owner lets them in on the Requests tab.
    const asking = await api('POST', `/groups/${runners}/members`, kind.token);
    if (!asking.requested) throw new Error('joining did not ask: ' + JSON.stringify(asking));
    await page.reload();
    await visible('#gtab-requests');
    await waitFor('the badge', async () => (await text('#group-requests-badge')) === '1');
    await page.click('#gtab-requests');
    await waitFor('the request', async () => (await text('#group-request-list')).includes('Kind'));
    await page.click('#group-request-list button:has-text("Accept")');
    await waitFor('accepted', async () => (await text('#notice')).includes('Kind is in Speed Runners now'));
    // A role of its own: Captains may shout and let people in.
    await page.click('#gtab-roles');
    await visible('#group-role-form');
    await page.fill('#new-role-name', 'Captain');
    await page.fill('#new-role-rank', '100');
    await page.check('#new-role-permissions input[value=shout]');
    await page.check('#new-role-permissions input[value=accept]');
    await page.click('#group-role-form button[type=submit]');
    await waitFor('the role', async () => (await text('#group-role-list')).includes('Captain'));
    const roles = (await api('GET', `/groups/${runners}/roles`)).roles;
    if (roles.map((r) => r.name).join() !== 'Owner,Admin,Captain,Member') throw new Error('roles: ' + roles.map((r) => r.name));
    if (roles[2].permissions.join() !== 'shout,accept') throw new Error('the Captain may: ' + roles[2].permissions);
    // ... given to Kind from the Members tab.
    await page.click('#gtab-members');
    await waitFor('the members', async () => (await page.$$('#group-member-list li')).length === 2);
    await page.click('#group-member-list li[data-user=Kind] summary');
    await page.click('#group-member-list li[data-user=Kind] button:has-text("Give the role Captain")');
    await waitFor('the new role', async () => (await text('#notice')).includes('has the role Captain'));
    await waitFor('the list', async () => (await text('#group-member-list li[data-user=Kind] .tag')) === 'Captain');
    // Kind (a Captain) shouts with a link; everyone sees it on the group's page.
    await api('PUT', `/groups/${runners}/shout`, kind.token, { text: `Race night on Friday! The course: #game=${platformer.id}` });
    await page.reload();
    await waitFor('the shout', async () => (await text('#group-shout')).includes('Race night'));
    if (!(await page.isVisible(`#group-shout a[href="#game=${platformer.id}"]`))) throw new Error('no link in the shout');
    if (!(await text('#group-shout-by')).includes('Kind')) throw new Error('shout by: ' + (await text('#group-shout-by')));
    // The log says what happened.
    await page.click('#gtab-log');
    await waitFor('the log', async () => (await page.$$('#group-log li')).length === 5);
    const story = await text('#group-log');
    for (const line of ['started the group', 'let Kind in', 'added the role Captain', 'gave Kind the role Captain', 'shouted']) {
      if (!story.includes(line)) throw new Error(`the log has no "${line}": ${story}`);
    }
    await fits('group');
    await shot('group.png');
    // Kind's page: the group is their main group (with their role); the shout on the owner's home page.
    await api('PATCH', '/me', kind.token, { mainGroup: runners });
    await page.goto(o.url + '/play#user=Kind');
    await visible('#person');
    await waitFor('the main group', async () => (await text('#person-main-group')).includes('Speed Runners'));
    if (!(await text('#person-main-group')).includes('Captain')) throw new Error('main group: ' + (await text('#person-main-group')));
    await waitFor('their groups', async () => (await text('#person-groups')).includes('Speed Runners'));
    if (!(await text('#person-stats')).includes('1 group')) throw new Error('stats: ' + (await text('#person-stats')));
    const kindsNews = (await api('GET', '/me/notifications', kind.token)).notifications.map((n) => n.kind);
    if (kindsNews.filter((k) => k.startsWith('group_')).join() !== 'group_role,group_accepted') throw new Error('notifications: ' + kindsNews);
    await openPage('home');
    await visible('#home');
    await waitFor('the shout at home', async () => (await text('#home-shouts')).includes('Race night'));
    // The groups page: yours first, then everyone's.
    await openPage('groups');
    await visible('#groups-page');
    await waitFor('your groups', async () => (await text('#my-groups')).includes('Speed Runners'));
    await waitFor('all groups', async () => (await page.$$('#group-list li')).length === 2);
    await fits('groups');
    await shot('groups.png');
    // A report about a group comes to the Moderation page.
    await api('POST', `/groups/${runners}/reports`, newbie.token, { reason: 'Testing the reports' });
    await openPage('moderation');
    await visible('#moderation');
    await waitFor('the report', async () => (await text('#content-reports')).includes('The group Speed Runners'));
    await page.click('#content-reports li:has-text("Speed Runners") button:has-text("Dismiss")');
    await confirm();
    await waitFor('dismissed', async () => (await text('#notice')).includes('Done'));
    log('Groups: started one, a request accepted, a Captain role given, the shout and the log, the main group, a report');
    // Games of a group (docs/website.md#games-of-a-group): the example group owns the top-down example.
    const makers = (await api('GET', '/groups?search=Makers')).groups[0];
    const groupGame = examples.find((g) => g.gameType === 'topdown');
    await page.goto(o.url + `/play#group=${makers.id}`);
    await visible('#group');
    await page.click('#gtab-games');
    await waitFor('the group\'s games', async () => (await text('#group-game-list')).includes(groupGame.title));
    if (!(await page.isVisible('#group-games-how'))) throw new Error('the owner of the website was not told how to add games');
    await fits('a group\'s games');
    await page.click(`#group-game-list a[href="#game=${groupGame.id}"]`);
    await waitFor('the game', async () => (await text('#details-title')) === groupGame.title);
    if ((await text('#details-owner')) !== 'Project Pixel Makers') throw new Error('by: ' + (await text('#details-owner')));
    if ((await page.getAttribute('#details-owner', 'href')) !== `#group=${makers.id}`) throw new Error('the link to the group');
    await page.click('#details-edit-open');
    await visible('#details-edit');
    await waitFor('the earner', async () => (await text('#edit-earner')).includes('Pixel_Examples'));
    await page.click('#details-edit-cancel');
    log('Games of a group: the example group\'s Games tab, "by Project Pixel Makers", earnings to its owner');

    // Search: one box, five places to look.
    await page.fill('#find', 'Example');
    await waitFor('the search menu', async () => (await page.$$('#find-menu li')).length === 5);
    if (!(await text('#find-menu')).includes('Example in Games')) throw new Error('menu: ' + (await text('#find-menu')));
    await page.press('#find', 'Enter');
    await visible('#search-page');
    await waitFor('the games found', async () => (await page.$$('#search-results li')).length === 2);
    await page.fill('#find', 'cap');
    await waitFor('the menu for "cap"', async () => (await text('#find-menu')).includes('cap in Catalog'));
    await page.press('#find', 'ArrowDown');
    await page.press('#find', 'ArrowDown');
    await waitFor('Catalog chosen', async () => (await page.getAttribute('#find-catalog', 'aria-selected')) === 'true');
    await page.press('#find', 'Enter');
    await waitFor('the caps', async () => (await page.$$('#search-results li')).length >= 3);
    if (!(await page.evaluate(() => location.hash)).startsWith('#search=catalog/')) throw new Error('not the catalog');
    await page.click('#search-tabs button[data-in=people]');
    await page.fill('#find', '');
    await page.goto(o.url + '/play#search=people/Pix');
    await waitFor('the person found', async () => (await text('#search-results')).includes('Pixel_Examples'));
    await fits('search');
    await shot('search.png');
    await page.click('#search-tabs button[data-in=groups]');
    await waitFor('the example group found', async () => (await text('#search-results')).includes('Project Pixel Makers'));
    await page.goto(o.url + '/play#search=groups/speed');
    await waitFor('the group found', async () => (await text('#search-results')).includes('Speed Runners'));
    log('Search: games, the catalog, people and groups from the box at the top');

    // Messages: Kind writes, Owner sees the badge, reads and answers.
    await api('POST', '/messages/Owner', kind.token, { body: 'Hi Owner! Want to collect coins together?' });
    await page.reload();
    await waitFor('the messages badge', async () => (await text('#messages-badge')) === '1', 30);
    await openPage('messages');
    await visible('#messages-page');
    await waitFor('the conversation', async () => (await text('#conversation-list')).includes('Kind'));
    await page.click('#conversation-list a');
    await waitFor('the message', async () => (await text('#thread')).includes('collect coins'));
    await page.fill('#message-body', 'Yes! See you in the platformer.');
    await page.press('#message-body', 'Enter');
    await waitFor('the answer', async () => (await page.$$('#thread li')).length === 2);
    await waitFor('read', async () => (await page.isHidden('#messages-badge')));
    const theirs = await api('GET', '/messages/Owner', kind.token);
    if (theirs.messages[0].body !== 'Yes! See you in the platformer.') throw new Error('Kind did not get the answer');
    await fits('messages');
    await shot('messages.png');
    log('Messages: a badge, a conversation read and answered');

    // Inventory, Pixel packs, Pixels+.
    await openPage('inventory');
    await visible('#inventory-page');
    await waitFor('the inventory', async () => (await page.$$('#inventory-list li')).length === 7);
    await openPage('pixels');
    await visible('#pixels-page');
    await waitFor('the packs', async () => (await page.$$('#packs li')).length === 5);
    await page.click('#packs li[data-pack=p400] button');
    await waitFor('the pack', async () => (await text('#pixels-balance')) === '480');
    await fits('pixels');
    await shot('pixels.png');
    await page.click('#plus-tip');
    await visible('#plus-page');
    await waitFor('the plans', async () => (await page.$$('#plus-tiers li.plan')).length === 3);
    await page.click('#plus-tiers li[data-tier="1"] button');
    await waitFor('Pixels+', async () => (await text('#pixels-balance')) === '930');
    await waitFor('yours', async () => (await text('#plus-tiers li[data-tier="1"]')).includes('Yours'));
    if ((await api('GET', '/users/Owner')).profile.plus !== 1) throw new Error('no badge');
    await fits('plus');
    await shot('plus.png');
    log('Inventory of 7 things; a free test pack (+400); Pixels+ Basic (+450) with its badge');

    // Administrators look up someone's Pixels on the Moderation page.
    await openPage('moderation');
    await visible('#moderation');
    await page.fill('#lookup-name', 'Owner');
    await page.click('#lookup-form button[type=submit]');
    await waitFor('the history', async () => (await page.$$('#pixel-history tr')).length === 5);
    log('Moderation: the Owner\'s Pixels history (daily, gift, hat, pack, Pixels+)');

    // The store (docs/store.md): a price on a game, buying it, Creations.
    const topdown = examples.find((g) => g.gameType === 'topdown');
    await page.goto(o.url + `/play#game=${topdown.id}`);
    await visible('#details');
    await waitFor('the game', async () => (await text('#details-title')) === topdown.title);
    await page.click('#details-edit-open');
    await visible('#details-edit');
    await page.fill('#edit-price', '200');
    await page.click('#details-edit button[type=submit]');
    await waitFor('the price', async () => (await text('#notice')).includes('sells for 200 Pixels'));
    await visible('#details-buy');
    if (await page.isVisible('#details-play')) throw new Error('Play shown for a game not bought');
    await page.goto(o.url + '/play#games');
    await waitFor('the card', async () => (await text(`#games li:has(a[href="#game=${topdown.id}"]) button`)) === 'Buy');
    await page.click(`#games li:has(a[href="#game=${topdown.id}"]) button`);
    await visible('#details-buy');
    await page.click('#details-buy');
    await waitFor('the question', async () => (await text('#confirm-title')).includes('200 Pixels'));
    if ((await page.getAttribute('#confirm-yes', 'class')).includes('danger')) throw new Error('a red Buy button');
    await confirm();
    await visible('#details-owned');
    await waitFor('the balance', async () => (await text('#pixels-balance')) === '730');
    if (await page.isVisible('#details-buy')) throw new Error('Buy shown after buying');
    await fits('a paid game');
    await shot('paid-game.png');
    await openPage('creations');
    await visible('#creations-page');
    await visible('#creations-none');
    await fits('creations');
    await shot('creations.png');
    const sold = await api('GET', '/me/pixels', ownerToken);
    if (sold.transactions[0].kind !== 'game') throw new Error('history: ' + JSON.stringify(sold.transactions[0]));
    log('Store: a price set on a game (200), bought from its card, Creations opens');

    // Logging out: a visitor again.
    await openSide();
    await page.click('#logout');
    await visible('#catalog');
    if (await page.evaluate(() => document.body.classList.contains('member'))) throw new Error('still logged in');
  } catch (e) {
    failure = e.message.split('\n')[0];
    console.log(e.message.split('\n').slice(0, 12).join('\n'));
    await shot('failure.png');
  }
  await browser.close();
  if (!failure && lines.some((l) => l.startsWith('CSP blocked'))) failure = 'the page broke its content security policy';
  if (!failure && lines.some((l) => l.startsWith('PAGE ERROR'))) failure = 'the page had a script error';
  console.log(failure ? 'FAILED: ' + failure : `PASSED in ${((Date.now() - started) / 1000).toFixed(1)} s`);
  process.exit(failure ? 1 : 0);
}

main().catch((e) => {
  console.error(e);
  process.exit(2);
});
