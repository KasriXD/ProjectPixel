// The website on phones (docs/website.md#on-a-phone): every page, on the
// phones people have (from a small 320-point Android phone to a large
// iPhone, held upright and sideways), logged out and logged in, must
//  - fit the screen's width (nothing to scroll sideways but lists made to),
//  - have buttons, links and fields large enough for a finger (44 x 44
//    points, Apple's guide; links inside sentences are exempt),
//  - have fields with 16-point text (smaller text makes iPhones zoom in),
//  - have no text smaller than 12 points,
//  - keep a field typed in visible when the on-screen keyboard takes half
//    the screen, and dialogs inside the space left.
// Logging in and making an account are done by tapping and typing, with
// the keyboards phones show for each field (names without capitals, email
// addresses, passwords the phone can save) and Enter (Go) sending a form.
// tools/browser/phone_test.sh prepares the platform.
//
// Usage: node phone_test.js <platform-url> <out-dir>
// Screenshots: phone-<device>-<page>.png in out-dir (one device: all pages).
// PX_PLAYWRIGHT: another Playwright to use (CI uses a newer one here than the other browser
// tests: Chromium 136 and later can pretend a notch and a home bar).
const { chromium } = require(process.env.PX_PLAYWRIGHT || 'playwright');
const fs = require('fs');
const path = require('path');

const root = path.resolve(__dirname, '../..');

// CSS pixels (points) and the screen's density; `sideways` adds the sideways view.
const DEVICES = [
  // The Dynamic Island and the home bar: the page is drawn under them (viewport-fit=cover).
  { id: 'iphone-14-pro', name: 'iPhone 14 Pro', width: 393, height: 852, scale: 3, sideways: true, shots: true,
    insets: { upright: { top: 59, left: 0, right: 0, bottom: 34 }, sideways: { top: 0, left: 59, right: 59, bottom: 21 } } },
  { id: 'iphone-se', name: 'iPhone SE', width: 375, height: 667, scale: 2 },
  { id: 'android', name: 'an Android phone', width: 360, height: 780, scale: 3, sideways: true },
  { id: 'small', name: 'a small phone', width: 320, height: 568, scale: 2 },
];
const KEYBOARD = 0.45; // of the screen's height, upright

// Runs in the page: what is wrong with what is shown now.
function audit(insets) {
  const problems = [];
  const W = window.innerWidth;
  const H = window.innerHeight;
  const name = (e) => {
    if (e.id) return '#' + e.id;
    const cls = typeof e.className === 'string' && e.className.trim() ? '.' + e.className.trim().split(/\s+/)[0] : '';
    const parent = e.parentElement ? name(e.parentElement) + ' > ' : '';
    return parent + e.tagName.toLowerCase() + cls;
  };
  const shown = (e) => {
    if (!e.getClientRects().length) return false;
    for (let x = e; x; x = x.parentElement) {
      const s = getComputedStyle(x);
      if (s.display === 'none' || s.visibility === 'hidden' || Number(s.opacity) === 0) return false;
      if (x.tagName === 'DIALOG' && !x.open) return false;
    }
    const r = e.getBoundingClientRect();
    return r.width > 0 && r.height > 0;
  };
  // Inside something that scrolls sideways (a row of games) or clips.
  const inScroller = (e) => {
    for (let x = e.parentElement; x && x !== document.body; x = x.parentElement) {
      const o = getComputedStyle(x).overflowX;
      if (o === 'auto' || o === 'scroll' || o === 'hidden' || o === 'clip') return x;
    }
    return null;
  };
  const wide = document.documentElement.scrollWidth - W;
  if (wide > 1) problems.push(`the page is ${wide} px wider than the screen`);
  for (const e of document.body.querySelectorAll('*')) {
    if (!shown(e) || e.closest('svg') && e.tagName !== 'svg') continue;
    const r = e.getBoundingClientRect();
    const scroller = inScroller(e);
    if ((r.right > W + 1 || r.left < -1) && !scroller && getComputedStyle(e).position !== 'fixed') {
      problems.push(`${name(e)} goes past the screen's edge (${Math.round(r.left)} to ${Math.round(r.right)} of ${W})`);
    }
  }
  // Things to tap.
  const tappable = 'a[href], button, input:not([type=hidden]), select, textarea, summary, [role=button], [role=tab], [role=menuitem], [role=option], [tabindex]:not([tabindex="-1"])';
  for (const e of document.querySelectorAll(tappable)) {
    if (!shown(e) || e.closest('[inert]')) continue;
    let target = e;
    if ((e.type === 'checkbox' || e.type === 'radio') && e.closest('label')) target = e.closest('label');
    // A link inside a sentence: WCAG's inline exception.
    if (e.tagName === 'A' && getComputedStyle(e).display === 'inline') {
      const block = e.parentElement;
      const words = [...block.childNodes].some((n) => n.nodeType === 3 && n.textContent.trim().length > 0);
      if (words) continue;
    }
    if (e.tagName === 'BUTTON' && e.classList.contains('link') && getComputedStyle(e).display === 'inline') continue;
    const r = target.getBoundingClientRect();
    // Partly scrolled out of a sideways list: the part shown is not its size.
    if (inScroller(target) && (r.left < 0 || r.right > W)) continue;
    if (r.width < 43.5 || r.height < 43.5) {
      problems.push(`${name(e)} is ${Math.round(r.width)} x ${Math.round(r.height)} to tap ("${(e.textContent || e.value || e.getAttribute('aria-label') || '').trim().slice(0, 24)}")`);
    }
  }
  for (const e of document.querySelectorAll('input:not([type=hidden]):not([type=checkbox]):not([type=radio]):not([type=range]):not([type=color]), textarea, select')) {
    if (!shown(e)) continue;
    const size = parseFloat(getComputedStyle(e).fontSize);
    if (size < 16) problems.push(`${name(e)} has ${size}-point text (iPhones zoom in on fields under 16)`);
  }
  // Text.
  const walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT);
  const small = new Set();
  for (let n = walker.nextNode(); n; n = walker.nextNode()) {
    if (!n.textContent.trim() || !n.parentElement || !shown(n.parentElement)) continue;
    const e = n.parentElement;
    const size = parseFloat(getComputedStyle(e).fontSize);
    if (size < 12 && !small.has(e)) {
      small.add(e);
      problems.push(`${name(e)} has ${size}-point text ("${n.textContent.trim().slice(0, 24)}")`);
    }
  }
  // Nothing to read or tap under the notch, the rounded corners or the home bar
  // (the header stays at the top while scrolling; the end of the page above the home bar).
  if (insets) {
    const atEnd = Math.abs(document.documentElement.scrollHeight - window.innerHeight - window.scrollY) < 2;
    // A list that scrolls on its own (the menu) shows its end above the home bar once scrolled there.
    const listEnd = (e) => {
      for (let x = e.parentElement; x && x !== document.body; x = x.parentElement) {
        const o = getComputedStyle(x).overflowY;
        if ((o === 'auto' || o === 'scroll') && x.scrollHeight > x.clientHeight + 1) {
          return Math.abs(x.scrollHeight - x.clientHeight - x.scrollTop) < 2;
        }
      }
      return true;
    };
    // Seen there: the element is what shows at a point of it inside the strip (not
    // something drawn over it, like the top bar, nor clipped away by a scrolling row).
    const seenAt = (e, x, y) => {
      const top = document.elementFromPoint(Math.max(0, Math.min(W - 1, x)), Math.max(0, Math.min(H - 1, y)));
      return top && (top === e || e.contains(top));
    };
    const covered = (e, r) => {
      const cx = (r.left + r.right) / 2;
      const cy = (Math.max(r.top, 0) + Math.min(r.bottom, H)) / 2;
      if (insets.left && r.left < insets.left && r.right > 0 && seenAt(e, (Math.max(r.left, 0) + Math.min(r.right, insets.left)) / 2, cy)) return 'the left edge';
      if (insets.right && r.right > W - insets.right && r.left < W && seenAt(e, (Math.max(r.left, W - insets.right) + Math.min(r.right, W)) / 2, cy)) return 'the right edge';
      if (insets.top && r.top < insets.top && r.bottom > 0 && seenAt(e, cx, (Math.max(r.top, 0) + Math.min(r.bottom, insets.top)) / 2)) return 'the top';
      if (atEnd && listEnd(e) && insets.bottom && r.bottom > H - insets.bottom && r.top < H && seenAt(e, cx, (Math.max(r.top, H - insets.bottom) + Math.min(r.bottom, H)) / 2)) return 'the home bar';
      return '';
    };
    const seen = new Set();
    for (const e of document.querySelectorAll(tappable + ', h1, h2, p, li, span, label, strong')) {
      if (!shown(e) || seen.has(e)) continue;
      if (![...e.childNodes].some((n) => n.nodeType === 3 && n.textContent.trim()) && !e.matches(tappable)) continue;
      const r = e.getBoundingClientRect();
      if (r.bottom < 0 || r.top > H) continue;
      const where = covered(e, r);
      if (where) {
        seen.add(e);
        problems.push(`${name(e)} is under ${where} ("${(e.textContent || '').trim().slice(0, 24)}")`);
      }
    }
  }
  // Open dialogs fit the screen.
  for (const d of document.querySelectorAll('dialog[open]')) {
    const r = d.getBoundingClientRect();
    if (r.bottom > H + 1 || r.top < -1 || r.right > W + 1 || r.left < -1) {
      problems.push(`the dialog ${name(d)} does not fit the screen (${Math.round(r.width)} x ${Math.round(r.height)} at ${Math.round(r.left)},${Math.round(r.top)})`);
    }
  }
  return problems;
}

// Runs in the page: the field being typed in, and whether it shows.
function focusShown() {
  const e = document.activeElement;
  if (!e || e === document.body) return 'nothing has the keyboard';
  const r = e.getBoundingClientRect();
  const v = window.visualViewport;
  const top = v ? v.offsetTop : 0;
  const bottom = top + (v ? v.height : window.innerHeight);
  if (r.top < top - 1 || r.bottom > bottom + 1) return `${e.id || e.tagName} is hidden by the keyboard (${Math.round(r.top)} to ${Math.round(r.bottom)}, the screen shows ${Math.round(top)} to ${Math.round(bottom)})`;
  return '';
}

async function main() {
  const [url0, out] = process.argv.slice(2);
  if (!url0 || !out) throw new Error('usage: node phone_test.js <platform-url> <out-dir>');
  const url = url0.replace(/\/$/, '');
  const started = Date.now();
  const log = (text) => console.log(`[${((Date.now() - started) / 1000).toFixed(1)} s] ${text}`);
  const api = async (method, p, token, body) => {
    const res = await fetch(url + '/api/v1' + p, {
      method,
      headers: { ...(token ? { Authorization: 'Bearer ' + token } : {}), 'Content-Type': 'application/json' },
      body: body ? JSON.stringify(body) : undefined,
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(`${method} ${p}: ${res.status} ${JSON.stringify(data)}`);
    return data;
  };

  // Something on every page: friends, a message, a community with posts and
  // a report, groups, an item bought, Pixels.
  const owner = await api('POST', '/accounts', null, { username: 'Owner', password: 'owner-pass-123' });
  const kind = await api('POST', '/accounts', null, { username: 'Kind', password: 'kind-pass-123' });
  const rude = await api('POST', '/accounts', null, { username: 'Rude', password: 'rude-pass-123' });
  await api('POST', '/friends/requests', kind.token, { username: 'Owner' });
  await api('POST', '/friends/requests/Kind/accept', owner.token);
  await api('POST', '/friends/requests', rude.token, { username: 'Owner' });
  await api('PATCH', '/me', kind.token, { status: 'Collecting every coin in every level' });
  await api('POST', '/messages/Owner', kind.token, { body: 'Hi Owner! Want to collect coins together? I found a secret room behind the waterfall.' });
  await api('POST', '/messages/Kind', owner.token, { body: 'Yes! See you in the platformer.' });
  const { community } = await api('POST', '/communities', owner.token, {
    name: 'Coin Collectors', description: 'Every coin, every level.\nShare your routes.', emblem: 5, joinMode: 'open',
  });
  await api('POST', `/communities/${community.id}/members`, kind.token);
  await api('POST', `/communities/${community.id}/members`, rude.token);
  await api('POST', `/communities/${community.id}/posts`, owner.token, { body: 'Welcome! Post your best times here.' });
  await api('POST', `/communities/${community.id}/posts`, kind.token, { body: 'Level 1 in 41 seconds, every coin.' });
  // Posts 2.0: pictures (a screenshot and pixel art), a link to another website, a
  // mention, replies and reactions.
  const upload = async (token, file) => {
    const res = await fetch(url + '/api/v1/pictures', {
      method: 'POST', headers: { Authorization: 'Bearer ' + token, 'Content-Type': 'image/png' }, body: fs.readFileSync(file),
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) throw new Error(`uploading ${file}: ${res.status} ${JSON.stringify(data)}`);
    return data.picture.id;
  };
  const shot = await upload(owner.token, path.join(root, 'docs/images/layers.png'));
  const art = await upload(kind.token, path.join(root, 'examples/platformer/assets/tiles.png'));
  const route = await api('POST', `/communities/${community.id}/posts`, owner.token, {
    body: 'New route through the hills, found by @Kind. The map: https://example.com/hills-map', pictures: [shot],
  });
  await api('POST', `/communities/${community.id}/posts`, kind.token, { body: 'Thanks! These are the tiles I followed.', replyTo: route.post.id, pictures: [art] });
  await api('POST', `/communities/${community.id}/posts`, rude.token, { body: '@Kind how long did it take?', replyTo: route.post.id });
  await api('PUT', `/communities/${community.id}/posts/${route.post.id}/reactions/like`, kind.token);
  await api('PUT', `/communities/${community.id}/posts/${route.post.id}/reactions/cheer`, rude.token);
  const post = await api('POST', `/communities/${community.id}/posts`, rude.token, { body: 'This community is stupid' });
  await api('POST', `/communities/${community.id}/posts/${post.post.id}/reports`, kind.token, { reason: 'Insulting people' });
  // Groups: one the owner runs (a member with a role of its own, a shout, someone
  // waiting to join) and one that gave the owner a role (a notification).
  const { group } = await api('POST', '/groups', owner.token, {
    name: 'Speed Runners', description: 'We finish levels fast.\nPost your times in the shout.', emblem: 3, joinMode: 'approval',
  });
  await api('POST', `/groups/${group.id}/members`, kind.token);
  await api('POST', `/groups/${group.id}/requests/Kind`, owner.token);
  const captain = await api('POST', `/groups/${group.id}/roles`, owner.token, { name: 'Captain', rank: 100, permissions: ['shout', 'accept'] });
  await api('PUT', `/groups/${group.id}/members/Kind/role`, owner.token, { roleId: captain.role });
  await api('PUT', `/groups/${group.id}/shout`, kind.token, { text: 'Race night on Friday! Bring your fastest route through the hills.' });
  await api('POST', `/groups/${group.id}/members`, rude.token);
  await api('PATCH', '/me', owner.token, { mainGroup: group.id });
  const { group: club } = await api('POST', '/groups', kind.token, { name: 'Waterfall Club', description: 'Secret rooms.', emblem: 7, joinMode: 'approval' });
  await api('POST', `/groups/${club.id}/members`, owner.token); // (the website's administrator joins at once)
  const clubRoles = (await api('GET', `/groups/${club.id}/roles`)).roles;
  await api('PUT', `/groups/${club.id}/members/Owner/role`, kind.token, { roleId: clubRoles.find((r) => r.name === 'Admin').id });
  // The example group owns the top-down example (its Games tab).
  const makers = (await api('GET', '/groups?search=Makers')).groups[0];
  await api('POST', '/me/pixels/daily', owner.token);
  await api('POST', '/catalog/hat_cap/buy', owner.token).catch(() => {});
  const games = (await api('GET', '/games')).games;
  if (games.length < 2) throw new Error('the example games are not published');
  await api('POST', `/games/${games[0].id}/join`, owner.token);

  // Pages, logged out and in.
  const visitorPages = [
    ['games', '#games', '#catalog'], ['charts', '#charts', '#charts'], ['game', `#game=${games[0].id}`, '#details'],
    ['person', '#user=Pixel_Examples', '#person'], ['communities', '#communities', '#communities-page'],
    ['community', `#community=${community.id}`, '#community'], ['thread', `#post=${community.id}/${route.post.id}`, '#community'],
    ['catalog', '#items', '#items-page'], ['search', '#search=games/Example', '#search-page'], ['login', '#login', '#login'],
    ['groups', '#groups', '#groups-page'], ['group', `#group=${group.id}`, '#group'],
  ];
  const memberPages = [
    ['home', '#home', '#home'], ['messages', '#messages', '#messages-page'], ['conversation', '#messages=Kind', '#messages-page'],
    ['friends', '#friends', '#friends'], ['avatar', '#avatar', '#avatar-page'], ['inventory', '#inventory', '#inventory-page'],
    ['creations', '#creations', '#creations-page'], ['plus', '#plus', '#plus-page'], ['pixels', '#pixels', '#pixels-page'],
    ['settings', '#you', '#you'], ['moderation', '#moderation', '#moderation'], ['profile', '#user=Owner', '#person'],
    ['game', `#game=${games[1].id}`, '#details'], ['community', `#community=${community.id}`, '#community'],
    ['thread', `#post=${community.id}/${route.post.id}`, '#community'], ['notifications', '#notifications', '#notifications-page'],
    ['catalog', '#items', '#items-page'], ['people', '#search=people/K', '#search-page'],
    ['groups', '#groups', '#groups-page'], ['group', `#group=${group.id}`, '#group'], ['other group', `#group=${club.id}`, '#group'],
  ];

  const browser = await chromium.launch();
  const failures = [];
  let checked = 0;
  const pageErrors = [];
  // PHONE_TEST_ONLY=iphone-se: one phone (while fixing).
  for (const device of DEVICES.filter((d) => !process.env.PHONE_TEST_ONLY || d.id === process.env.PHONE_TEST_ONLY)) {
    const views = [{ width: device.width, height: device.height, how: 'upright' }];
    if (device.sideways) views.push({ width: device.height, height: device.width, how: 'sideways' });
    for (const view of views) {
      const where = `${device.name} ${view.how} (${view.width} x ${view.height})`;
      const context = await browser.newContext({
        viewport: { width: view.width, height: view.height }, deviceScaleFactor: device.scale, isMobile: true, hasTouch: true,
      });
      const page = await context.newPage();
      let insets = device.insets ? device.insets[view.how] : null;
      if (insets) {
        // Chromium 136 and later can pretend the screen has a notch and a home bar; an older
        // one checks everything else and says so.
        try {
          const cdp = await context.newCDPSession(page);
          await cdp.send('Emulation.setSafeAreaInsetsOverride', { insets });
        } catch (e) {
          console.log(`NOTE: ${where}: this browser cannot pretend a notch (${e.message.split('\n')[0]}): not checked`);
          insets = null;
        }
      }
      page.on('pageerror', (e) => pageErrors.push(`${where}: ${e.message}`));
      const until = async (fn, arg, seconds = 20) => {
        const end = Date.now() + seconds * 1000;
        while (Date.now() < end) {
          if (await page.evaluate(fn, arg)) return true;
          await page.waitForTimeout(50);
        }
        return false;
      };
      const settle = async (section) => {
        if (!(await until((s) => { const e = document.querySelector(s); return e && !e.hidden; }, section))) {
          throw new Error(`${where}: ${section} did not open`);
        }
        await page.waitForLoadState('networkidle').catch(() => {});
        await page.waitForTimeout(400); // pictures, avatars and the drawer settle
      };
      const check = async (label) => {
        ++checked;
        const problems = await page.evaluate(audit, insets);
        // Scrolled down (the header stays) and to the end (above the home bar).
        if (insets) {
          await page.evaluate(() => window.scrollTo(0, Math.min(300, document.documentElement.scrollHeight)));
          await page.waitForTimeout(100);
          problems.push(...(await page.evaluate(audit, insets)).filter((p) => / is under /.test(p)));
          await page.evaluate(() => {
            window.scrollTo(0, document.documentElement.scrollHeight);
            // Lists that scroll on their own (the menu, a conversation), to their ends too.
            for (const x of document.querySelectorAll('*')) {
              const o = getComputedStyle(x).overflowY;
              if ((o === 'auto' || o === 'scroll') && x.scrollHeight > x.clientHeight + 1) x.scrollTop = x.scrollHeight;
            }
          });
          await page.waitForTimeout(100);
          problems.push(...(await page.evaluate(audit, insets)).filter((p) => / is under /.test(p)));
          await page.evaluate(() => window.scrollTo(0, 0));
        }
        for (const p of [...new Set(problems)]) failures.push(`${where}, ${label}: ${p}`);
        if (device.shots && view.how === 'upright') {
          await page.screenshot({ path: path.join(out, `phone-${device.id}-${label.replace(/[^a-z0-9]+/gi, '-')}.png`) }).catch(() => {});
        }
      };
      const visit = async (label, hash, section) => {
        await page.goto(`${url}/play${hash}`);
        await settle(section);
        await check(label);
      };

      try {
      for (const [label, hash, section] of visitorPages) await visit(`visitor ${label}`, hash, section);
      // The sidebar (a drawer on phones) and the search's suggestions.
      await page.goto(`${url}/play#games`);
      await settle('#catalog');
      if (await page.isVisible('#menu-button')) {
        await page.tap('#menu-button');
        await until(() => document.body.classList.contains('menu-open'));
        await page.waitForTimeout(400);
        await check('visitor menu');
        // Closed by tapping beside it (the shade over the page).
        await page.tap('#side-shade', { position: { x: view.width - 12, y: Math.round(view.height / 2) }, timeout: 5000 });
        if (!(await until(() => !document.body.classList.contains('menu-open'), null, 5))) failures.push(`${where}: tapping beside the menu did not close it`);
        await page.waitForTimeout(400);
      }

      // Logging in by typing: on the first view of each phone, a new account
      // the first time, then the owner.
      await page.goto(`${url}/play#login`);
      await settle('#login');
      const fields = await page.evaluate(() => {
        const a = (id, n) => document.getElementById(id) && document.getElementById(id).getAttribute(n);
        return { name: [a('username', 'autocomplete'), a('username', 'autocapitalize'), a('username', 'enterkeyhint')],
          password: [a('password', 'autocomplete'), a('password', 'enterkeyhint')] };
      });
      if (fields.name[0] !== 'username' || !['off', 'none'].includes(fields.name[1])) failures.push(`${where}: the name field's keyboard: ${fields.name}`);
      if (fields.password[0] !== 'current-password') failures.push(`${where}: the password field: ${fields.password}`);
      if (fields.name[2] !== 'next' || fields.password[1] !== 'go') failures.push(`${where}: Enter keys: name ${fields.name[2]}, password ${fields.password[1]}`);
      const keyboardUp = async (label) => {
        await page.setViewportSize({ width: view.width, height: Math.round(view.height * (view.how === 'upright' ? 1 - KEYBOARD : 0.4)) });
        await page.waitForTimeout(300);
        const hidden = await page.evaluate(focusShown);
        if (hidden) failures.push(`${where}, ${label}, the keyboard up: ${hidden}`);
        const problems = await page.evaluate(audit, null);
        for (const p of problems.filter((x) => /dialog|wider/.test(x))) failures.push(`${where}, ${label}, the keyboard up: ${p}`);
        await page.setViewportSize({ width: view.width, height: view.height });
        await page.waitForTimeout(150);
      };
      if (device === DEVICES[0] && view.how === 'upright') {
        // A new account: name, password, then "Create account".
        await page.tap('#username');
        await page.keyboard.type('Newcomer');
        await page.keyboard.press('Enter'); // next: the password
        if ((await page.evaluate(() => document.activeElement.id)) !== 'password') failures.push(`${where}: Enter in the name field did not go to the password`);
        await page.keyboard.type('newcomer-pass-123');
        await keyboardUp('logging in');
        await page.tap('#register');
        if (!(await until(() => !!sessionStorage.getItem('px.token')))) throw new Error(`${where}: making an account by typing did not log in`);
        log(`${where}: made an account by tapping and typing`);
        await page.evaluate(() => { sessionStorage.clear(); localStorage.clear(); });
        await page.goto(`${url}/play#login`);
        await page.reload();
        await settle('#login');
      }
      await page.tap('#username');
      await page.keyboard.type('Owner');
      await page.keyboard.press('Enter');
      await page.keyboard.type('owner-pass-123');
      await page.keyboard.press('Enter'); // Go: logs in
      if (!(await until(() => !!sessionStorage.getItem('px.token')))) throw new Error(`${where}: logging in by typing and Enter did not work`);
      await page.waitForTimeout(300);

      for (const [label, hash, section] of memberPages) await visit(label, hash, section);

      // Typing with the keyboard up: a message, a post, the search.
      await page.goto(`${url}/play#messages=Kind`);
      await settle('#messages-page');
      await page.tap('#message-body');
      await page.keyboard.type('On my way!');
      await keyboardUp('a message');
      await page.goto(`${url}/play#community=${community.id}`);
      await settle('#community');
      if (await page.isVisible('#post-body')) {
        await page.tap('#post-body');
        await page.keyboard.type('Level 2 next.');
        await keyboardUp('a post');
      }
      await page.tap('#find');
      await page.keyboard.type('Ex');
      await until(() => !document.getElementById('find-menu').hidden, null, 5);
      await page.waitForTimeout(300);
      await check('search suggestions');
      await keyboardUp('the search');
      await page.keyboard.press('Escape');

      // Menus and dialogs.
      await page.goto(`${url}/play#home`);
      await settle('#home');
      if (await page.isVisible('#menu-button')) {
        await page.tap('#menu-button');
        await until(() => document.body.classList.contains('menu-open'));
        await page.waitForTimeout(400);
        await check('menu');
        // Closed by tapping beside it (the shade over the page).
        await page.tap('#side-shade', { position: { x: view.width - 12, y: Math.round(view.height / 2) }, timeout: 5000 });
        if (!(await until(() => !document.body.classList.contains('menu-open'), null, 5))) failures.push(`${where}: tapping beside the menu did not close it`);
        await page.waitForTimeout(400);
      }
      if (await page.isVisible('#me-button')) {
        await page.tap('#me-button');
        await page.waitForTimeout(200);
        await check('your menu');
        await page.keyboard.press('Escape');
      }
      await page.goto(`${url}/play#items`);
      await settle('#items-page');
      await until(() => document.querySelectorAll('#item-list [data-item]').length > 10, null, 30);
      await page.tap('[data-item=hat_cowboy]');
      await until(() => document.getElementById('item-dialog').open);
      await page.waitForTimeout(300);
      await check('an item');
      await page.keyboard.press('Escape');
      await page.goto(`${url}/play#community=${community.id}`);
      await settle('#community');
      const report = await page.$('#posts button:has-text("Report")');
      if (report) {
        await report.tap();
        await until(() => document.getElementById('report-dialog').open);
        await page.waitForTimeout(300);
        await check('reporting');
        const reason = await page.$('#report-dialog textarea, #report-dialog input[type=text]');
        if (reason) {
          await reason.tap();
          await keyboardUp('reporting');
        }
        await page.keyboard.press('Escape');
      }
      // A group: each tab, a member's menu, the editor, and a shout and a new
      // group typed with the keyboard up.
      await page.goto(`${url}/play#group=${group.id}`);
      await settle('#group');
      await until(() => document.getElementById('group-title').textContent === 'Speed Runners', null, 10);
      for (const [tab, ready] of [['members', '#group-member-list li'], ['requests', '#group-request-list li'],
        ['roles', '#group-role-list li'], ['log', '#group-log li']]) {
        await page.tap(`#gtab-${tab}`);
        if (!(await until((s) => !!document.querySelector(s), ready, 10))) failures.push(`${where}: the group's ${tab} tab stayed empty`);
        await page.waitForTimeout(300);
        await check(`group ${tab}`);
      }
      // A group's games (docs/website.md#games-of-a-group).
      await page.goto(`${url}/play#group=${makers.id}`);
      await settle('#group');
      await until(() => document.getElementById('group-title').textContent === 'Project Pixel Makers', null, 10);
      await page.tap('#gtab-games');
      if (!(await until(() => !!document.querySelector('#group-game-list li'), null, 10))) failures.push(`${where}: the group's games tab stayed empty`);
      await check('group games');
      await page.goto(`${url}/play#group=${group.id}`);
      await settle('#group');
      await until(() => document.getElementById('group-title').textContent === 'Speed Runners', null, 10);
      await page.tap('#gtab-members');
      await until(() => !!document.querySelector('#group-member-list li[data-user=Kind] summary'), null, 10);
      await page.tap('#group-member-list li[data-user=Kind] summary');
      await page.waitForTimeout(200);
      await check("a member's menu");
      await page.tap('#group-member-list li[data-user=Kind] summary');
      await page.tap('#group-actions button:has-text("Edit")');
      await settle('#group-edit');
      await check('editing a group');
      await page.tap('#group-edit-cancel');
      await page.tap('#group-shout-text');
      await page.keyboard.type('See you there!');
      await keyboardUp('a shout');
      await page.goto(`${url}/play#groups`);
      await settle('#groups-page');
      await page.tap('#group-new');
      await settle('#group-form');
      await check('starting a group');
      await page.tap('#group-name');
      await page.keyboard.type('Night Owls');
      await keyboardUp('starting a group');
      // Posts 2.0: a picture made bigger, the reactions to choose from, who
      // reacted, a reply typed with the keyboard up, and the question before
      // leaving for another website.
      await page.goto(`${url}/play#post=${community.id}/${route.post.id}`);
      await settle('#post-thread-panel');
      await until(() => [...document.querySelectorAll('#post-thread .post-picture img')].every((i) => i.complete && i.naturalWidth > 0), null, 10);
      await page.tap('#post-thread .post-picture');
      if (!(await until(() => document.getElementById('picture-dialog').open && document.getElementById('picture-full').naturalWidth > 0, null, 10))) {
        failures.push(`${where}: tapping a picture did not show it bigger`);
      }
      await page.waitForTimeout(300);
      await check('a picture');
      await page.tap('#picture-close');
      await page.tap('#post-thread > li:first-child .react');
      await until(() => !document.querySelector('#post-thread > li:first-child .reaction-picker').hidden, null, 5);
      await check('reacting');
      await page.tap('#post-thread > li:first-child .reaction-picker [aria-label=Love]');
      if (!(await until(() => /Love: 1/.test([...document.querySelectorAll('#post-thread > li:first-child .reactions .reaction')].map((b) => b.getAttribute('aria-label')).join()), null, 5))) {
        failures.push(`${where}: tapping Love did not add a reaction`);
      }
      await page.tap('#post-thread > li:first-child .reactions .reaction[aria-pressed=true]'); // and taken back
      await until(() => !document.querySelector('#post-thread > li:first-child .reactions .reaction[aria-pressed=true]'), null, 5);
      await page.tap('#post-thread > li:first-child button:has-text("Who reacted")');
      await until(() => document.getElementById('people-dialog').open, null, 5);
      await page.waitForTimeout(200);
      await check('who reacted');
      await page.tap('#people-close');
      await page.tap('#post-thread > li:first-child button:has-text("Reply")');
      await until(() => document.activeElement && document.activeElement.closest('.reply-form'), null, 5);
      await page.keyboard.type('Me too, @K');
      await until(() => { const l = document.querySelector('.reply-form .mention-list'); return l && !l.hidden; }, null, 5);
      await page.waitForTimeout(200);
      await check('a reply');
      await keyboardUp('a reply');
      await page.tap('.reply-form button:has-text("Cancel")');
      await page.tap('#post-thread a.outside');
      if (!(await until(() => document.getElementById('confirm-dialog').open, null, 5))) failures.push(`${where}: a link to another website did not ask first`);
      await page.waitForTimeout(200);
      await check('leaving');
      await page.keyboard.press('Escape');
      log(`${where}: checked`);
      } catch (e) {
        // The first line, and what Playwright was waiting for.
        const waiting = e.message.split('\n').find((l) => /waiting for/.test(l));
        failures.push(`${where}: stopped: ${e.message.split('\n')[0]}${waiting ? ` (${waiting.trim()})` : ''}`);
      }
      await context.close();
    }
  }
  await browser.close();
  for (const e of pageErrors) failures.push('page error: ' + e);
  if (failures.length) {
    // The same problem on many pages is listed once, with how often.
    const counts = new Map();
    for (const f of failures) counts.set(f, (counts.get(f) || 0) + 1);
    for (const [f, n] of counts) console.log(`PROBLEM: ${f}${n > 1 ? ` (${n} times)` : ''}`);
    console.log(`FAILED: ${failures.length} problems in ${checked} pages and views`);
    process.exit(1);
  }
  console.log(`PASSED: ${checked} pages and views on ${DEVICES.length} phones (upright and sideways): nothing past the screen's edge, everything large enough to tap, 16-point fields, readable text, fields shown above the keyboard; an account made and logging in done by tapping and typing`);
}

main().catch((e) => {
  console.log('FAILED: ' + e.message);
  process.exit(1);
});
