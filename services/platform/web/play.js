// The website (docs/website.md, docs/platform.md#browsers): games with their
// pages, likes and leaderboards, people's pages, communities with posts,
// groups with members and roles, friends, your account, moderation for
// administrators, and playing with
// the WebAssembly player against the same game servers as the apps. Anyone
// can look around; playing, liking, posting and friends need an account.
// All text from the platform goes in with textContent.
//
// Pages (the address's #): home (members: hello, friends, Continue,
// Recommended), charts, chart=ID, search=KIND/WORDS, messages[=NAME],
// inventory, plus (Pixels+), pixels, games, game=ID (a game's page), user=NAME,
// communities, community=ID, post=COMMUNITY/POST (a post with its replies),
// groups, group=ID, notifications, friends, you, moderation, login, play=ID,
// join=NAME (a friend's game). play= and join= start the player only after a
// click on this page (see route()). Links in the platform's email:
// verify=TOKEN confirms an address, reset=TOKEN chooses a new password
// (docs/accounts.md); the token leaves the address at once. Without a
// browser player the website still has everything but playing.
'use strict';

(() => {
  const $ = (id) => document.getElementById(id);
  const sections = ['login', 'forgot-page', 'reset-page', 'home', 'charts', 'search-page', 'messages-page', 'inventory-page',
    'plus-page', 'creations-page', 'catalog', 'details', 'person', 'communities-page', 'community', 'groups-page', 'group', 'notifications-page',
    'moderation', 'game', 'friends', 'you', 'avatar-page', 'items-page', 'pixels-page'];
  const store = {
    get: (k) => { try { return sessionStorage.getItem(k); } catch { return null; } },
    set: (k, v) => { try { sessionStorage.setItem(k, v); } catch { /* private mode */ } },
    del: (k) => { try { sessionStorage.removeItem(k); } catch { /* private mode */ } },
  };
  const SOCIAL_POLL_MS = 15000;
  let token = store.get('px.token');
  let user = null; // { id, username, ... }
  let profile = null; // your own profile
  let social = { friends: [], incoming: [], outgoing: [], invitations: [] };
  let started = false; // the player is running (it cannot be unloaded: leaving reloads the page)
  let playingGame = null; // the id of the game being played, when known
  let joined = false;
  let searchTimer = 0;
  let suggestTimer = 0;
  let pollTimer = 0;
  let boards = [];
  let platform = { webPlayer: false, mail: false, firstAccountAdmin: false };
  let gameType = '';
  let reportTarget = null; // { path, done }
  let resetToken = null;
  const pictures = new Map(); // "id:hash" -> object URL
  const invited = new Set();

  // --- Helpers -------------------------------------------------------------------------------

  // el('li', { className: 'x' }, child, 'text', ...): elements without HTML parsing.
  function el(tag, props, ...children) {
    const e = document.createElement(tag);
    if (props) {
      for (const [k, v] of Object.entries(props)) {
        if (k === 'dataset') Object.assign(e.dataset, v);
        else if (k === 'onclick') e.addEventListener('click', v);
        else e[k] = v;
      }
    }
    for (const c of children) {
      if (c === null || c === undefined || c === false) continue;
      e.append(c instanceof Node ? c : document.createTextNode(String(c)));
    }
    return e;
  }

  function button(text, onclick, className) {
    return el('button', { type: 'button', className: className || '', onclick }, text);
  }

  function avatar(index, big) {
    const i = Number.isInteger(index) && index >= 0 && index < 16 ? index : 0;
    return el('span', { className: `avatar av${i}${big ? ' big' : ''}`, ariaHidden: 'true' });
  }

  // An icon from the page's sprite (<symbol id="i-NAME">).
  function icon(iconName) {
    const ns = 'http://www.w3.org/2000/svg';
    const svg = document.createElementNS(ns, 'svg');
    svg.setAttribute('class', 'icon');
    svg.setAttribute('aria-hidden', 'true');
    const use = document.createElementNS(ns, 'use');
    use.setAttribute('href', `#i-${iconName}`);
    svg.append(use);
    return svg;
  }

  // The Pixels+ badge next to a name (tier 1-3).
  function plusBadge(tier) {
    if (!tier) return ''; // (replaceChildren would write null out)
    return el('span', { className: 'plus-badge', title: ['', 'Pixels+ Basic', 'Pixels+', 'Pixels+ Premium'][tier] || 'Pixels+' }, '+');
  }

  // The sidebar: always there on wide screens; a drawer from the menu button on narrow ones.
  // On narrow screens the sidebar's counts are out of sight: their sum shows on the menu button.
  function drawMenuBadge() {
    const n = ['friends-badge', 'messages-badge', 'notifications-badge', 'reports-badge']
      .reduce((sum, id) => sum + ($(id).hidden ? 0 : Number($(id).textContent) || 0), 0);
    $('menu-badge').textContent = String(n);
    $('menu-badge').hidden = n === 0;
    $('menu-button').setAttribute('aria-label', n ? `Menu (${n} new)` : 'Menu');
  }

  function openMenu(open) {
    document.body.classList.toggle('menu-open', !!open);
    $('menu-button').setAttribute('aria-expanded', String(!!open));
    $('side-shade').hidden = !open;
  }

  let shown = '';
  let nextNotice = ''; // for the next page (after logging in)
  function show(name) {
    if (name !== shown) notice(nextNotice); // a notice is about the page it was shown on
    nextNotice = '';
    shown = name;
    for (const s of sections) $(s).hidden = s !== name;
    const page = name === 'details' || name === 'catalog' ? 'games'
      : name === 'community' || name === 'communities-page' ? 'communities'
        : name === 'group' ? 'groups'
          : name === 'person' && user && location.hash === `#user=${encodeURIComponent(user.username)}` ? 'profile'
            : name.endsWith('-page') ? name.slice(0, -5) : name;
    for (const a of document.querySelectorAll('#nav a, #side-nav a')) {
      const here = a.dataset.page === page;
      a.classList.toggle('current', here);
      if (here) a.setAttribute('aria-current', 'page');
      else a.removeAttribute('aria-current');
    }
    openMenu(false);
    $('invitations').hidden = !(name === 'home' || name === 'catalog' || name === 'friends') || social.invitations.length === 0;
  }

  function message(text) {
    $('message').textContent = text || '';
    $('message').hidden = !text;
    if (text) $('notice').hidden = true;
  }

  function notice(text) {
    $('notice').textContent = text || '';
    $('notice').hidden = !text;
    if (text) $('message').hidden = true;
  }

  async function api(method, path, body) {
    const headers = { Accept: 'application/json' };
    if (token) headers.Authorization = 'Bearer ' + token;
    if (body !== undefined) headers['Content-Type'] = 'application/json';
    const res = await fetch(path, { method, headers, body: body === undefined ? undefined : JSON.stringify(body) });
    let data = {};
    try { data = await res.json(); } catch { /* not JSON */ }
    if (!res.ok) {
      const err = new Error((data.error && data.error.message) || `The platform answered ${res.status}`);
      err.status = res.status;
      throw err;
    }
    return data;
  }

  // Runs an action; errors go to the message line (an earlier one goes away).
  async function act(fn) {
    message('');
    try {
      await fn();
    } catch (e) {
      message(e.message);
    }
  }

  const name = (n) => encodeURIComponent(n);
  const plural = (n, one, many) => `${n} ${n === 1 ? one : many}`;
  const day = (t) => new Date(t * 1000).toISOString().slice(0, 10);

  // "5 minutes ago", or the date for older things.
  function when(t) {
    const s = Math.max(0, Date.now() / 1000 - t);
    if (s < 60) return 'just now';
    if (s < 3600) return plural(Math.floor(s / 60), 'minute', 'minutes') + ' ago';
    if (s < 86400) return plural(Math.floor(s / 3600), 'hour', 'hours') + ' ago';
    if (s < 7 * 86400) return plural(Math.floor(s / 86400), 'day', 'days') + ' ago';
    return day(t);
  }

  const personLink = (username, className) => el('a', { href: `#user=${name(username)}`, className: className || 'person' }, username);
  const isAdmin = () => !!(user && user.role === 'admin');

  // Pages that need an account: log in first, then come back.
  function needLogin(hash) {
    store.set('px.after', hash || location.hash || '#home');
    if (location.hash !== '#login') history.replaceState(null, '', location.pathname + location.search + '#login');
    loginPage();
  }

  function loginPage() {
    show('login');
    $('forgot-line').hidden = !platform.mail;
    $('first-account').hidden = !platform.firstAccountAdmin;
    $('username').focus();
  }

  // A yes/no question in a dialog; resolves to { ok, note }.
  // A question with Yes / Cancel; the Yes button is red unless `safe` (buying, say).
  function ask(title, text, yes, withNote, safe) {
    $('confirm-title').textContent = title;
    $('confirm-text').textContent = text;
    $('confirm-yes').textContent = yes || 'Yes';
    $('confirm-yes').className = safe ? '' : 'danger';
    $('confirm-note-label').hidden = !withNote;
    $('confirm-note').value = '';
    const dialog = $('confirm-dialog');
    return new Promise((resolve) => {
      const done = () => {
        dialog.removeEventListener('close', done);
        resolve({ ok: dialog.returnValue === 'yes', note: $('confirm-note').value.trim() });
      };
      dialog.returnValue = '';
      dialog.addEventListener('close', done);
      dialog.showModal();
    });
  }

  // Reports: about a person, a game, a post or a community.
  function openReport(title, path, lead) {
    reportTarget = { path };
    $('report-title').textContent = title;
    $('report-lead').textContent = lead || 'What is wrong? A moderator reads every report.';
    $('report-reason').value = '';
    $('report-dialog').showModal();
  }

  // As project::formatScore: whole numbers as they are, others with two
  // decimals; times as m:ss.cc.
  function scoreText(value, format) {
    if (format !== 'time') return Number.isInteger(value) ? String(value) : value.toFixed(2);
    const hundredths = Math.round(Math.max(0, Math.min(value, 1e12)) * 100);
    const m = Math.floor(hundredths / 6000);
    const s = Math.floor((hundredths % 6000) / 100);
    const h = hundredths % 100;
    return `${m}:${String(s).padStart(2, '0')}.${String(h).padStart(2, '0')}`;
  }

  function presenceText(p) {
    if (p.state === 'playing') return p.gameTitle ? 'Playing ' + p.gameTitle : 'Playing';
    return p.state === 'online' ? 'Online' : 'Offline';
  }

  // A game's picture: fetched with the login (private games need it), shown from a blob.
  async function picture(game) {
    if (!game.thumbnail) return null;
    const key = `${game.id}:${game.thumbnail}`;
    if (pictures.has(key)) return pictures.get(key);
    const res = await fetch(`/api/v1/games/${game.id}/thumbnail`, { headers: token ? { Authorization: 'Bearer ' + token } : {} });
    if (!res.ok || res.status === 204) return null;
    const url = URL.createObjectURL(await res.blob());
    pictures.set(key, url);
    return url;
  }

  function pictureBox(game, className) {
    const box = el('div', { className }, el('span', { className: 'type' }, game.gameType || 'game'));
    box.dataset.tone = String(game.id % 6);
    picture(game).then((url) => {
      if (!url) return;
      box.replaceChildren(el('img', { src: url, alt: '', loading: 'lazy' }));
    }).catch(() => {});
    return box;
  }

  // --- Logging in ------------------------------------------------------------------------------

  async function signedIn(u, t) {
    user = u;
    if (t) {
      token = t;
      store.set('px.token', t);
    }
    $('who-name').textContent = u.username;
    $('who').hidden = false;
    $('me-name').textContent = u.username;
    $('me-profile').href = `#user=${name(u.username)}`;
    $('me').hidden = false;
    $('who').href = `#user=${name(u.username)}`;
    $('profile-link').href = `#user=${name(u.username)}`;
    $('visitor').hidden = true;
    document.body.classList.add('member');
    document.body.classList.toggle('admin', isAdmin());
    platform.firstAccountAdmin = false;
    $('pixels-link').hidden = false;
    refreshBalance().catch(() => {});
    await loadProfile().catch(() => {});
    await refreshSocial().catch(() => {});
    clearInterval(pollTimer);
    pollTimer = setInterval(() => refreshSocial().catch(() => {}), SOCIAL_POLL_MS);
  }

  async function logIn(register) {
    message('');
    const username = $('username').value.trim();
    const password = $('password').value;
    if (!username || !password) {
      message('Enter a name and a password.');
      return;
    }
    try {
      const data = await api('POST', register ? '/api/v1/accounts' : '/api/v1/sessions', { username, password });
      $('password').value = '';
      await signedIn(data.user, data.token);
      if (register && data.user.role === 'admin') {
        nextNotice = `Welcome, ${data.user.username}! You are this website's administrator: reports come to the Moderation page.`;
      }
      const after = store.get('px.after');
      store.del('px.after');
      const next = after && after !== '#login' ? after : '#home';
      if (location.hash === next) route();
      else location.hash = next;
    } catch (e) {
      message(e.message);
    }
  }

  async function logOut() {
    try { await api('DELETE', '/api/v1/sessions/current'); } catch { /* gone already */ }
    token = null;
    user = null;
    store.del('px.token');
    history.replaceState(null, '', '/play#games');
    location.reload(); // a fresh page for the visitor
  }

  // Logged out by the platform (a new password, a deleted account): back to
  // logging in on this page, keeping what it says.
  function loggedOut() {
    token = null;
    user = null;
    profile = null;
    store.del('px.token');
    clearInterval(pollTimer);
    $('who').hidden = true;
    $('me').hidden = true;
    closeMeMenu();
    $('pixels-link').hidden = true;
    $('visitor').hidden = false;
    document.body.classList.remove('member', 'admin');
    $('invitations').hidden = true;
    history.replaceState(null, '', location.pathname + location.search + '#login');
    loginPage();
  }

  // --- Pages ------------------------------------------------------------------------------------

  function route() {
    const hash = decodeURIComponent(location.hash.slice(1));
    let link;
    if ((link = /^verify=([A-Za-z0-9_-]{16,100})$/.exec(hash))) {
      confirmEmail(link[1]);
      return;
    }
    if ((link = /^reset=([A-Za-z0-9_-]{16,100})$/.exec(hash))) {
      resetPage(link[1]);
      return;
    }
    // Playing and joining start only from a click on this page: a link from
    // elsewhere opens the game's page or the friends page instead.
    const asked = store.get('px.intent') === location.hash;
    store.del('px.intent');
    let m;
    if (hash === 'login') {
      if (user) homePage();
      else loginPage();
    } else if (hash === 'home' || hash === '') {
      if (user) homePage();
      else catalog();
    } else if ((m = /^search=(games|people|catalog|communities|groups)\/(.{1,100})$/s.exec(hash))) {
      searchPage(m[1], m[2]);
    } else if (hash === 'messages') {
      user ? messagesPage('') : needLogin('#messages');
    } else if ((m = /^messages=([A-Za-z0-9_]{1,32})$/.exec(hash))) {
      user ? messagesPage(m[1]) : needLogin(location.hash);
    } else if (hash === 'inventory') {
      user ? inventoryPage() : needLogin('#inventory');
    } else if (hash === 'creations') {
      user ? creationsPage() : needLogin('#creations');
    } else if (hash === 'plus') {
      user ? plusPage() : needLogin('#plus');
    } else if (hash === 'charts') {
      chartsPage('');
    } else if ((m = /^chart=([a-z]{1,20})$/.exec(hash))) {
      chartsPage(m[1]);
    } else if ((m = /^play=(\d{1,18})$/.exec(hash))) {
      if (!user) needLogin(`#game=${m[1]}`);
      else if (asked && platform.webPlayer) play(m[1]);
      else details(m[1]);
    } else if ((m = /^server=(\d{1,18})\/(\d{1,4})$/.exec(hash))) {
      if (!user) needLogin(`#game=${m[1]}`);
      else if (asked && platform.webPlayer) playServer(m[1], m[2]);
      else details(m[1]);
    } else if ((m = /^join=([A-Za-z0-9_]{1,32})$/.exec(hash))) {
      if (!user) needLogin('#friends');
      else if (asked && platform.webPlayer) joinFriend(m[1]);
      else friendsPage();
    } else if ((m = /^game=(\d{1,18})$/.exec(hash))) details(m[1]);
    else if ((m = /^user=([A-Za-z0-9_]{1,32})$/.exec(hash))) personPage(m[1]);
    else if ((m = /^community=(\d{1,18})$/.exec(hash))) communityPage(m[1]);
    else if ((m = /^post=(\d{1,18})\/(\d{1,18})$/.exec(hash))) communityPage(m[1], m[2]);
    else if (hash === 'notifications') user ? notificationsPage() : needLogin('#notifications');
    else if (hash === 'communities') communitiesPage();
    else if ((m = /^group=(\d{1,18})$/.exec(hash))) groupPage(m[1]);
    else if (hash === 'groups') groupsPage();
    else if (hash === 'items') itemsPage();
    else if ((m = /^item=([a-z0-9_]{1,64})$/.exec(hash))) itemsPage(m[1]);
    else if (hash === 'avatar') user ? avatarPage() : needLogin('#avatar');
    else if (hash === 'pixels') user ? pixelsPage() : needLogin('#pixels');
    else if (hash === 'friends') user ? friendsPage() : needLogin('#friends');
    else if (hash === 'you') user ? youPage() : needLogin('#you');
    else if (hash === 'moderation') isAdmin() ? moderationPage() : (user ? catalog() : needLogin('#moderation'));
    else catalog();
  }

  // Goes to a page from a click on this page. While the player runs, other
  // pages need a fresh page (the player cannot be unloaded).
  function go(hash) {
    store.set('px.intent', hash);
    if (started) {
      history.replaceState(null, '', location.pathname + location.search + hash);
      location.reload();
    } else if (location.hash === hash) {
      route();
    } else {
      location.hash = hash;
    }
  }

  // Who a game is "by": its group (ADR 0078), else its owner.
  const byName = (g) => (g.group && g.group.name ? g.group.name : g.owner.username);

  // A game as a card (the catalog, people's pages).
  function gameCard(g) {
    const open = el('a', { href: `#game=${g.id}`, className: 'open' },
      pictureBox(g, 'picture'),
      el('span', { className: 'title' }, g.title));
    const playing = g.playing ? `, ${g.playing} playing now` : '';
    const meta = el('span', { className: 'meta' }, `by ${byName(g)} · ${plural(g.plays, 'play', 'plays')}${playing}`,
      g.likes ? el('span', { className: 'likes' + (g.liked ? ' liked' : '') }, ` · \u2665 ${g.likes}`) : null);
    if (forSale(g)) meta.append(' · ', priceTag(g.price));
    const playButton = el('button', { type: 'button', className: forSale(g) ? 'buy' : 'needs-player', dataset: { game: String(g.id) } },
      forSale(g) ? 'Buy' : 'Play');
    playButton.addEventListener('click', () => go(forSale(g) ? `#game=${g.id}` : `#play=${g.id}`));
    return el('li', null, open, meta, playButton);
  }

  // A paid game the viewer does not have yet (docs/store.md).
  const forSale = (g) => g.price > 0 && !g.owned;

  function priceTag(price) {
    return el('span', { className: 'price-tag' }, el('span', { className: 'pixel-icon', ariaHidden: 'true' }),
      Number(price).toLocaleString('en'));
  }

  async function catalog() {
    show('catalog');
    message('');
    document.title = platform.name || 'Project Pixel';
    $('welcome').hidden = !!user;
    const search = $('search').value.trim();
    for (const chip of document.querySelectorAll('#types .chip')) chip.setAttribute('aria-pressed', String(chip.dataset.type === gameType));
    try {
      const q = new URLSearchParams({ sort: $('sort').value, limit: '100' });
      if (search) q.set('search', search);
      if (gameType) q.set('type', gameType);
      const { games } = await api('GET', '/api/v1/games?' + q.toString());
      const list = $('games');
      list.replaceChildren();
      for (const g of games) {
        if (g.latestVersion) list.append(gameCard(g));
      }
      $('no-games').hidden = list.children.length > 0;
    } catch (e) {
      message(e.message);
    }
  }

  // --- Home and charts (docs/website.md#home-and-charts) -------------------------------------

  // A game as a small tile in a row: picture, title and one line about it.
  function gameTile(g, line, { rank, play } = {}) {
    const open = el('a', { href: `#game=${g.id}`, className: 'open' },
      pictureBox(g, 'picture'),
      rank ? el('span', { className: 'rank', ariaLabel: `Number ${rank}` }, String(rank)) : null,
      el('span', { className: 'title' }, g.title),
      el('span', { className: 'meta' }, line));
    const item = el('li', { className: 'game-tile', dataset: { game: String(g.id) } }, open);
    if (play) {
      const b = el('button', { type: 'button', className: (forSale(g) ? '' : 'needs-player ') + 'secondary small' },
        forSale(g) ? `Buy · ${Number(g.price).toLocaleString('en')}` : 'Play');
      b.addEventListener('click', () => go(forSale(g) ? `#game=${g.id}` : `#play=${g.id}`));
      item.append(b);
    }
    return item;
  }

  function gameLine(g) {
    const bits = [];
    if (g.playing) bits.push(`${g.playing} playing`);
    bits.push(plural(g.plays, 'play', 'plays'));
    if (g.likes) bits.push(`\u2665 ${g.likes}`);
    return bits.join(' \u00b7 ');
  }

  // A friend (or anyone) with their avatar: on home and people's pages.
  function personTile(f) {
    const state = f.presence ? f.presence.state : '';
    const link = el('a', { href: `#user=${name(f.username)}`, className: 'open' },
      el('span', { className: 'figure-box' + (state ? ' ' + state : '') }),
      el('span', { className: 'name' }, f.username),
      f.presence ? el('span', { className: 'presence ' + state }, presenceText(f.presence)) : null);
    figure(f.look || '', { scale: 2 }).then((c) => link.firstChild.replaceChildren(c)).catch(() => {});
    const item = el('li', { className: 'person-tile', dataset: { user: f.username } }, link);
    if (f.presence && f.presence.joinable && platform.webPlayer) {
      item.append(button('Join', () => go(`#join=${name(f.username)}`), 'small'));
    }
    return item;
  }

  async function homePage() {
    if (!user) {
      catalog();
      return;
    }
    show('home');
    message('');
    document.title = platform.name || 'Project Pixel';
    $('home-hello').textContent = `Hey, ${user.username}!`;
    try {
      const home = await api('GET', '/api/v1/home');
      if (shown !== 'home') return;
      figure(home.user.look, { scale: 3 }).then((c) => $('home-figure').replaceChildren(c)).catch(() => {});
      $('home-hello').replaceChildren(`Hey, ${user.username}!`, plusBadge(home.user.plus));
      $('home-status').textContent = home.user.status || '';
      $('home-status').hidden = !home.user.status;
      setBalance(home.pixels.balance);
      $('home-daily').hidden = !home.pixels.canClaimDaily;
      $('home-daily').textContent = `Claim your daily ${home.pixels.daily} Pixels`;
      const online = home.friends.filter((f) => f.presence.state !== 'offline').length;
      $('home-friend-count').textContent = home.friends.length
        ? `${home.friends.length}${online ? ` \u00b7 ${online} online` : ''}` : '';
      $('home-requests').textContent = String(home.friendRequests);
      $('home-requests').hidden = !home.friendRequests;
      $('home-friends').replaceChildren(...home.friends.map(personTile));
      $('home-no-friends').hidden = home.friends.length > 0;
      const shouts = home.shouts || [];
      $('home-shouts-box').hidden = shouts.length === 0;
      $('home-shouts').replaceChildren(...shouts.map((s) => el('li', { className: 'shout' },
        el('a', { href: `#group=${s.group.id}`, className: 'shout-group' }, avatar(s.group.emblem), el('strong', null, s.group.name)),
        el('p', { className: 'shout-text' }, ...richText(s.text, [])),
        el('p', { className: 'meta' }, '\u2014 ', personLink(s.by.username), ` \u00b7 ${when(s.at)}`))));
      $('home-continue').replaceChildren(...home.continue.map((g) => gameTile(g, `Played ${when(g.lastPlayed)}`, { play: true })));
      $('home-no-continue').hidden = home.continue.length > 0;
      $('home-recommended').replaceChildren(...home.recommended.map((g) => gameTile(g, g.reason)));
      $('home-no-recommended').hidden = home.recommended.length > 0;
    } catch (e) {
      message(e.message);
    }
  }

  async function claimFromHome() {
    await act(async () => {
      const data = await api('POST', '/api/v1/me/pixels/daily');
      setBalance(data.balance);
      $('home-daily').hidden = true;
      notice(`+${data.daily} Pixels! You have ${data.balance} now. Spend them in the Catalog.`);
    });
  }

  const CHART_UNITS = {
    trending: (v) => `${plural(v, 'play', 'plays')} this week`,
    playing: (v) => `${v} playing now`,
    played: (v) => plural(v, 'play', 'plays'),
    liked: (v) => `\u2665 ${v}`,
    new: (v) => `New ${when(v)}`,
  };
  let chartType = '';

  async function chartsPage(only) {
    show('charts');
    message('');
    document.title = 'Charts';
    for (const chip of document.querySelectorAll('#chart-types .chip')) chip.setAttribute('aria-pressed', String(chip.dataset.type === chartType));
    $('charts-back').hidden = !only;
    $('chart-list').hidden = !!only;
    $('chart-ranks').hidden = !only;
    $('no-chart').hidden = true;
    try {
      const q = new URLSearchParams({ limit: only ? '50' : '12' });
      if (only) q.set('chart', only);
      if (chartType) q.set('type', chartType);
      const { charts } = await api('GET', '/api/v1/charts?' + q.toString());
      if (shown !== 'charts') return;
      const unit = (c, g) => (CHART_UNITS[c.id] || String)(g.value);
      if (only) {
        const c = charts[0];
        $('charts-title').textContent = c.title;
        document.title = c.title;
        $('chart-ranks').replaceChildren(...c.games.map((g) => el('li', { dataset: { game: String(g.id) } },
          el('span', { className: 'rank' }, String(g.rank)),
          el('a', { href: `#game=${g.id}`, className: 'open' }, pictureBox(g, 'picture small'),
            el('span', { className: 'stack grow' }, el('span', { className: 'title' }, g.title),
              el('span', { className: 'meta' }, `by ${byName(g)} \u00b7 ${unit(c, g)}`))))));
        $('no-chart').hidden = c.games.length > 0;
        return;
      }
      $('charts-title').textContent = 'Charts';
      const box = $('chart-list');
      box.replaceChildren();
      for (const c of charts) {
        box.append(el('div', { className: 'row-head' },
          el('div', { className: 'stack' }, el('h2', null, c.title), el('span', { className: 'meta' }, c.about)),
          c.games.length ? el('a', { href: `#chart=${c.id}` }, 'See all') : null));
        if (!c.games.length) {
          box.append(el('p', { className: 'empty' }, c.id === 'playing' ? 'Nobody is playing right now.' : 'Nothing here yet.'));
          continue;
        }
        box.append(el('ul', { className: 'game-row', dataset: { chart: c.id } },
          ...c.games.map((g) => gameTile(g, unit(c, g), { rank: g.rank }))));
      }
    } catch (e) {
      message(e.message);
    }
  }

  let shownGame = null;
  async function details(id) {
    show('details');
    message('');
    $('details-title').textContent = '';
    $('details-edit').hidden = true;
    $('boards').replaceChildren();
    try {
      const [{ game }, { leaderboards }] = await Promise.all([
        api('GET', `/api/v1/games/${id}`),
        api('GET', `/api/v1/games/${id}/leaderboards?limit=10`),
      ]);
      shownGame = game;
      document.title = game.title;
      $('details-picture').replaceWith(Object.assign(pictureBox(game, 'picture'), { id: 'details-picture' }));
      $('details-title').textContent = game.title;
      // A group's game is "by" the group (its page lists the group's games).
      const byGroup = game.group && game.group.name;
      $('details-owner').textContent = byGroup ? game.group.name : game.owner.username;
      $('details-owner').href = byGroup ? `#group=${game.group.id}` : `#user=${name(game.owner.username)}`;
      $('details-description').textContent = game.description || '';
      $('details-stats').textContent = `${plural(game.playing, 'player', 'players')} now · ` +
        `${plural(game.plays, 'play', 'plays')} · version ${game.latestVersion}` + (game.gameType ? ` · ${typeName(game.gameType)}` : '');
      $('details-hidden').hidden = !game.hidden;
      $('details-hidden').textContent = game.hidden
        ? 'A moderator has hidden this game' + (game.moderationNote ? `: ${game.moderationNote}` : '') + '. Only you and moderators see it.' : '';
      $('details-hidden').append(...(game.hidden && isAdmin() ? [' ', button('Show again', () => act(async () => {
        await api('POST', `/api/v1/admin/games/${game.id}/hide`, { hidden: false, note: '' });
        await details(game.id);
        notice('Everyone sees the game again.');
      }), 'secondary')] : []));
      const mineGame = user && user.id === game.owner.id;
      $('details-play').hidden = !game.latestVersion || forSale(game);
      $('details-play').onclick = () => go(`#play=${game.id}`);
      $('details-buy').hidden = !game.latestVersion || !forSale(game);
      $('details-buy').replaceChildren('Buy for ', priceTag(game.price));
      $('details-buy').onclick = () => buyGame();
      $('details-owned').hidden = !(game.price > 0 && game.owned && user);
      $('details-owned').textContent = mineGame ? `Your game sells for ${game.price} Pixels.` : 'You own this game.';
      if (game.price > 0) $('details-stats').append(` · ${game.price} Pixels`);
      drawProducts(game);
      drawLike(game);
      const mine = user && user.id === game.owner.id;
      $('details-edit-open').hidden = !(mine || game.canEdit || isAdmin());
      $('details-report').hidden = !user || mine || !!game.canEdit;
      const here = $('details-friends');
      here.replaceChildren();
      for (const f of social.friends) {
        if (f.presence.state !== 'playing' || f.presence.gameId !== game.id) continue;
        here.append(el('li', null, avatar(f.avatar), el('span', { className: 'playing-text' }, `${f.username} is playing`),
          f.presence.joinable ? button('Join', () => go(`#join=${name(f.username)}`), 'secondary needs-player') : null));
      }
      boards = leaderboards;
      drawBoards();
      drawServers(game);
      const { communities } = await api('GET', `/api/v1/games/${game.id}/communities`);
      $('details-communities').replaceChildren(...communities.map((c) => communityItem(c)));
      $('details-no-communities').hidden = communities.length > 0;
    } catch (e) {
      message(e.message);
    }
  }

  const typeName = (t) => ({ platformer: 'Platformer', topdown: 'Top-down' }[t] || t);

  // The game's server list (docs/platform.md#server-list): pick the one your
  // friends are on, or one with room.
  async function drawServers(game) {
    const box = $('details-servers-box');
    box.hidden = !user || !game.latestVersion || forSale(game);
    if (box.hidden) return;
    $('details-servers-refresh').onclick = () => act(() => drawServers(game));
    let servers = [];
    try {
      ({ servers } = await api('GET', `/api/v1/games/${game.id}/servers`));
    } catch (e) {
      console.log('Servers: ' + e.message);
    }
    if (!shownGame || shownGame.id !== game.id) return;
    $('details-no-servers').hidden = servers.length > 0;
    $('details-servers').replaceChildren(...servers.map((s) => {
      const label = s.you ? 'You are here' : s.full ? 'Full' : 'Join';
      const b = button(label, () => go(`#server=${game.id}/${s.number}`), 'secondary needs-player');
      b.disabled = s.you || s.full;
      return el('li', null,
        el('span', { className: 'server-name' }, `Server ${s.number}`),
        el('span', { className: 'grow stack' },
          el('span', { className: 'meta' }, `${s.players}/${s.maxPlayers} players`),
          s.friends.length ? el('span', { className: 'playing-text' }, s.friends.map((f) => f.username).join(', ')) : null),
        b);
    }));
  }

  function drawLike(game) {
    const b = $('details-like');
    b.setAttribute('aria-pressed', String(!!game.liked));
    b.classList.toggle('liked', !!game.liked);
    b.title = game.liked ? 'You like this game' : 'Like this game';
    $('details-likes').textContent = String(game.likes || 0);
  }

  async function toggleLike() {
    if (!shownGame) return;
    if (!user) {
      needLogin(`#game=${shownGame.id}`);
      return;
    }
    await act(async () => {
      const data = await api(shownGame.liked ? 'DELETE' : 'PUT', `/api/v1/games/${shownGame.id}/like`);
      shownGame.liked = data.liked;
      shownGame.likes = data.likes;
      drawLike(shownGame);
    });
  }

  // The Store on a game's page: passes bought here, other things in the game.
  function drawProducts(game) {
    const products = game.products || [];
    $('details-store').hidden = products.length === 0;
    $('details-products').replaceChildren(...products.map((p) => {
      const pass = p.kind === 'pass';
      let action;
      if (pass && p.owned) action = el('span', { className: 'price owned' }, 'Owned');
      else if (!pass) action = el('span', { className: 'meta' }, 'Buy it in the game');
      else action = button('Buy', () => buyPass(p), 'secondary');
      return el('li', { className: 'product', dataset: { product: p.id } },
        el('span', { className: 'kind' }, pass ? 'Pass' : 'In the game'),
        el('strong', null, p.name),
        p.description ? el('p', { className: 'meta' }, p.description) : null,
        priceTag(p.price), action);
    }));
  }

  async function buyGame() {
    const game = shownGame;
    if (!game) return;
    if (!user) {
      needLogin(`#game=${game.id}`);
      return;
    }
    let wallet = null;
    await act(async () => { wallet = await refreshBalance(); });
    if (!wallet) return;
    if (wallet.balance < game.price) {
      message(`${game.title} costs ${game.price} Pixels; you have ${wallet.balance}. Get more on the Pixels page.`);
      return;
    }
    const { ok } = await ask(`Buy ${game.title} for ${game.price} Pixels?`,
      `You keep it and can play it any time. You will have ${wallet.balance - game.price} Pixels left.`, 'Buy', false, true);
    if (!ok) return;
    await act(async () => {
      const data = await api('POST', `/api/v1/games/${game.id}/buy`);
      setBalance(data.balance);
      await details(game.id);
      notice(`${game.title} is yours. Have fun!`);
    });
  }

  async function buyPass(p) {
    const game = shownGame;
    if (!game) return;
    if (!user) {
      needLogin(`#game=${game.id}`);
      return;
    }
    if (forSale(game)) {
      message(`Buy ${game.title} first; then its passes.`);
      return;
    }
    let wallet = null;
    await act(async () => { wallet = await refreshBalance(); });
    if (!wallet) return;
    if (wallet.balance < p.price) {
      message(`${p.name} costs ${p.price} Pixels; you have ${wallet.balance}. Get more on the Pixels page.`);
      return;
    }
    const { ok } = await ask(`Buy ${p.name} for ${p.price} Pixels?`,
      `A pass for ${game.title}: you keep it. You will have ${wallet.balance - p.price} Pixels left.`, 'Buy', false, true);
    if (!ok) return;
    await act(async () => {
      const data = await api('POST', `/api/v1/games/${game.id}/products/${p.id}/buy`);
      setBalance(data.balance);
      await details(game.id);
      notice(`${p.name} is yours.`);
    });
  }

  async function editGame() {
    const g = shownGame;
    $('edit-title').value = g.title;
    $('edit-price').value = String(g.price || 0);
    $('edit-share').textContent = String(platform.creatorShare ?? 70);
    $('edit-earner').textContent = user && user.id === g.owner.id ? 'you get' : `${g.owner.username} (the owner) gets`;
    $('edit-description').value = g.description || '';
    // Moving the game into a group, or out of one: only its owner (ADR 0078).
    const select = $('edit-group');
    const owner = user && (user.id === g.owner.id || isAdmin());
    $('edit-group-label').hidden = !owner;
    select.replaceChildren(el('option', { value: '0' }, 'None: it is the owner\'s own'));
    if (g.group) select.append(el('option', { value: String(g.group.id) }, g.group.name || `Group ${g.group.id}`));
    select.value = String(g.group ? g.group.id : 0);
    $('details-edit').hidden = false;
    $('edit-title').focus();
    if (!owner) return;
    try {
      const { groups } = await api('GET', `/api/v1/users/${name(user.username)}/groups`);
      for (const x of groups) {
        if (x.mayMakeGames && !(g.group && g.group.id === x.id)) select.append(el('option', { value: String(x.id) }, x.name));
      }
      select.value = String(g.group ? g.group.id : 0);
    } catch (e) {
      // The list stays as it is: the game can still be edited.
    }
  }

  async function saveGame() {
    await act(async () => {
      const changes = { title: $('edit-title').value.trim(), description: $('edit-description').value,
        price: Math.max(0, Math.floor(Number($('edit-price').value) || 0)) };
      const group = Number($('edit-group').value) || 0;
      const moved = !$('edit-group-label').hidden && group !== (shownGame.group ? shownGame.group.id : 0);
      if (moved) changes.group = group;
      const { game } = await api('PATCH', `/api/v1/games/${shownGame.id}`, changes);
      $('details-edit').hidden = true;
      if (moved) {
        await details(game.id);
        notice(game.group ? `Saved. ${game.title} is now a game of ${game.group.name}.` : `Saved. ${game.title} is no longer a group's game.`);
        return;
      }
      if (game.price !== shownGame.price) {
        await details(game.id);
        notice(game.price ? `Saved. ${game.title} sells for ${game.price} Pixels.` : `Saved. ${game.title} is free.`);
        return;
      }
      $('details-title').textContent = game.title;
      $('details-description').textContent = game.description || '';
      shownGame = Object.assign(shownGame, { title: game.title, description: game.description });
      notice('Saved.');
    });
  }

  function drawBoards() {
    const scope = document.querySelector('input[name=board-scope]:checked').value;
    const box = $('boards');
    box.replaceChildren();
    $('no-boards').hidden = boards.length > 0;
    for (const b of boards) {
      const rows = scope === 'friends' ? b.friends : b.top;
      const table = el('table', null, el('caption', null, b.title + (b.order === 'lowest' ? ' (lowest wins)' : '')));
      const body = el('tbody');
      const row = (e) => {
        const tr = el('tr', { className: user && e.username === user.username ? 'mine' : '' },
          el('td', { className: 'rank' }, String(e.rank)),
          el('td', null, avatar(e.avatar), ' ', e.username),
          el('td', { className: 'score' }, scoreText(e.value, b.format)));
        body.append(tr);
      };
      for (const e of rows) row(e);
      if (scope === 'top' && b.you && !rows.some((e) => e.username === b.you.username)) row(b.you);
      if (!body.children.length) {
        body.append(el('tr', null, el('td', { colSpan: 3, className: 'meta' },
          scope === 'friends' ? 'None of your friends has a score yet.' : 'No scores yet: be the first!')));
      }
      table.append(body);
      box.append(table);
    }
  }

  // --- Friends -----------------------------------------------------------------------------------

  async function refreshSocial() {
    if (!user) return;
    if (isAdmin()) reportCounts().catch(() => {});
    refreshBalance().catch(() => {});
    ({ social } = await api('GET', '/api/v1/me/social'));
    const order = { playing: 0, online: 1, offline: 2 };
    social.friends.sort((a, b) => order[a.presence.state] - order[b.presence.state]);
    const alerts = social.incoming.length + social.invitations.length;
    $('friends-badge').textContent = String(alerts);
    $('friends-badge').hidden = alerts === 0;
    const unread = social.unreadMessages || 0;
    $('messages-badge').textContent = String(unread);
    $('messages-badge').hidden = unread === 0;
    drawNotificationsBadge();
    if (shown === 'messages-page' && unread) refreshMessages().catch(() => {});
    drawMenuBadge();
    drawInvitations();
    if (!$('friends').hidden) drawFriends();
    if (joined) drawInvitePanel();
  }

  function drawInvitations() {
    const list = $('invitations');
    list.replaceChildren();
    for (const inv of social.invitations) {
      list.append(el('li', null, avatar(inv.fromAvatar),
        el('span', { className: 'grow' }, `${inv.from} invites you to play ${inv.gameTitle}`),
        button('Join', () => go(`#join=${name(inv.from)}`)),
        button('Not now', () => act(async () => {
          await api('DELETE', `/api/v1/invitations/${inv.id}`);
          await refreshSocial();
        }), 'secondary')));
    }
    const page = $('home').hidden && $('catalog').hidden && $('friends').hidden;
    list.hidden = page || social.invitations.length === 0;
  }

  function personMenu(username, isFriend) {
    const menu = el('details', { className: 'menu' }, el('summary', { ariaLabel: 'More' }, '…'));
    const items = el('div', { className: 'menu-items' });
    if (isFriend) {
      items.append(button('Remove from friends', () => act(async () => {
        await api('DELETE', `/api/v1/friends/${name(username)}`);
        notice(`${username} is no longer your friend.`);
        await refreshSocial();
      }), 'quiet'));
    }
    items.append(button('Block', () => act(async () => {
      await api('POST', '/api/v1/blocks', { username });
      notice(`You blocked ${username}: you will not meet in games. Unblock them on your page.`);
      await refreshSocial();
    }), 'quiet'));
    items.append(button('Report…', () => openReport(`Report ${username}`, `/api/v1/users/${name(username)}/reports`,
      'What did they do? A moderator reads every report.'), 'quiet'));
    menu.append(items);
    return menu;
  }

  function drawFriends() {
    const incoming = $('incoming');
    incoming.replaceChildren();
    for (const r of social.incoming) {
      incoming.append(el('li', null, avatar(r.avatar), el('span', { className: 'grow' }, r.username),
        button('Accept', () => act(async () => {
          await api('POST', `/api/v1/friends/requests/${name(r.username)}/accept`);
          notice(`You and ${r.username} are friends now.`);
          await refreshSocial();
        })),
        button('Decline', () => act(async () => {
          await api('DELETE', `/api/v1/friends/requests/${name(r.username)}`);
          await refreshSocial();
        }), 'secondary'),
        personMenu(r.username, false)));
    }
    $('incoming-box').hidden = social.incoming.length === 0;

    const list = $('friend-list');
    list.replaceChildren();
    for (const f of social.friends) {
      const state = el('span', { className: 'presence ' + f.presence.state }, presenceText(f.presence));
      let action = null;
      if (f.presence.joinable && platform.webPlayer) action = button('Join', () => go(`#join=${name(f.username)}`));
      else if (f.presence.state === 'playing' && f.presence.gameId) {
        // (Without a browser player: the game's page says to use the app.)
        action = button('See the game', () => go(`#game=${f.presence.gameId}`), 'secondary');
      }
      list.append(el('li', null, avatar(f.avatar, true),
        el('span', { className: 'grow stack' }, personLink(f.username), state), action,
        el('a', { href: `#messages=${name(f.username)}`, className: 'button secondary small' }, 'Message'),
        personMenu(f.username, true)));
    }
    $('friends-heading').textContent = social.friends.length ? `Friends (${social.friends.length})` : 'Friends';
    $('no-friends').hidden = social.friends.length > 0;

    const outgoing = $('outgoing');
    outgoing.replaceChildren();
    for (const r of social.outgoing) {
      outgoing.append(el('li', null, avatar(r.avatar), el('span', { className: 'grow' }, r.username),
        button('Take back', () => act(async () => {
          await api('DELETE', `/api/v1/friends/requests/${name(r.username)}`);
          await refreshSocial();
        }), 'secondary')));
    }
    $('outgoing-box').hidden = social.outgoing.length === 0;
  }

  async function friendsPage() {
    show('friends');
    message('');
    drawFriends();
    await act(refreshSocial);
  }

  async function addFriend(username) {
    username = username.trim();
    if (!username) return;
    await act(async () => {
      const { status } = await api('POST', '/api/v1/friends/requests', { username });
      $('add-name').value = '';
      notice(status === 'friends' ? `You and ${username} are friends now.` : `Friend request sent to ${username}.`);
      await refreshSocial();
    });
  }

  async function suggest() {
    const prefix = $('add-name').value.trim();
    const list = $('suggestions');
    if (prefix.length < 2) {
      list.replaceChildren();
      return;
    }
    try {
      const { users } = await api('GET', '/api/v1/users?search=' + encodeURIComponent(prefix));
      list.replaceChildren(...users.filter((u) => u.username !== user.username)
        .map((u) => el('option', { value: u.username })));
    } catch { /* suggestions are optional */ }
  }

  // --- People's pages ---------------------------------------------------------------------------

  async function personPage(username) {
    show('person');
    message('');
    $('person-name-text').textContent = username;
    $('person-figure').replaceChildren();
    $('person-actions').replaceChildren();
    try {
      const [{ profile: p }, { communities }, theirGroups] = await Promise.all([
        api('GET', `/api/v1/users/${name(username)}`),
        api('GET', `/api/v1/users/${name(username)}/communities`),
        api('GET', `/api/v1/users/${name(username)}/groups`),
      ]);
      document.title = p.user.username;
      $('person-avatar').className = `avatar av${p.avatar}`;
      $('person-name-text').replaceChildren(p.user.username, plusBadge(p.plus));
      $('person-banner').className = `banner b${p.banner || 0}`;
      figure(p.look || '', { scale: 4 }).then((f) => $('person-figure').replaceChildren(f)).catch(() => {});
      $('person-status').textContent = p.status || '';
      $('person-status').hidden = !p.status;
      const role = p.user.role === 'admin' ? ' \u00b7 administrator' : '';
      const presence = p.presence ? ` \u00b7 ${presenceText(p.presence)}` : '';
      $('person-meta').textContent = `Joined ${day(p.user.created)}${role}${presence}`;
      const st = p.stats || {};
      $('person-stats').replaceChildren(...[
        [st.friends, 'friend', 'friends'], [st.games, 'game', 'games'], [st.plays, 'play of their games', 'plays of their games'],
        [st.likes, 'like', 'likes'], [st.communities, 'community', 'communities'],
        ...(st.groups === undefined ? [] : [[st.groups, 'group', 'groups']]),
      ].map(([n, one, many]) => el('li', null, el('strong', null, Number(n || 0).toLocaleString('en')), ' ', (n === 1 ? one : many))));
      $('person-bio').textContent = p.bio || '';
      $('person-bio').hidden = !p.bio;
      drawPersonActions(p);
      const favorites = p.favorites || [];
      $('person-favorites-box').hidden = favorites.length === 0;
      $('person-favorites').replaceChildren(...favorites.map((g) => gameTile(g, gameLine(g))));
      const games = $('person-games');
      games.replaceChildren(...(p.games || []).filter((g) => g.latestVersion).map(gameCard));
      $('person-no-games').hidden = games.children.length > 0;
      $('person-liked-box').hidden = !p.liked;
      $('person-liked').replaceChildren(...(p.liked || []).map((g) => gameTile(g, gameLine(g))));
      $('person-no-liked').hidden = !p.liked || p.liked.length > 0;
      $('person-friends-box').hidden = !p.friendList;
      $('person-friends-heading').textContent = st.friends ? `Friends (${st.friends})` : 'Friends';
      $('person-friends').replaceChildren(...(p.friendList || []).map(personTile));
      $('person-no-friends').hidden = !p.friendList || p.friendList.length > 0;
      const list = $('person-communities');
      list.replaceChildren(...communities.map((c) => communityItem(c, c.theirRole)));
      $('person-no-communities').hidden = communities.length > 0;
      drawPersonGroups(p, theirGroups);
    } catch (e) {
      message(e.message);
    }
  }

  // Their main group under their name (with their role), and the groups they show.
  function drawPersonGroups(p, { groups, onlyMain }) {
    const main = p.mainGroup;
    const chip = $('person-main-group');
    chip.hidden = !main;
    if (main) {
      chip.href = `#group=${main.id}`;
      chip.replaceChildren(avatar(main.emblem), el('span', null, el('strong', null, main.name), ` \u00b7 ${main.role.name}`));
    }
    $('person-groups').replaceChildren(...groups.map((g) => groupItem(g, g.theirRole)));
    $('person-no-groups').hidden = groups.length > 0 || !!onlyMain;
    $('person-only-main').hidden = !onlyMain;
    $('person-only-main').textContent = groups.length ? 'They show only their main group.' : 'They do not show their groups.';
  }

  function drawPersonActions(p) {
    const box = $('person-actions');
    box.replaceChildren();
    if (!user) return;
    const them = p.user.username;
    const again = () => personPage(them);
    switch (p.relation) {
      case 'self':
        box.append(el('a', { href: '#you', className: 'button secondary' }, 'Edit your page'));
        return;
      case 'friend':
        box.append(el('span', { className: 'tag good' }, 'Friends'));
        if (p.canMessage) box.append(el('a', { href: `#messages=${name(them)}`, className: 'button secondary' }, 'Message'));
        if (p.presence && p.presence.joinable && platform.webPlayer) box.append(button('Join', () => go(`#join=${name(them)}`)));
        break;
      case 'requested':
        box.append(el('span', { className: 'tag' }, 'Friend request sent'));
        break;
      case 'incoming':
        box.append(button('Accept friend request', () => act(async () => {
          await api('POST', `/api/v1/friends/requests/${name(them)}/accept`);
          notice(`You and ${them} are friends now.`);
          await refreshSocial();
          await again();
        })));
        break;
      case 'blocked':
        box.append(button('Unblock', () => act(async () => {
          await api('DELETE', `/api/v1/blocks/${name(them)}`);
          notice(`${them} is no longer blocked.`);
          await again();
        }), 'secondary'));
        return;
      default:
        box.append(button('Add friend', () => act(async () => {
          const { status } = await api('POST', '/api/v1/friends/requests', { username: them });
          notice(status === 'friends' ? `You and ${them} are friends now.` : `Friend request sent to ${them}.`);
          await refreshSocial();
          await again();
        })));
    }
    box.append(personMenu(them, p.relation === 'friend'));
  }

  // --- Communities ------------------------------------------------------------------------------

  let shownCommunity = null;
  let communityTimer = 0;
  let oldestPost = 0;
  const roleText = { owner: 'Owner', moderator: 'Moderator', member: 'Member' };

  function emblemPicker(box, chosen, onPick) {
    box.replaceChildren();
    for (let i = 0; i < 16; ++i) {
      const b = el('button', { type: 'button', className: 'pick' + (i === chosen ? ' chosen' : ''), ariaLabel: `Picture ${i + 1}` },
        avatar(i, true));
      b.setAttribute('aria-pressed', String(i === chosen));
      b.addEventListener('click', () => {
        onPick(i);
        emblemPicker(box, i, onPick);
      });
      box.append(b);
    }
  }

  function communityItem(c, role) {
    const about = (c.description || '').split('\n')[0];
    return el('li', null, avatar(c.emblem, true),
      el('span', { className: 'grow stack' },
        el('a', { href: `#community=${c.id}`, className: 'title' }, c.name),
        el('span', { className: 'meta' }, `${plural(c.members, 'member', 'members')} · started by ${c.owner.username}`),
        about ? el('span', { className: 'meta about' }, about) : null),
      role && role !== 'member' ? el('span', { className: 'tag' }, roleText[role] || role) : null,
      c.role && !role ? el('span', { className: 'tag good' }, 'Joined') : null,
      !c.role && c.joinMode === 'approval' ? el('span', { className: 'tag' }, 'Ask to join') : null,
      !c.role && c.joinMode === 'closed' ? el('span', { className: 'tag' }, 'Closed') : null);
  }

  async function communitiesPage() {
    show('communities-page');
    message('');
    document.title = 'Communities';
    try {
      const q = new URLSearchParams({ sort: $('community-sort').value, limit: '100' });
      const search = $('community-search').value.trim();
      if (search) q.set('search', search);
      const { communities } = await api('GET', '/api/v1/communities?' + q.toString());
      $('community-list').replaceChildren(...communities.map((c) => communityItem(c)));
      $('no-communities').hidden = communities.length > 0;
    } catch (e) {
      message(e.message);
    }
  }

  let newEmblem = 0;
  function openCommunityForm() {
    if (!user) {
      needLogin('#communities');
      return;
    }
    newEmblem = Math.floor(Math.random() * 16);
    emblemPicker($('community-emblems'), newEmblem, (i) => { newEmblem = i; });
    $('community-form').hidden = false;
    $('community-name').focus();
  }

  async function createCommunity() {
    await act(async () => {
      const mode = document.querySelector('input[name=new-join-mode]:checked');
      const { community } = await api('POST', '/api/v1/communities', {
        name: $('community-name').value.trim(), description: $('community-description').value, emblem: newEmblem,
        joinMode: mode ? mode.value : 'open',
      });
      $('community-form').hidden = true;
      $('community-name').value = '';
      $('community-description').value = '';
      location.hash = `#community=${community.id}`;
    });
  }

  // A community's page; with `threadId`, one post and all its replies instead of the tabs.
  async function communityPage(id, threadId) {
    show('community');
    message('');
    clearTimeout(communityTimer);
    $('community-edit').hidden = true;
    $('community-title').textContent = '';
    threadShown = threadId ? Number(threadId) : 0;
    $('post-thread-panel').hidden = !threadShown;
    $('community-tabs').hidden = !!threadShown;
    if (threadShown) {
      for (const panel of ['posts-panel', 'members-panel', 'requests-panel']) $(panel).hidden = true;
      $('post-thread').replaceChildren();
    } else if ($('posts-panel').hidden && $('members-panel').hidden && $('requests-panel').hidden) {
      showTab('posts');
    }
    try {
      const { community } = await api('GET', `/api/v1/communities/${id}`);
      shownCommunity = community;
      document.title = community.name;
      drawCommunity();
      if (threadShown) {
        $('post-thread-back').href = `#community=${community.id}`;
        lastReply = 0;
        await loadPostThread(threadShown, true);
        return;
      }
      await loadPosts(true);
      if (!$('members-panel').hidden) await loadMembers();
      if (!$('requests-panel').hidden) await loadRequests();
    } catch (e) {
      message(e.message);
    }
  }

  function drawCommunity() {
    const c = shownCommunity;
    const role = c.role || '';
    $('community-emblem').className = `avatar big av${c.emblem}`;
    $('community-title').textContent = c.name;
    $('community-meta').replaceChildren(`${plural(c.members, 'member', 'members')} · started by `, personLink(c.owner.username),
      ` on ${day(c.created)}` + (role ? ` · you are ${role === 'member' ? 'a member' : 'its ' + role}` : ''));
    $('community-about').textContent = c.description || '';
    $('community-about').hidden = !c.description;
    $('community-banner').className = `banner b${c.banner || 0}`;
    $('community-rules').textContent = c.rules || '';
    $('community-rules-box').hidden = !c.rules;
    $('community-game').hidden = !c.game;
    if (c.game) {
      $('community-game').href = `#game=${c.game.id}`;
      $('community-game').replaceChildren(pictureBox(c.game, 'picture tiny'), el('span', null, 'About ', el('strong', null, c.game.title)));
    }
    const moderator = role === 'owner' || role === 'moderator' || isAdmin();
    $('tab-requests').hidden = !moderator || (c.joinMode !== 'approval' && !c.requests);
    $('requests-badge').textContent = String(c.requests || 0);
    $('requests-badge').hidden = !c.requests;
    if ($('tab-requests').hidden && !$('requests-panel').hidden) showTab('posts');
    $('community-hidden').hidden = !c.hidden;
    $('community-hidden').textContent = c.hidden ? 'Hidden by a moderator' + (c.moderationNote ? `: ${c.moderationNote}` : '') + '.' : '';
    const box = $('community-actions');
    box.replaceChildren();
    if (c.banned) {
      box.append(el('span', { className: 'tag bad' }, 'Banned from this community'));
    } else if (!role && c.requested) {
      box.append(el('span', { className: 'tag' }, 'Asked to join'));
      box.append(button('Take back', () => act(async () => {
        await api('DELETE', `/api/v1/communities/${c.id}/requests/${name(user.username)}`);
        await communityPage(c.id);
      }), 'secondary'));
    } else if (!role && c.joinMode === 'closed') {
      box.append(el('span', { className: 'tag' }, 'Not taking new members'));
    } else if (!role) {
      box.append(button(c.joinMode === 'approval' ? 'Ask to join' : 'Join', () => joinCommunity()));
    } else if (role !== 'owner') {
      box.append(button('Leave', () => leaveCommunity(), 'secondary'));
    }
    if (user && (role === 'owner' || isAdmin())) box.append(button('Edit', () => editCommunity(), 'secondary'));
    if (c.hidden && isAdmin()) {
      box.append(button('Show again', () => act(async () => {
        await api('POST', `/api/v1/admin/communities/${c.id}/hide`, { hidden: false, note: '' });
        await communityPage(c.id);
        notice('Everyone sees the community again.');
      }), 'secondary'));
    }
    if (user && role !== 'owner') {
      box.append(button('Report…', () => openReport(`Report ${c.name}`, `/api/v1/communities/${c.id}/reports`,
        'What is wrong with this community? A moderator of the website reads every report.'), 'quiet'));
    }
    const member = !!role && !c.banned;
    const mayPost = member && (c.postMode !== 'moderators' || role === 'owner' || role === 'moderator');
    $('post-form').hidden = !mayPost;
    $('post-join-hint').hidden = mayPost;
    $('post-join-hint').textContent = c.banned ? 'You cannot post here.'
      : member ? 'Only the owner and moderators post here: it is for news.'
        : c.requested ? 'You can post once the owner or a moderator accepts you.'
          : user ? 'Join the community to post here.' : 'Log in and join the community to post here.';
  }

  async function joinCommunity() {
    if (!user) {
      needLogin(location.hash);
      return;
    }
    await act(async () => {
      const data = await api('POST', `/api/v1/communities/${shownCommunity.id}/members`);
      shownCommunity = data.community;
      drawCommunity();
      notice(data.requested ? `You asked to join ${shownCommunity.name}. The owner or a moderator will answer.`
        : `Welcome to ${shownCommunity.name}!`);
      if (!$('members-panel').hidden) await loadMembers();
    });
  }

  async function leaveCommunity() {
    const { ok } = await ask(`Leave ${shownCommunity.name}?`, 'You can join again later.', 'Leave');
    if (!ok) return;
    await act(async () => {
      await api('DELETE', `/api/v1/communities/${shownCommunity.id}/members/${name(user.username)}`);
      await communityPage(shownCommunity.id);
      notice(`You left ${shownCommunity.name}.`);
    });
  }

  let editEmblem = 0;
  function editCommunity() {
    const c = shownCommunity;
    $('edit-community-name').value = c.name;
    $('edit-community-description').value = c.description || '';
    editEmblem = c.emblem;
    emblemPicker($('edit-community-emblems'), editEmblem, (i) => { editEmblem = i; });
    editBanner = c.banner || 0;
    drawSwatches($('edit-community-banner'), editBanner, (i) => { editBanner = i; });
    for (const r of document.querySelectorAll('input[name=join-mode]')) r.checked = r.value === (c.joinMode || 'open');
    for (const r of document.querySelectorAll('input[name=post-mode]')) r.checked = r.value === (c.postMode || 'members');
    $('edit-community-rules').value = c.rules || '';
    const select = $('edit-community-game');
    select.replaceChildren(el('option', { value: '' }, 'None'));
    if (c.game) select.append(el('option', { value: String(c.game.id) }, c.game.title));
    select.value = c.game ? String(c.game.id) : '';
    api('GET', '/api/v1/games?limit=100').then(({ games }) => {
      for (const g of games) {
        if (!c.game || g.id !== c.game.id) select.append(el('option', { value: String(g.id) }, g.title));
      }
    }).catch(() => {});
    $('community-edit').hidden = false;
    $('edit-community-name').focus();
  }
  let editBanner = 0;

  async function saveCommunity() {
    await act(async () => {
      const joinMode = document.querySelector('input[name=join-mode]:checked');
      const postMode = document.querySelector('input[name=post-mode]:checked');
      const game = $('edit-community-game').value;
      ({ community: shownCommunity } = await api('PATCH', `/api/v1/communities/${shownCommunity.id}`, {
        name: $('edit-community-name').value.trim(), description: $('edit-community-description').value, emblem: editEmblem,
        banner: editBanner, joinMode: joinMode ? joinMode.value : 'open', postMode: postMode ? postMode.value : 'members',
        rules: $('edit-community-rules').value, gameId: game ? Number(game) : null,
      }));
      $('community-edit').hidden = true;
      drawCommunity();
      notice('Saved.');
    });
  }

  async function deleteCommunity() {
    const c = shownCommunity;
    const { ok } = await ask(`Delete ${c.name}?`, 'Its posts and members list go for good. Nobody can undo this.', 'Delete for good');
    if (!ok) return;
    await act(async () => {
      await api('DELETE', `/api/v1/communities/${c.id}`);
      nextNotice = `${c.name} is deleted.`;
      location.hash = '#communities';
    });
  }

  // --- Groups (docs/website.md#groups) ----------------------------------------------------------

  // What roles may let people do: the platform's names (Groups.cpp) and how they read.
  const PERMISSIONS = [
    ['shout', 'Post the group\'s shout', 'post the shout'],
    ['accept', 'Accept people who ask to join', 'accept people'],
    ['members', 'Give roles to, remove and ban members below them', 'manage members'],
    ['edit', 'Change the page (words, emblem, banner, who can join)', 'change the page'],
    ['log', 'Read the log', 'read the log'],
    ['games', 'Make the group\'s games and publish them (from Studio)', 'make games'],
  ];
  const OWNER_RANK = 255;
  let shownGroup = null;
  let groupTabShown = 'about';
  let groupMembersShown = 0; // members drawn so far (the next page starts there)
  let groupMemberTimer = 0;
  let oldestLogEntry = 0;

  const mayInGroup = (g, what) => !!(g && g.you && g.you.may.includes(what));
  // Your rank in the group: the owner's (and an administrator's) is 255.
  const rankInGroup = (g) => (mayInGroup(g, 'owner') ? OWNER_RANK : g && g.you && g.you.role ? g.you.role.rank : 0);
  const permissionShort = (key) => (PERMISSIONS.find((p) => p[0] === key) || [key, key, key])[2];

  // A group in a list. `theirRole`: someone's role in it (their page, your groups).
  function groupItem(g, theirRole) {
    const about = (g.description || '').split('\n')[0];
    const yours = g.you && g.you.role;
    const tags = [
      g.main ? el('span', { className: 'tag good' }, 'Main group') : null,
      theirRole ? el('span', { className: 'tag' }, theirRole.name) : null,
      !theirRole && yours ? el('span', { className: 'tag good' }, yours.name) : null,
      !theirRole && !yours && g.joinMode === 'approval' ? el('span', { className: 'tag' }, 'Ask to join') : null,
      !theirRole && !yours && g.joinMode === 'closed' ? el('span', { className: 'tag' }, 'Closed') : null,
    ].filter(Boolean);
    // The tags move to a line of their own when the name would get too narrow (a small phone).
    return el('li', { className: 'group-item', dataset: { group: String(g.id) } }, avatar(g.emblem, true),
      el('span', { className: 'grow stack' },
        el('a', { href: `#group=${g.id}`, className: 'title' }, g.name),
        el('span', { className: 'meta' }, `${plural(g.members, 'member', 'members')} \u00b7 owned by ${g.owner.username}`),
        about ? el('span', { className: 'meta about' }, about) : null),
      tags.length ? el('span', { className: 'tags' }, ...tags) : null);
  }

  async function groupsPage() {
    show('groups-page');
    message('');
    document.title = 'Groups';
    try {
      const q = new URLSearchParams({ sort: $('group-sort').value, limit: '100' });
      const search = $('group-search').value.trim();
      if (search) q.set('search', search);
      const [{ groups }, mine] = await Promise.all([
        api('GET', '/api/v1/groups?' + q.toString()),
        user && !search ? api('GET', `/api/v1/users/${name(user.username)}/groups`) : null,
      ]);
      if (shown !== 'groups-page') return;
      const yours = mine ? mine.groups : [];
      $('my-groups').replaceChildren(...yours.map((g) => groupItem(g, g.theirRole)));
      $('my-groups-box').hidden = yours.length === 0;
      $('all-groups-heading').hidden = yours.length === 0;
      $('group-list').replaceChildren(...groups.map((g) => groupItem(g)));
      $('no-groups').hidden = groups.length > 0;
      $('no-groups').textContent = search ? 'No group has those words. Try other ones.' : 'No groups yet. Start the first one!';
    } catch (e) {
      message(e.message);
    }
  }

  let newGroupEmblem = 0;
  function openGroupForm() {
    if (!user) {
      needLogin('#groups');
      return;
    }
    newGroupEmblem = Math.floor(Math.random() * 16);
    emblemPicker($('group-emblems'), newGroupEmblem, (i) => { newGroupEmblem = i; });
    $('group-form').hidden = false;
    $('group-name').focus();
  }

  async function createGroup() {
    await act(async () => {
      const mode = document.querySelector('input[name=new-group-join]:checked');
      const { group } = await api('POST', '/api/v1/groups', {
        name: $('group-name').value.trim(), description: $('group-description').value, emblem: newGroupEmblem,
        joinMode: mode ? mode.value : 'open',
      });
      $('group-form').hidden = true;
      $('group-name').value = '';
      $('group-description').value = '';
      nextNotice = `${group.name} is yours. Invite people to join, and give roles from the Members tab.`;
      location.hash = `#group=${group.id}`;
    });
  }

  // A group's page; opening another group starts on its About tab, the same one keeps its tab.
  async function groupPage(id) {
    show('group');
    message('');
    $('group-edit').hidden = true;
    const other = !shownGroup || shownGroup.id !== Number(id);
    if (other) {
      shownGroup = null;
      $('group-title').textContent = '';
      $('group-meta').textContent = '';
      $('group-actions').replaceChildren();
      $('group-shout-box').hidden = true;
      $('group-shout-form').hidden = true;
      $('group-member-search').value = '';
      $('group-role-filter').value = '';
      groupTab('about', false);
    }
    try {
      const { group } = await api('GET', `/api/v1/groups/${id}`);
      if (shown !== 'group') return;
      shownGroup = group;
      document.title = group.name;
      drawGroup();
      await loadGroupTab();
    } catch (e) {
      message(e.message);
    }
  }

  function drawGroup() {
    const g = shownGroup;
    const you = g.you || { may: [] };
    $('group-emblem').className = `avatar big av${g.emblem}`;
    $('group-banner').className = `banner b${g.banner || 0}`;
    $('group-title').textContent = g.name;
    $('group-meta').replaceChildren(`${plural(g.members, 'member', 'members')} \u00b7 owned by `, personLink(g.owner.username),
      ` \u00b7 started ${day(g.created)}` + (you.role ? ` \u00b7 your role: ${you.role.name}` : ''));
    $('group-about').textContent = g.description || '';
    $('group-about').hidden = !g.description;
    $('group-no-about').hidden = !!g.description;
    $('group-hidden').hidden = !g.hidden;
    $('group-hidden').textContent = g.hidden ? 'Hidden by a moderator' + (g.moderationNote ? `: ${g.moderationNote}` : '') +
      '. Only the website\'s administrators see it.' : '';
    // The shout: what the group says to its members, here and on their home pages.
    $('group-shout-box').hidden = !g.shout;
    if (g.shout) {
      $('group-shout').replaceChildren(...richText(g.shout.text, []));
      $('group-shout-by').replaceChildren('\u2014 ', personLink(g.shout.by.username), ` \u00b7 ${when(g.shout.at)}`);
    }
    const mayShout = mayInGroup(g, 'shout');
    $('group-shout-form').hidden = !mayShout;
    $('group-shout-clear').hidden = !mayShout || !g.shout;
    drawGroupActions();
    // The tabs this role may open.
    $('gtab-requests').hidden = !mayInGroup(g, 'accept') || (g.joinMode !== 'approval' && !you.requests);
    $('group-requests-badge').textContent = String(you.requests || 0);
    $('group-requests-badge').hidden = !you.requests;
    $('gtab-log').hidden = !mayInGroup(g, 'log');
    if ($(`gtab-${groupTabShown}`).hidden) groupTab('about', false);
    const filter = $('group-role-filter');
    const keep = filter.value;
    filter.replaceChildren(el('option', { value: '' }, 'Every role'),
      ...g.roles.map((r) => el('option', { value: String(r.id) }, `${r.name} (${r.members})`)));
    filter.value = g.roles.some((r) => String(r.id) === keep) ? keep : '';
  }

  function drawGroupActions() {
    const g = shownGroup;
    const you = g.you || { may: [] };
    const box = $('group-actions');
    box.replaceChildren();
    if (you.banned) {
      box.append(el('span', { className: 'tag bad' }, 'Banned from this group'));
    } else if (!you.role && you.requested) {
      box.append(el('span', { className: 'tag' }, 'Asked to join'));
      box.append(button('Take back', () => act(async () => {
        await api('DELETE', `/api/v1/groups/${g.id}/requests/${name(user.username)}`);
        await groupPage(g.id);
      }), 'secondary'));
    } else if (!you.role && g.joinMode === 'closed') {
      box.append(el('span', { className: 'tag' }, 'Not taking new members'));
    } else if (!you.role) {
      box.append(button(g.joinMode === 'approval' ? 'Ask to join' : 'Join', () => joinGroup()));
    } else {
      if (you.main) box.append(el('span', { className: 'tag good' }, 'Your main group'));
      else box.append(button('Make it my main group', () => setMainGroup(g.id), 'secondary'));
      if (you.role.rank !== OWNER_RANK) box.append(button('Leave', () => leaveGroup(), 'secondary'));
    }
    if (mayInGroup(g, 'edit')) box.append(button('Edit', () => editGroup(), 'secondary'));
    if (g.hidden && isAdmin()) {
      box.append(button('Show again', () => act(async () => {
        await api('POST', `/api/v1/admin/groups/${g.id}/hide`, { hidden: false, note: '' });
        await groupPage(g.id);
        notice('Everyone sees the group again.');
      }), 'secondary'));
    }
    if (user && !(you.role && you.role.rank === OWNER_RANK)) {
      box.append(button('Report\u2026', () => openReport(`Report ${g.name}`, `/api/v1/groups/${g.id}/reports`,
        'What is wrong with this group? A moderator of the website reads every report.'), 'quiet'));
    }
  }

  async function joinGroup() {
    if (!user) {
      needLogin(location.hash);
      return;
    }
    await act(async () => {
      const data = await api('POST', `/api/v1/groups/${shownGroup.id}/members`);
      shownGroup = data.group;
      drawGroup();
      await loadGroupTab();
      notice(data.requested ? `You asked to join ${shownGroup.name}. Someone whose role lets them accept people will answer.`
        : `Welcome to ${shownGroup.name}!`);
    });
  }

  async function leaveGroup() {
    const g = shownGroup;
    const { ok } = await ask(`Leave ${g.name}?`, 'You lose your role in it. You can join again later if the group lets you.', 'Leave');
    if (!ok) return;
    await act(async () => {
      await api('DELETE', `/api/v1/groups/${g.id}/members/${name(user.username)}`);
      await groupPage(g.id);
      notice(`You left ${g.name}.`);
    });
  }

  async function setMainGroup(id) {
    await act(async () => {
      ({ profile } = await api('PATCH', '/api/v1/me', { mainGroup: id }));
      ({ group: shownGroup } = await api('GET', `/api/v1/groups/${id}`));
      drawGroup();
      notice(`${shownGroup.name} shows on your page now, with your role.`);
    });
  }

  async function postShout() {
    const text = $('group-shout-text').value.trim();
    if (!text) {
      message('Write something to shout.');
      return;
    }
    await act(async () => {
      ({ group: shownGroup } = await api('PUT', `/api/v1/groups/${shownGroup.id}/shout`, { text }));
      $('group-shout-text').value = '';
      drawGroup();
      notice('Shouted: every member sees it here and on their home page.');
    });
  }

  async function clearShout() {
    const { ok } = await ask('Clear the shout?', 'It goes from the group\'s page and from its members\' home pages.', 'Clear');
    if (!ok) return;
    await act(async () => {
      ({ group: shownGroup } = await api('DELETE', `/api/v1/groups/${shownGroup.id}/shout`));
      drawGroup();
    });
  }

  let editGroupEmblem = 0;
  let editGroupBanner = 0;
  function editGroup() {
    const g = shownGroup;
    const owner = mayInGroup(g, 'owner');
    $('edit-group-name').value = g.name;
    $('edit-group-name').disabled = !owner;
    $('edit-group-name-label').title = owner ? '' : 'Only the owner can rename the group';
    $('edit-group-description').value = g.description || '';
    editGroupEmblem = g.emblem;
    emblemPicker($('edit-group-emblems'), editGroupEmblem, (i) => { editGroupEmblem = i; });
    editGroupBanner = g.banner || 0;
    drawSwatches($('edit-group-banner'), editGroupBanner, (i) => { editGroupBanner = i; });
    for (const r of document.querySelectorAll('input[name=group-join]')) r.checked = r.value === (g.joinMode || 'open');
    $('group-delete').hidden = !owner;
    $('group-edit').hidden = false;
    (owner ? $('edit-group-name') : $('edit-group-description')).focus();
  }

  async function saveGroup() {
    await act(async () => {
      const g = shownGroup;
      const joinMode = document.querySelector('input[name=group-join]:checked');
      const body = { description: $('edit-group-description').value, emblem: editGroupEmblem, banner: editGroupBanner,
        joinMode: joinMode ? joinMode.value : 'open' };
      if (mayInGroup(g, 'owner')) body.name = $('edit-group-name').value.trim();
      ({ group: shownGroup } = await api('PATCH', `/api/v1/groups/${g.id}`, body));
      $('group-edit').hidden = true;
      drawGroup();
      notice('Saved.');
    });
  }

  async function deleteGroup() {
    const g = shownGroup;
    const { ok } = await ask(`Delete ${g.name}?`, 'Its members list, roles and log go for good; its games stay with you. Nobody can undo this.', 'Delete for good');
    if (!ok) return;
    await act(async () => {
      await api('DELETE', `/api/v1/groups/${g.id}`);
      shownGroup = null;
      nextNotice = `${g.name} is deleted.`;
      location.hash = '#groups';
    });
  }

  // --- A group's tabs: About, Members, Requests, Roles, Log ---

  function groupTab(which, load = true) {
    groupTabShown = which;
    for (const tab of ['about', 'games', 'members', 'requests', 'roles', 'log']) {
      $(`group-${tab}-panel`).hidden = tab !== which;
      $(`gtab-${tab}`).setAttribute('aria-selected', String(tab === which));
    }
    if (load && shownGroup) act(loadGroupTab);
  }

  async function loadGroupTab() {
    if (groupTabShown === 'games') await loadGroupGames();
    else if (groupTabShown === 'members') await loadGroupMembers(true);
    else if (groupTabShown === 'requests') await loadGroupRequests();
    else if (groupTabShown === 'roles') drawGroupRoles();
    else if (groupTabShown === 'log') await loadGroupLog(true);
  }

  // The group's games (published ones anyone can see), and how to make one.
  async function loadGroupGames() {
    const g = shownGroup;
    const { games } = await api('GET', `/api/v1/games?group=${g.id}&sort=popular&limit=100`);
    if (shownGroup !== g) return;
    $('group-game-list').replaceChildren(...games.map((x) => gameCard(x)));
    $('group-no-games').hidden = games.length > 0;
    $('group-games-how').hidden = !mayInGroup(g, 'games');
  }

  async function loadGroupMembers(fresh) {
    const g = shownGroup;
    if (fresh) groupMembersShown = 0;
    const q = new URLSearchParams({ offset: String(groupMembersShown) });
    const role = $('group-role-filter').value;
    if (role) q.set('role', role);
    const search = $('group-member-search').value.trim();
    if (search) q.set('search', search);
    const { members, total, banned } = await api('GET', `/api/v1/groups/${g.id}/members?${q.toString()}`);
    if (shownGroup !== g) return;
    const list = $('group-member-list');
    if (fresh) list.replaceChildren();
    list.append(...members.map(groupMemberItem));
    groupMembersShown += members.length;
    $('group-member-count').textContent = role || search ? `${plural(total, 'member', 'members')} found`
      : plural(total, 'member', 'members');
    $('group-more-members').hidden = groupMembersShown >= total;
    $('group-banned-box').hidden = !banned || banned.length === 0;
    $('group-banned-list').replaceChildren(...(banned || []).map((b) => el('li', { className: 'group-item' }, avatar(b.avatar),
      el('span', { className: 'grow stack' }, personLink(b.username),
        el('span', { className: 'meta' }, `banned ${when(b.created)}` + (b.by ? ` by ${b.by}` : ''))),
      button('Unban', () => act(async () => {
        await api('DELETE', `/api/v1/groups/${g.id}/bans/${name(b.username)}`);
        notice(`${b.username} can join ${g.name} again.`);
        await loadGroupMembers(true);
      }), 'secondary'))));
  }

  function groupMemberItem(m) {
    return el('li', { className: 'group-item', dataset: { user: m.username } }, avatar(m.avatar),
      el('span', { className: 'grow stack' }, personLink(m.username), el('span', { className: 'meta' }, `joined ${day(m.joined)}`)),
      el('span', { className: 'tags' }, el('span', { className: 'tag' + (m.role.rank === OWNER_RANK ? ' good' : '') }, m.role.name),
        groupMemberMenu(m)));
  }

  // What you may do to a member: only to those whose role is below yours, and
  // only roles below your own to give (docs/website.md#roles).
  function groupMemberMenu(m) {
    const g = shownGroup;
    const mine = rankInGroup(g);
    if (!user || m.username === user.username || !mayInGroup(g, 'members') || m.role.rank >= mine) return null;
    const menu = el('details', { className: 'menu' }, el('summary', { ariaLabel: `More for ${m.username}` }, '\u2026'));
    const items = el('div', { className: 'menu-items' });
    for (const r of g.roles) {
      if (r.rank === OWNER_RANK || r.rank >= mine || r.id === m.role.id) continue;
      items.append(button(`Give the role ${r.name}`, () => act(async () => {
        await api('PUT', `/api/v1/groups/${g.id}/members/${name(m.username)}/role`, { roleId: r.id });
        await groupPage(g.id);
        notice(`${m.username} has the role ${r.name} now.`);
      }), 'quiet'));
    }
    if (mayInGroup(g, 'owner')) {
      items.append(button('Make owner\u2026', async () => {
        const who = g.owner.username === user.username ? 'You get' : `${g.owner.username} gets`;
        const { ok } = await ask(`Make ${m.username} the owner of ${g.name}?`,
          `${who} the highest role below the owner. Only the new owner can undo this.`, 'Make owner');
        if (!ok) return;
        await act(async () => {
          await api('PUT', `/api/v1/groups/${g.id}/owner`, { username: m.username });
          await groupPage(g.id);
          notice(`${m.username} owns ${g.name} now.`);
        });
      }, 'quiet'));
    }
    const remove = (ban) => async () => {
      const { ok } = await ask(ban ? `Ban ${m.username} from ${g.name}?` : `Remove ${m.username} from ${g.name}?`,
        ban ? 'They are removed and cannot join or ask again until someone unbans them.' : 'They can join again later.',
        ban ? 'Ban' : 'Remove');
      if (!ok) return;
      await act(async () => {
        await api('DELETE', `/api/v1/groups/${g.id}/members/${name(m.username)}${ban ? '?ban=1' : ''}`);
        await groupPage(g.id);
        notice(ban ? `${m.username} is banned from ${g.name}.` : `${m.username} is no longer in ${g.name}.`);
      });
    };
    items.append(button('Remove\u2026', remove(false), 'quiet'));
    items.append(button('Ban\u2026', remove(true), 'quiet'));
    menu.append(items);
    return menu;
  }

  async function loadGroupRequests() {
    const g = shownGroup;
    const { requests } = await api('GET', `/api/v1/groups/${g.id}/requests`);
    if (shownGroup !== g) return;
    const answer = (r, accept) => act(async () => {
      await api(accept ? 'POST' : 'DELETE', `/api/v1/groups/${g.id}/requests/${name(r.username)}`);
      await groupPage(g.id);
      notice(accept ? `${r.username} is in ${g.name} now.` : `You declined ${r.username}.`);
    });
    $('group-request-list').replaceChildren(...requests.map((r) => el('li', { className: 'group-item', dataset: { user: r.username } },
      avatar(r.avatar),
      el('span', { className: 'grow stack' }, personLink(r.username), el('span', { className: 'meta' }, `asked ${when(r.created)}`)),
      el('span', { className: 'buttons' }, button('Accept', () => answer(r, true)), button('Decline', () => answer(r, false), 'secondary')))));
    $('group-no-requests').hidden = requests.length > 0;
  }

  // Check boxes for what a role may do.
  function permissionBoxes(box, chosen) {
    const legend = box.querySelector('legend');
    box.replaceChildren(...(legend ? [legend] : []), ...PERMISSIONS.map(([key, text]) => el('label', { className: 'check' },
      el('input', { type: 'checkbox', value: key, checked: chosen.includes(key) }), ' ' + text)));
  }
  const checkedPermissions = (box) => [...box.querySelectorAll('input[type=checkbox]:checked')].map((i) => i.value);

  // The roles, highest first: the owner edits them here; everyone else reads them.
  function drawGroupRoles() {
    const g = shownGroup;
    const owner = mayInGroup(g, 'owner');
    $('group-role-list').replaceChildren(...g.roles.map((r) => (owner ? roleEditor(r) : roleRow(r))));
    $('group-role-form').hidden = !owner || g.roles.length >= 20;
    if (owner && !$('group-role-form').dataset.drawn) {
      permissionBoxes($('new-role-permissions'), []);
      $('group-role-form').dataset.drawn = '1';
    }
  }

  function roleCan(r) {
    if (r.rank === OWNER_RANK) return 'Can do everything, and only the owner renames the group, changes roles, hands it over or deletes it.';
    return r.permissions.length ? 'Can ' + r.permissions.map(permissionShort).join(', ') + '.' : 'Can join in; nothing more.';
  }

  function roleHead(r) {
    return el('div', { className: 'role-head' }, el('strong', null, r.name),
      el('span', { className: 'meta' }, ` \u00b7 rank ${r.rank} \u00b7 ${plural(r.members, 'member', 'members')}`),
      r.newMembers ? el('span', { className: 'tag' }, 'New members get it') : null);
  }

  function roleRow(r) {
    return el('li', { dataset: { role: String(r.id) } }, roleHead(r), el('p', { className: 'meta' }, roleCan(r)));
  }

  function roleEditor(r) {
    const g = shownGroup;
    const top = r.rank === OWNER_RANK;
    const nameInput = el('input', { value: r.name, maxLength: 30, required: true });
    const rankInput = el('input', { type: 'number', min: 1, max: 254, value: String(r.rank), required: true });
    const boxes = el('fieldset', { className: 'permissions' }, el('legend', null, 'Can'));
    if (!top) permissionBoxes(boxes, r.permissions);
    const form = el('form', { className: 'role-form' }, roleHead(r),
      el('div', { className: 'role-fields' }, el('label', { className: 'grow' }, 'Name ', nameInput),
        top ? null : el('label', null, 'Rank ', rankInput)),
      top ? el('p', { className: 'meta' }, roleCan(r)) : boxes,
      el('div', { className: 'buttons' }, el('button', { type: 'submit' }, 'Save'),
        top || r.newMembers ? null : button('Delete\u2026', () => deleteGroupRole(r), 'secondary')));
    form.addEventListener('submit', (e) => {
      e.preventDefault();
      act(async () => {
        const body = { name: nameInput.value.trim() };
        if (!top) Object.assign(body, { rank: Number(rankInput.value), permissions: checkedPermissions(boxes) });
        await api('PATCH', `/api/v1/groups/${g.id}/roles/${r.id}`, body);
        await groupPage(g.id);
        notice(`Saved the role ${body.name}.`);
      });
    });
    return el('li', { dataset: { role: String(r.id) } }, form);
  }

  // A deleted role's members get the role just below it (never a higher one).
  async function deleteGroupRole(r) {
    const g = shownGroup;
    const below = g.roles.find((x) => x.rank < r.rank);
    const { ok } = await ask(`Delete the role ${r.name}?`,
      r.members && below ? `Its ${plural(r.members, 'member gets', 'members get')} the role ${below.name}.` : 'Nobody has it.', 'Delete');
    if (!ok) return;
    await act(async () => {
      await api('DELETE', `/api/v1/groups/${g.id}/roles/${r.id}`);
      await groupPage(g.id);
      notice(`The role ${r.name} is gone.`);
    });
  }

  async function addGroupRole() {
    const g = shownGroup;
    await act(async () => {
      await api('POST', `/api/v1/groups/${g.id}/roles`, {
        name: $('new-role-name').value.trim(), rank: Number($('new-role-rank').value),
        permissions: checkedPermissions($('new-role-permissions')),
      });
      $('new-role-name').value = '';
      $('new-role-rank').value = '';
      permissionBoxes($('new-role-permissions'), []);
      await groupPage(g.id);
      notice('Added the role. Give it to members on the Members tab.');
    });
  }

  // What happened, newest first, as sentences.
  async function loadGroupLog(fresh) {
    const g = shownGroup;
    if (fresh) oldestLogEntry = 0;
    const { entries, more } = await api('GET', `/api/v1/groups/${g.id}/log` + (oldestLogEntry ? `?before=${oldestLogEntry}` : ''));
    if (shownGroup !== g) return;
    const list = $('group-log');
    if (fresh) list.replaceChildren();
    list.append(...entries.map((e) => el('li', null, avatar(e.by.avatar),
      el('span', { className: 'grow' }, ...logSentence(e), el('span', { className: 'meta' }, ` \u00b7 ${when(e.at)}`)))));
    if (entries.length) oldestLogEntry = entries[entries.length - 1].id;
    $('group-no-log').hidden = list.children.length > 0;
    $('group-older-log').hidden = !more;
  }

  function logSentence(e) {
    const who = e.by.username ? personLink(e.by.username) : 'A deleted account';
    const them = () => (e.target ? personLink(e.target) : 'someone');
    const edited = (detail) => detail.split(',').map((part) => (part.startsWith('join:')
      ? `who can join (${{ open: 'anyone', approval: 'people it accepts', closed: 'nobody new' }[part.slice(5)] || part.slice(5)})`
      : { description: 'the description', emblem: 'the emblem', banner: 'the banner' }[part] || part)).join(', ');
    const roleChanges = (detail) => detail.split('\n').map((part) => {
      const at = part.indexOf(':');
      const [what, value] = [part.slice(0, at), part.slice(at + 1)];
      if (what === 'name') return `renamed from ${value}`;
      if (what === 'rank') return `now rank ${value}`;
      if (what === 'permissions') return value ? `can ${value.split('+').map(permissionShort).join(', ')}` : 'can do nothing extra';
      return part;
    }).join('; ');
    switch (e.action) {
      case 'create': return [who, ' started the group.'];
      case 'rename': return [who, ` renamed the group from \u201c${e.detail}\u201d to \u201c${e.target}\u201d.`];
      case 'edit': return [who, ` changed ${edited(e.detail)}.`];
      case 'join': return [who, ' joined.'];
      case 'leave': return [who, ' left.'];
      case 'accept': return [who, ' let ', them(), ' in.'];
      case 'decline': return [who, ' turned ', them(), ' down.'];
      case 'remove': return [who, ' removed ', them(), '.'];
      case 'ban': return [who, ' banned ', them(), '.'];
      case 'unban': return [who, ' unbanned ', them(), '.'];
      case 'role': {
        const [from, to] = e.detail.split('\n');
        return [who, ' gave ', them(), ` the role ${to || '?'} (was ${from || '?'}).`];
      }
      case 'owner': return [who, ' made ', them(), ' the owner.'];
      case 'inherit': return [who, ' became the owner: the old owner\'s account was deleted.'];
      case 'shout': return [who, ' shouted: ', el('q', null, e.detail)];
      case 'clear_shout': return [who, ' cleared the shout.'];
      case 'role_add': return [who, ` added the role ${e.target} (rank ${e.detail}).`];
      case 'role_edit': return [who, ` changed the role ${e.target}: ${roleChanges(e.detail)}.`];
      case 'role_delete': return [who, ` deleted the role ${e.target}; its members got ${e.detail}.`];
      case 'game': return [who, ' made ', el('q', null, e.target), ' a game of the group.'];
      case 'game_out': return [who, ' took ', el('q', null, e.target), ' out of the group.'];
      default: return [who, ` ${e.action.replace(/_/g, ' ')} ${e.target}`.trimEnd() + '.'];
    }
  }

  // --- Posts 2.0: words with links and @names, pictures, reactions, replies -------------------

  // Links in what people write: web addresses, this website's own pages
  // (#game=12 and the like) and @names. The platform counts web addresses
  // the same way (Communities.cpp countLinks) and lists the @names that
  // are accounts (only those become links).
  const LINKS = /https?:\/\/[^\s<>"']+|www\.[^\s<>"']+|#(?:game|community|user|post|item|chart|group)=[A-Za-z0-9_/]+|#(?:communities|charts|items|home|groups)\b|@[A-Za-z0-9_]{3,20}/gi;

  function shortened(text) {
    return text.length > 60 ? text.slice(0, 57) + '…' : text;
  }

  // A link to another website asks first: people should know when they leave.
  async function leaveTo(url) {
    const { ok } = await ask('Leave Project Pixel?',
      `This link goes to another website:\n${url}\nProject Pixel does not check what is there. Never type your Project Pixel password on another website.`,
      'Open it', false, true);
    if (ok) window.open(url, '_blank', 'noopener,noreferrer');
  }

  function webLink(token) {
    let url;
    try {
      url = new URL(/^www\./i.test(token) ? 'https://' + token : token);
    } catch {
      return null;
    }
    if (url.protocol !== 'https:' && url.protocol !== 'http:') return null;
    if (url.origin === location.origin) {
      // This website: opens in place.
      const here = url.pathname === location.pathname && url.hash;
      return el('a', { href: here ? url.hash : url.href, title: url.href }, shortened(token));
    }
    return el('a', {
      href: url.href, target: '_blank', rel: 'noopener noreferrer nofollow ugc', className: 'outside', title: url.href,
      onclick: (e) => {
        e.preventDefault();
        leaveTo(url.href);
      },
    }, shortened(token));
  }

  // Text from people, with its links made clickable: built from text nodes and
  // links, never parsed as HTML.
  function richText(text, mentions) {
    const known = new Set((mentions || []).map((n) => n.toLowerCase()));
    const out = [];
    let last = 0;
    for (const m of text.matchAll(LINKS)) {
      let token = m[0];
      const at = m.index;
      const before = at > 0 ? text[at - 1] : '';
      if (/[A-Za-z0-9_@]/.test(before)) continue; // inside a word, like an email address
      let link = null;
      if (token[0] === '@') {
        const after = text[at + token.length] || '';
        if (/[A-Za-z0-9_@]/.test(after) || !known.has(token.slice(1).toLowerCase())) continue;
        const real = mentions.find((n) => n.toLowerCase() === token.slice(1).toLowerCase());
        link = el('a', { href: `#user=${name(real)}`, className: 'mention' }, '@' + real);
      } else if (token[0] === '#') {
        link = el('a', { href: token }, token);
      } else {
        // Punctuation after an address belongs to the sentence (a closing bracket only without an opening one).
        while (/[.,!?:;'"]$/.test(token) || (token.endsWith(')') && !token.includes('('))) token = token.slice(0, -1);
        link = webLink(token);
        if (!link) continue;
      }
      if (at > last) out.push(text.slice(last, at));
      out.push(link);
      last = at + token.length;
    }
    if (last < text.length) out.push(text.slice(last));
    return out;
  }

  // Pictures in posts: fetched with the login (the community decides who sees them), shown from blobs.
  const postPictures = new Map(); // id -> Promise of { url, png }
  function postPicture(id) {
    if (!postPictures.has(id)) {
      postPictures.set(id, (async () => {
        const res = await fetch(`/api/v1/pictures/${id}`, { headers: token ? { Authorization: 'Bearer ' + token } : {} });
        if (!res.ok) throw new Error('The picture is not there any more');
        const blob = await res.blob();
        return { url: URL.createObjectURL(blob), png: blob.type === 'image/png' };
      })());
      postPictures.get(id).catch(() => postPictures.delete(id));
    }
    return postPictures.get(id);
  }

  // Small pixel art stays sharp when it is shown larger (photos stay smooth).
  function pictureImg(id, width, height) {
    const img = el('img', { alt: '', loading: 'lazy', decoding: 'async' });
    img.width = width;
    img.height = height;
    postPicture(id).then(({ url, png }) => {
      img.src = url;
      if (png && width <= 640 && height <= 640) img.classList.add('pixelated');
    }).catch(() => { img.alt = 'The picture is not there any more'; });
    return img;
  }

  let viewer = { list: [], at: 0 };
  function openPicture(list, at) {
    viewer = { list, at };
    drawPicture();
    $('picture-dialog').showModal();
  }

  function drawPicture() {
    const p = viewer.list[viewer.at];
    const img = $('picture-full');
    img.removeAttribute('src');
    img.classList.remove('pixelated');
    img.width = p.width;
    img.height = p.height;
    img.style.width = '';
    postPicture(p.id).then(({ url, png }) => {
      img.src = url;
      const pixelArt = png && p.width <= 640 && p.height <= 640;
      img.classList.toggle('pixelated', pixelArt);
      if (pixelArt) {
        // As large as fits, by a whole number of screen pixels per picture pixel (no blurry edges).
        const room = Math.min(window.innerWidth * 0.96, 1024) - 32;
        const k = Math.max(1, Math.floor(Math.min(room / p.width, (window.innerHeight - 140) / p.height)));
        img.style.width = `${p.width * k}px`;
      }
    }).catch((e) => message(e.message));
    const many = viewer.list.length > 1;
    $('picture-prev').hidden = !many;
    $('picture-next').hidden = !many;
    $('picture-count').textContent = many ? `${viewer.at + 1} of ${viewer.list.length}` : `${p.width} × ${p.height}`;
  }

  function stepPicture(by) {
    viewer.at = (viewer.at + by + viewer.list.length) % viewer.list.length;
    drawPicture();
  }

  function picturesOf(p) {
    if (!p.pictures || !p.pictures.length) return null;
    const box = el('div', { className: `post-pictures n${Math.min(p.pictures.length, 4)}` });
    p.pictures.forEach((pic, i) => {
      const b = el('button', { type: 'button', className: 'post-picture', ariaLabel: `Picture ${i + 1} of ${p.pictures.length}: see it bigger`,
        onclick: () => openPicture(p.pictures, i) }, pictureImg(pic.id, pic.width, pic.height));
      if (p.pictures.length === 1) {
        // The frame fits the picture: at most 24 letters high, and a tiny picture at most 8 times its size.
        b.style.aspectRatio = `${pic.width} / ${pic.height}`;
        b.style.width = `min(100%, ${(24 * pic.width / pic.height).toFixed(3)}rem, ${Math.max(pic.width * 8, 64)}px)`;
      }
      box.append(b);
    });
    return box;
  }

  const REACTIONS = [['like', '👍', 'Like'], ['love', '❤️', 'Love'], ['laugh', '😂', 'Funny'], ['wow', '😮', 'Wow'],
    ['sad', '😢', 'Sad'], ['cheer', '🎉', 'Hooray']];

  // `extra`: buttons kept after the reactions (Reply), also when they are drawn again.
  function reactionBar(p, extra) {
    const c = shownCommunity;
    const bar = el('div', { className: 'reactions' });
    const picker = el('div', { className: 'reaction-picker', role: 'group', ariaLabel: 'React' });
    picker.hidden = true;
    const toggle = (kind) => act(async () => {
      if (!user) {
        needLogin(location.hash);
        return;
      }
      const had = (p.reacted || []).includes(kind);
      const r = await api(had ? 'DELETE' : 'PUT', `/api/v1/communities/${c.id}/posts/${p.id}/reactions/${kind}`);
      p.reactions = r.reactions;
      p.reacted = r.reacted;
      picker.hidden = true;
      draw();
    });
    const draw = () => {
      const counts = p.reactions || {};
      const mine = p.reacted || [];
      const chips = REACTIONS.filter(([k]) => counts[k]).map(([k, emoji, label]) => {
        const b = el('button', { type: 'button', className: 'reaction' + (mine.includes(k) ? ' mine' : ''), title: label,
          ariaLabel: `${label}: ${counts[k]}${mine.includes(k) ? ' (yours)' : ''}`, onclick: () => toggle(k) },
        el('span', { className: 'emoji', ariaHidden: 'true' }, emoji), String(counts[k]));
        b.setAttribute('aria-pressed', String(mine.includes(k)));
        return b;
      });
      const total = Object.values(counts).reduce((a, b) => a + b, 0);
      bar.replaceChildren(...chips,
        button('React', () => {
          if (!user) {
            needLogin(location.hash);
            return;
          }
          picker.hidden = !picker.hidden;
        }, 'quiet react'),
        total ? button('Who reacted', () => whoReacted(p), 'quiet') : '', ...(extra || []));
      picker.replaceChildren(...REACTIONS.map(([k, emoji, label]) => {
        const b = el('button', { type: 'button', className: 'reaction' + (mine.includes(k) ? ' mine' : ''), title: label,
          ariaLabel: label, onclick: () => toggle(k) }, el('span', { className: 'emoji', ariaHidden: 'true' }, emoji));
        b.setAttribute('aria-pressed', String(mine.includes(k)));
        return b;
      }));
    };
    draw();
    return [bar, picker];
  }

  async function whoReacted(p) {
    await act(async () => {
      const { reactions } = await api('GET', `/api/v1/communities/${shownCommunity.id}/posts/${p.id}/reactions`);
      const emoji = Object.fromEntries(REACTIONS.map(([k, e, label]) => [k, [e, label]]));
      $('people-title').textContent = 'Reactions';
      $('people-list').replaceChildren(...reactions.map((r) => el('li', null, avatar(r.avatar),
        el('span', { className: 'grow' }, personLink(r.username)),
        el('span', { className: 'reaction-of', title: (emoji[r.kind] || ['', ''])[1] }, (emoji[r.kind] || [''])[0]))));
      $('people-dialog').showModal();
    });
  }

  // A post (or a reply) as a list item. On the wall a post comes with its
  // latest replies; `inThread` shows a post with all of them (#post=...).
  function postItem(p, inThread) {
    const c = shownCommunity;
    const actions = el('span', { className: 'post-actions' });
    const reply = !!p.replyTo;
    if (p.canDelete) {
      actions.append(button('Remove', async () => {
        const mine = user && p.author.username === user.username;
        const replies = !reply && p.replyCount ? ` Its ${plural(p.replyCount, 'reply goes', 'replies go')} with it.` : '';
        const { ok } = await ask(reply ? 'Remove this reply?' : 'Remove this post?',
          (mine ? 'It goes for good.' : `${p.author.username}'s ${reply ? 'reply' : 'post'} goes for good.`) + replies, 'Remove');
        if (!ok) return;
        await act(async () => {
          await api('DELETE', `/api/v1/communities/${c.id}/posts/${p.id}`);
          if (inThread && !reply) location.hash = `#community=${c.id}`;
          else if (threadShown) await loadPostThread(threadShown, true);
          else await loadPosts(true);
        });
      }, 'quiet'));
    }
    const moderator = c.role === 'owner' || c.role === 'moderator' || isAdmin();
    if (moderator && !reply) {
      actions.append(button(p.pinned ? 'Unpin' : 'Pin', () => act(async () => {
        ({ community: shownCommunity } = await api('PUT', `/api/v1/communities/${c.id}/pin`, { post: p.pinned ? null : p.id }));
        notice(p.pinned ? 'Unpinned.' : 'Pinned: it stays at the top.');
        await loadPosts(true);
      }), 'quiet'));
    }
    if (user && p.author.username !== user.username) {
      actions.append(button('Report…', () => openReport(reply ? 'Report a reply' : 'Report a post',
        `/api/v1/communities/${c.id}/posts/${p.id}/reports`,
        `What is wrong with ${p.author.username}'s ${reply ? 'reply' : 'post'}? A moderator of the website reads every report.`), 'quiet'));
    }
    const badge = p.author.role === 'owner' || p.author.role === 'moderator'
      ? el('span', { className: 'tag' }, roleText[p.author.role]) : null;
    const thread = `#post=${c.id}/${reply ? p.replyTo : p.id}`;
    const body = p.body ? el('p', { className: 'post-body' }, ...richText(p.body, p.mentions)) : null;
    // Replies go under the post they answer (one level); replying to a reply names its author.
    // A reply on the wall replies to the same post.
    let replyButton;
    if (!reply || inThread) {
      const top = reply ? p.replyTo : p.id;
      replyButton = button('Reply', () => openReply(grow, top, reply ? p.author.username : ''), 'quiet');
    } else {
      replyButton = button('Reply', () => openReply(grow.closest('[data-post]:not(.reply)').querySelector(':scope > .grow'), p.replyTo,
        p.author.username), 'quiet');
    }
    const [bar, picker] = reactionBar(p, [replyButton]);
    const tools = el('div', { className: 'post-tools' }, bar);
    const grow = el('div', { className: 'grow' },
      el('div', { className: 'post-head' }, personLink(p.author.username), plusBadge(p.author.plus), badge,
        p.pinned ? el('span', { className: 'tag good' }, 'Pinned') : null,
        el('a', { className: 'when', href: thread, title: new Date(p.created * 1000).toLocaleString() }, when(p.created))),
      body, picturesOf(p), tools, picker);
    if (!reply && !inThread) {
      const replies = el('ul', { className: 'posts replies' }, ...(p.replies || []).map((r) => postItem(r, false)));
      grow.append(replies);
      if ((p.replyCount || 0) > (p.replies || []).length) {
        grow.append(el('a', { className: 'more-replies', href: thread }, `See all ${p.replyCount} replies`));
      }
    }
    const item = el('li', { dataset: { post: String(p.id) }, className: reply ? 'reply' : '' }, avatar(p.author.avatar, !reply),
      grow, actions);
    return item;
  }

  // The form under a post for a reply (one at a time per post).
  function openReply(box, top, to) {
    if (!user) {
      needLogin(location.hash);
      return;
    }
    const c = shownCommunity;
    if (!c.role || c.banned) {
      message(c.banned ? 'You cannot reply here.' : 'Join the community to reply.');
      return;
    }
    let form = box.querySelector(':scope > form.reply-form');
    if (!form) {
      const text = el('textarea', { maxLength: 1000, rows: 2, placeholder: 'Write a reply', enterKeyHint: 'enter' });
      text.setAttribute('aria-label', 'Your reply');
      const mentions = el('ul', { className: 'mention-list', role: 'listbox', ariaLabel: 'People to mention' });
      mentions.hidden = true;
      const pics = el('ul', { className: 'picture-drafts' });
      pics.hidden = true;
      const file = el('input', { type: 'file', accept: 'image/png,image/jpeg,image/bmp', multiple: true });
      file.hidden = true;
      const add = button('Add pictures', () => file.click(), 'secondary');
      const cancel = button('Cancel', () => { draft.clear(); form.remove(); }, 'secondary');
      form = el('form', { className: 'post-form reply-form' }, text, mentions, pics, file,
        el('div', { className: 'buttons' }, el('button', { type: 'submit' }, 'Reply'), add, cancel));
      const draft = composer(text, pics, file, mentions);
      form.addEventListener('submit', (e) => {
        e.preventDefault();
        sendPost(draft, top, async (made) => {
          form.remove();
          if (threadShown) {
            await loadPostThread(threadShown, true);
          } else {
            // Shown at once under its post.
            const post = box.closest('[data-post]');
            let list = box.querySelector(':scope > ul.replies');
            if (!list) {
              list = el('ul', { className: 'posts replies' });
              box.append(list);
            }
            list.append(postItem(made, false));
            if (post) post.scrollIntoView({ block: 'nearest' });
          }
        });
      });
      box.append(form);
    }
    const text = form.querySelector('textarea');
    if (to && !text.value.includes('@' + to)) text.value = `@${to} ` + text.value;
    text.focus();
    text.setSelectionRange(text.value.length, text.value.length);
  }

  // Writing: pictures (each checked by the platform as it is added) and
  // suggestions for @names. Returns the draft: its text, pictures and state.
  function composer(text, pictureList, fileInput, mentionList) {
    const draft = { text, pictures: [], busy: 0 };
    const drawDrafts = () => {
      pictureList.hidden = draft.pictures.length === 0;
      pictureList.replaceChildren(...draft.pictures.map((d) => el('li', { className: d.id ? '' : 'checking' },
        el('img', { src: d.url, alt: '' }),
        d.id ? null : el('span', { className: 'checking-note' }, 'Checking…'),
        button('Remove', () => removeDraft(d), 'quiet remove'))));
    };
    const removeDraft = (d) => {
      draft.pictures = draft.pictures.filter((x) => x !== d);
      URL.revokeObjectURL(d.url);
      d.gone = true;
      if (d.id) api('DELETE', `/api/v1/pictures/${d.id}`).catch(() => {});
      drawDrafts();
    };
    fileInput.addEventListener('change', async () => {
      const files = [...fileInput.files];
      fileInput.value = '';
      for (const f of files) {
        if (draft.pictures.length >= 4) {
          message('A post can have at most 4 pictures.');
          break;
        }
        if (f.size > 8 * 1024 * 1024) {
          message(`${f.name} is larger than 8 MiB: choose a smaller picture.`);
          continue;
        }
        const d = { url: URL.createObjectURL(f), id: 0 };
        draft.pictures.push(d);
        drawDrafts();
        ++draft.busy;
        try {
          const res = await fetch('/api/v1/pictures', { method: 'POST',
            headers: { Authorization: 'Bearer ' + token, 'Content-Type': f.type || 'application/octet-stream' }, body: f });
          let data = {};
          try { data = await res.json(); } catch { /* not JSON */ }
          if (!res.ok) throw new Error((data.error && data.error.message) || `The platform answered ${res.status}`);
          d.id = data.picture.id;
          if (d.gone) api('DELETE', `/api/v1/pictures/${d.id}`).catch(() => {}); // removed while it was checked
        } catch (e) {
          draft.pictures = draft.pictures.filter((x) => x !== d);
          URL.revokeObjectURL(d.url);
          message(e.message);
        } finally {
          --draft.busy;
          drawDrafts();
        }
      }
    });
    draft.clear = () => {
      for (const d of draft.pictures) removeDraft(d);
      text.value = '';
    };
    draft.sent = () => {
      for (const d of draft.pictures) URL.revokeObjectURL(d.url);
      draft.pictures = [];
      text.value = '';
      drawDrafts();
    };
    mentionSuggestions(text, mentionList);
    return draft;
  }

  // Names to mention while typing "@na": friends first, then anyone with that start.
  function mentionSuggestions(text, list) {
    let timer = 0;
    let choice = 0;
    const typed = () => {
      const m = /(^|[^A-Za-z0-9_@])@([A-Za-z0-9_]{1,20})$/.exec(text.value.slice(0, text.selectionStart));
      return m ? m[2] : null;
    };
    const pick = (who) => {
      const at = text.selectionStart;
      const before = text.value.slice(0, at).replace(/@[A-Za-z0-9_]{1,20}$/, `@${who} `);
      text.value = before + text.value.slice(at);
      text.focus();
      text.setSelectionRange(before.length, before.length);
      list.hidden = true;
    };
    const suggest = async (start) => {
      const lower = start.toLowerCase();
      const friends = (social.friends || []).map((f) => f.username).filter((n) => n.toLowerCase().startsWith(lower));
      let found = [];
      if (start.length >= 2) {
        try { ({ users: found } = await api('GET', '/api/v1/users?search=' + encodeURIComponent(start))); } catch { /* none */ }
      }
      if (typed() !== start) return; // typed on meanwhile
      const names = [...new Set([...friends, ...found.map((u) => u.username)])].filter((n) => !user || n !== user.username).slice(0, 6);
      choice = 0;
      list.replaceChildren(...names.map((n, i) => {
        const b = el('button', { type: 'button', className: 'quiet', role: 'option', onclick: () => pick(n),
          onmousedown: (e) => e.preventDefault() }, '@' + n);
        b.setAttribute('aria-selected', String(i === 0));
        return el('li', null, b);
      }));
      list.hidden = names.length === 0;
    };
    text.addEventListener('input', () => {
      clearTimeout(timer);
      const start = typed();
      if (!start) {
        list.hidden = true;
        return;
      }
      timer = setTimeout(() => suggest(start), 180);
    });
    text.addEventListener('keydown', (e) => {
      if (list.hidden) return;
      const options = [...list.querySelectorAll('button')];
      if (e.key === 'Escape') {
        e.stopPropagation();
        list.hidden = true;
      } else if ((e.key === 'ArrowDown' || e.key === 'ArrowUp') && options.length) {
        e.preventDefault();
        choice = (choice + (e.key === 'ArrowDown' ? 1 : options.length - 1)) % options.length;
        options.forEach((b, i) => b.setAttribute('aria-selected', String(i === choice)));
      } else if ((e.key === 'Enter' || e.key === 'Tab') && options.length) {
        e.preventDefault();
        options[choice].click();
      }
    });
    text.addEventListener('blur', () => setTimeout(() => { if (document.activeElement !== text) list.hidden = true; }, 150));
  }

  async function loadPosts(fresh) {
    const c = shownCommunity;
    const q = new URLSearchParams({ limit: '30' });
    if (!fresh && oldestPost) q.set('before', String(oldestPost));
    const { posts, more, pinned } = await api('GET', `/api/v1/communities/${c.id}/posts?` + q.toString());
    const list = $('posts');
    if (fresh) {
      list.replaceChildren();
      $('pinned').replaceChildren(...(pinned ? [postItem(pinned, false)] : []));
      $('pinned').hidden = !pinned;
    }
    for (const p of posts) {
      if (!p.pinned) list.append(postItem(p, false)); // shown at the top already
    }
    if (posts.length) oldestPost = posts[posts.length - 1].id;
    else if (fresh) oldestPost = 0;
    $('older-posts').hidden = !more;
    $('no-posts').hidden = list.children.length > 0 || !$('pinned').hidden;
  }

  // A post with all its replies (#post=COMMUNITY/POST; a reply's address opens its post there).
  let threadShown = 0;
  let lastReply = 0;
  async function loadPostThread(id, fresh) {
    const c = shownCommunity;
    const q = new URLSearchParams();
    if (!fresh && lastReply) q.set('after', String(lastReply));
    const data = await api('GET', `/api/v1/communities/${c.id}/posts/${id}?` + q.toString());
    const list = $('post-thread');
    if (fresh) {
      list.replaceChildren(postItem(data.post, true));
      list.append(el('li', { className: 'thread-count' }, data.replyCount ? plural(data.replyCount, 'reply', 'replies') : 'No replies yet.'));
    }
    for (const r of data.replies) list.append(postItem(r, true));
    lastReply = data.replies.length ? data.replies[data.replies.length - 1].id : lastReply;
    $('more-post-replies').hidden = !data.more;
    const focus = data.focus && list.querySelector(`[data-post="${data.focus}"]`);
    if (focus) {
      focus.classList.add('focus');
      focus.scrollIntoView({ block: 'center' });
    } else if (data.focus && data.more) {
      await loadPostThread(id, false); // further down
    }
  }

  async function sendPost(draft, replyTo, done) {
    const body = draft.text.value.trim();
    if (draft.busy) {
      message('Wait a moment: the pictures are still being checked.');
      return;
    }
    if (!body && !draft.pictures.length) return;
    await act(async () => {
      const { post } = await api('POST', `/api/v1/communities/${shownCommunity.id}/posts`, {
        body, pictures: draft.pictures.map((d) => d.id), replyTo: replyTo || null,
      });
      draft.sent();
      await done(post);
    });
  }

  // --- Notifications -----------------------------------------------------------------------------

  async function notificationsPage() {
    show('notifications-page');
    message('');
    document.title = 'Notifications';
    try {
      const { notifications } = await api('GET', '/api/v1/me/notifications');
      $('notification-list').replaceChildren(...notifications.map((n) => {
        if (n.group) return groupNotification(n);
        const where = el('a', { href: `#community=${n.community.id}` }, n.community.name);
        const what = n.kind === 'reply' ? [' replied to your post in ', where] : [' mentioned you in ', where];
        return el('li', { className: n.seen ? '' : 'unseen' }, avatar(n.from.avatar),
          el('div', { className: 'grow' },
            el('p', { className: 'notification-head' }, personLink(n.from.username), ...what,
              el('span', { className: 'meta' }, ` · ${when(n.created)}`)),
            n.excerpt ? el('blockquote', null, n.excerpt) : null),
          el('a', { className: 'button secondary small', href: `#post=${n.community.id}/${n.post}` }, 'Open'));
      }));
      $('no-notifications').hidden = notifications.length > 0;
      if (notifications.some((n) => !n.seen)) {
        await api('POST', '/api/v1/me/notifications/seen');
        social.notifications = 0;
        drawNotificationsBadge();
      }
    } catch (e) {
      message(e.message);
    }
  }

  // You were let into a group, given a role in one, or made its owner.
  function groupNotification(n) {
    const where = el('a', { href: `#group=${n.group.id}` }, n.group.name);
    const what = n.kind === 'group_accepted' ? [' let you into ', where]
      : n.kind === 'group_role' ? [` gave you the role ${n.detail || ''} in `, where]
        : n.kind === 'group_owner' ? [' made you the owner of ', where] : [' changed something in ', where];
    return el('li', { className: n.seen ? '' : 'unseen' }, avatar(n.group.emblem),
      el('div', { className: 'grow' },
        el('p', { className: 'notification-head' }, personLink(n.from.username), ...what,
          el('span', { className: 'meta' }, ` \u00b7 ${when(n.created)}`))),
      el('a', { className: 'button secondary small', href: `#group=${n.group.id}` }, 'Open'));
  }

  function drawNotificationsBadge() {
    const n = social.notifications || 0;
    $('notifications-badge').textContent = String(n);
    $('notifications-badge').hidden = n === 0;
    drawMenuBadge();
  }

  function showTab(which) {
    for (const tab of ['posts', 'members', 'requests']) {
      $(`${tab}-panel`).hidden = tab !== which;
      $(`tab-${tab}`).setAttribute('aria-selected', String(tab === which));
    }
    if (which === 'members') act(loadMembers);
    if (which === 'requests') act(loadRequests);
  }

  async function loadRequests() {
    const c = shownCommunity;
    const { requests } = await api('GET', `/api/v1/communities/${c.id}/requests`);
    const answer = (r, accept) => act(async () => {
      await api(accept ? 'POST' : 'DELETE', `/api/v1/communities/${c.id}/requests/${name(r.username)}`);
      notice(accept ? `${r.username} is a member now.` : `You declined ${r.username}.`);
      ({ community: shownCommunity } = await api('GET', `/api/v1/communities/${c.id}`));
      drawCommunity();
      await loadRequests();
    });
    $('request-list').replaceChildren(...requests.map((r) => el('li', null, avatar(r.avatar),
      el('span', { className: 'grow stack' }, personLink(r.username), el('span', { className: 'meta' }, `asked ${when(r.created)}`)),
      button('Accept', () => answer(r, true)),
      button('Decline', () => answer(r, false), 'secondary'))));
    $('no-requests').hidden = requests.length > 0;
  }

  async function loadMembers() {
    const c = shownCommunity;
    const { members, banned } = await api('GET', `/api/v1/communities/${c.id}/members`);
    const mine = isAdmin() ? 'owner' : c.role;
    const list = $('member-list');
    list.replaceChildren();
    for (const m of members) {
      const menu = memberMenu(m, mine);
      list.append(el('li', null, avatar(m.avatar), el('span', { className: 'grow' }, personLink(m.username)),
        m.role !== 'member' ? el('span', { className: 'tag' }, roleText[m.role]) : null, menu));
    }
    $('banned-box').hidden = !banned || banned.length === 0;
    $('banned-list').replaceChildren(...(banned || []).map((b) => el('li', null, avatar(b.avatar),
      el('span', { className: 'grow' }, personLink(b.username)),
      button('Unban', () => act(async () => {
        await api('DELETE', `/api/v1/communities/${c.id}/bans/${name(b.username)}`);
        notice(`${b.username} can join again.`);
        await loadMembers();
      }), 'secondary'))));
  }

  function memberMenu(m, mine) {
    const c = shownCommunity;
    if (!user || m.username === user.username || m.role === 'owner') return null;
    const owner = mine === 'owner';
    if (!owner && !(mine === 'moderator' && m.role === 'member')) return null;
    const menu = el('details', { className: 'menu' }, el('summary', { ariaLabel: 'More' }, '…'));
    const items = el('div', { className: 'menu-items' });
    const setRole = (role, text, done) => items.append(button(text, () => act(async () => {
      await api('PUT', `/api/v1/communities/${c.id}/members/${name(m.username)}/role`, { role });
      notice(done);
      await communityPage(c.id);
    }), 'quiet'));
    if (owner && m.role === 'member') setRole('moderator', 'Make moderator', `${m.username} is a moderator now.`);
    if (owner && m.role === 'moderator') setRole('member', 'Make a member again', `${m.username} is a member again.`);
    if (owner && c.role === 'owner') {
      items.append(button('Make owner…', async () => {
        const { ok } = await ask(`Make ${m.username} the owner?`, 'You become a moderator. Only the new owner can undo this.', 'Make owner');
        if (!ok) return;
        await act(async () => {
          await api('PUT', `/api/v1/communities/${c.id}/members/${name(m.username)}/role`, { role: 'owner' });
          await communityPage(c.id);
        });
      }, 'quiet'));
    }
    const remove = (ban) => async () => {
      const { ok } = await ask(ban ? `Ban ${m.username} from ${c.name}?` : `Remove ${m.username} from ${c.name}?`,
        ban ? 'They are removed and cannot join again until unbanned.' : 'They can join again.', ban ? 'Ban' : 'Remove');
      if (!ok) return;
      await act(async () => {
        await api('DELETE', `/api/v1/communities/${c.id}/members/${name(m.username)}${ban ? '?ban=1' : ''}`);
        await communityPage(c.id);
      });
    };
    items.append(button('Remove…', remove(false), 'quiet'));
    items.append(button('Ban…', remove(true), 'quiet'));
    menu.append(items);
    return menu;
  }

  // --- Avatars (docs/avatars.md): drawn here exactly as the engine draws them -------------------

  const art = { ready: null, catalog: null, atlas: null, items: new Map(), sheets: new Map() };
  const SLOT_NAMES = { skin: 'Skin', face: 'Faces', hair: 'Hair', hat: 'Hats', glasses: 'Glasses', neck: 'Neck',
    back: 'Back', shirt: 'Shirts', pants: 'Pants', shoes: 'Shoes' };
  const SLOT_ONE = { face: 'Face', hair: 'Hair', hat: 'Hat', glasses: 'Glasses', neck: 'Neck', back: 'Back',
    shirt: 'Shirt', pants: 'Pants', shoes: 'Shoes' };

  function loadArt() {
    if (!art.ready) {
      art.ready = (async () => {
        const [catalog, atlas] = await Promise.all([
          fetch('/play/avatar/catalog.json').then((r) => r.json()),
          new Promise((resolve, reject) => {
            const img = new Image();
            img.onload = () => resolve(img);
            img.onerror = () => reject(new Error('Could not load the avatar pictures'));
            img.src = '/play/avatar/atlas.png';
          }),
        ]);
        art.catalog = catalog;
        art.atlas = atlas;
        for (const item of catalog.items) art.items.set(item.id, item);
      })();
      art.ready.catch(() => { art.ready = null; });
    }
    return art.ready;
  }

  // As avatar::parseLook: the skin, then one item per slot (unknown ones dropped).
  function parseLook(text) {
    const look = { skin: 0, items: {} };
    let parts = String(text || '').slice(0, 400).split(';').map((t) => t.trim()).filter(Boolean);
    if (!parts.length) parts = art.catalog.default.split(';');
    parts.forEach((token, i) => {
      if (i === 0 && /^s\d{1,2}$/.test(token)) {
        const n = Number(token.slice(1));
        look.skin = n < art.catalog.skins.length ? n : 0;
      } else if (art.items.has(token)) {
        look.items[art.items.get(token).slot] = token;
      }
    });
    return look;
  }

  function lookText(look) {
    return ['s' + look.skin, ...art.catalog.slots.filter((slot) => look.items[slot]).map((slot) => look.items[slot])].join(';');
  }

  // The look's sheet: back passes in draw order, then the front passes, then the outline.
  function sheetFor(look) {
    const key = lookText(look);
    if (art.sheets.has(key)) return art.sheets.get(key);
    const cat = art.catalog;
    const [cw, ch] = cat.cell;
    const w = cw * cat.sheet[0];
    const h = ch * cat.sheet[1];
    const canvas = el('canvas', { width: w, height: h });
    const ctx = canvas.getContext('2d', { willReadFrequently: true });
    const draw = (index) => {
      const sx = (index % cat.atlasColumns) * w;
      const sy = Math.floor(index / cat.atlasColumns) * h;
      ctx.drawImage(art.atlas, sx, sy, w, h, 0, 0, w, h);
    };
    const fronts = [];
    const skin = cat.skins[look.skin] || cat.skins[0];
    for (const slot of cat.drawOrder) {
      if (slot === 'body') {
        draw(skin.sheet);
        fronts.push(skin.front);
        continue;
      }
      const item = art.items.get(look.items[slot]);
      if (!item) continue;
      draw(item.sheet);
      if (item.front !== undefined) fronts.push(item.front);
    }
    fronts.forEach(draw);
    const image = ctx.getImageData(0, 0, w, h);
    const px = image.data;
    const src = new Uint8ClampedArray(px);
    const o = cat.outline.replace('#', '');
    const oc = [0, 2, 4].map((i) => parseInt(o.slice(i, i + 2), 16));
    const opaque = (x, y) => src[(y * w + x) * 4 + 3] !== 0;
    for (let y = 0; y < h; ++y) {
      for (let x = 0; x < w; ++x) {
        if (opaque(x, y)) continue;
        const cx = x % cw;
        const cy = y % ch;
        if ((cx > 0 && opaque(x - 1, y)) || (cx + 1 < cw && opaque(x + 1, y)) ||
            (cy > 0 && opaque(x, y - 1)) || (cy + 1 < ch && opaque(x, y + 1))) {
          const i = (y * w + x) * 4;
          px[i] = oc[0]; px[i + 1] = oc[1]; px[i + 2] = oc[2]; px[i + 3] = 255;
        }
      }
    }
    ctx.putImageData(image, 0, 0);
    if (art.sheets.size > 200) art.sheets.clear();
    art.sheets.set(key, canvas);
    return canvas;
  }

  // As avatar::frameRect: pose 0 standing, 1 walking, 2 jumping, 3 falling.
  const DIRECTIONS = ['right', 'down', 'left', 'up'];
  function frameRect(pose, facing, frame) {
    const side = facing === 'right' || facing === 'left';
    let row;
    let count;
    if (side) [row, count] = [[0, 2], [1, 4], [2, 1], [2, 1]][pose];
    else if (facing === 'down') [row, count] = pose === 1 ? [4, 4] : [3, pose === 0 ? 2 : 1];
    else [row, count] = pose === 1 ? [6, 4] : [5, pose === 0 ? 2 : 1];
    let column = ((frame % count) + count) % count;
    if (side && pose === 3) column = 1;
    return { x: column * 24, y: row * 32 };
  }

  function drawFigure(canvas, look, pose, facing, frame) {
    const scale = canvas.width / 24;
    const ctx = canvas.getContext('2d');
    ctx.imageSmoothingEnabled = false;
    ctx.clearRect(0, 0, canvas.width, canvas.height);
    const r = frameRect(pose, facing, frame);
    ctx.save();
    if (facing === 'left') {
      ctx.translate(canvas.width, 0);
      ctx.scale(-1, 1);
    }
    ctx.drawImage(sheetFor(look), r.x, r.y, 24, 32, 0, 0, 24 * scale, 32 * scale);
    ctx.restore();
  }

  // A still figure (front, standing).
  async function figure(text, { scale = 3, facing = 'down' } = {}) {
    await loadArt();
    const canvas = el('canvas', { width: 24 * scale, height: 32 * scale, className: 'figure-canvas' });
    canvas.setAttribute('role', 'img');
    canvas.setAttribute('aria-label', 'Avatar');
    drawFigure(canvas, typeof text === 'string' ? parseLook(text) : text, 0, facing, 0);
    return canvas;
  }

  // A figure that walks and turns (the avatar page, the item window).
  function animatedFigure(box, scale) {
    const canvas = el('canvas', { width: 24 * scale, height: 32 * scale, className: 'figure-canvas' });
    box.replaceChildren(canvas);
    const state = { look: null, facing: 'down', walking: true, started: performance.now(), stop: false };
    const step = (t) => {
      if (state.stop || !canvas.isConnected) return;
      if (state.look) {
        const seconds = (t - state.started) / 1000;
        const pose = state.walking ? 1 : 0;
        const frame = Math.floor(seconds * (state.walking ? 8 : 2));
        drawFigure(canvas, state.look, pose, state.facing, frame);
      }
      requestAnimationFrame(step);
    };
    requestAnimationFrame(step);
    return state;
  }

  // --- Your avatar -------------------------------------------------------------------------

  let wearing = null;     // the look being edited
  let savedLook = '';     // as on the platform
  let ownedItems = new Set();
  let wardrobeSlot = 'hat';
  let editorFigure = null;

  async function loadMyAvatar() {
    await loadArt();
    const data = await api('GET', '/api/v1/me/avatar');
    savedLook = data.look;
    ownedItems = new Set(data.owned);
    return data;
  }

  async function avatarPage() {
    show('avatar-page');
    message('');
    document.title = 'Your avatar';
    await act(async () => {
      await loadMyAvatar();
      wearing = parseLook(savedLook);
      editorFigure = animatedFigure($('avatar-preview'), 7);
      editorFigure.look = wearing;
      drawWardrobe();
    });
  }

  function avatarChanged() {
    const changed = lookText(wearing) !== lookText(parseLook(savedLook));
    $('avatar-save').disabled = !changed;
    $('avatar-undo').disabled = !changed;
    $('avatar-state').textContent = changed ? 'Not saved yet.' : 'Saved: this is how you look in games.';
    editorFigure.look = wearing;
  }

  function drawWardrobe() {
    const tabs = $('wardrobe-slots');
    tabs.replaceChildren(...['skin', ...art.catalog.slots].map((slot) => {
      const b = el('button', { type: 'button', className: 'chip', dataset: { slot } }, SLOT_NAMES[slot]);
      b.setAttribute('aria-pressed', String(slot === wardrobeSlot));
      b.addEventListener('click', () => { wardrobeSlot = slot; drawWardrobe(); });
      return b;
    }));
    const box = $('wardrobe');
    box.replaceChildren();
    if (wardrobeSlot === 'skin') {
      art.catalog.skins.forEach((skin) => {
        const b = el('button', { type: 'button', className: 'tile skin' + (wearing.skin === skin.id ? ' chosen' : ''), title: skin.name },
          el('span', { className: 'swatch', style: `background:${skin.color}` }), el('span', { className: 'tile-name' }, skin.name));
        b.addEventListener('click', () => { wearing.skin = skin.id; drawWardrobe(); avatarChanged(); });
        box.append(b);
      });
      $('wardrobe-empty').hidden = true;
      avatarChanged();
      return;
    }
    const mine = art.catalog.items.filter((item) => item.slot === wardrobeSlot && ownedItems.has(item.id));
    const worn = wearing.items[wardrobeSlot];
    if (worn || mine.length) {
      const none = el('button', { type: 'button', className: 'tile none' + (!worn ? ' chosen' : '') },
        el('span', { className: 'tile-none' }, '\u2715'), el('span', { className: 'tile-name' }, 'None'));
      none.addEventListener('click', () => { delete wearing.items[wardrobeSlot]; drawWardrobe(); avatarChanged(); });
      box.append(none);
    }
    for (const item of mine) {
      const tile = el('button', { type: 'button', className: 'tile' + (worn === item.id ? ' chosen' : ''), title: item.name });
      const trial = { skin: wearing.skin, items: { ...wearing.items, [item.slot]: item.id } };
      figure(trial, { scale: 2 }).then((f) => tile.prepend(f)).catch(() => {});
      tile.append(el('span', { className: 'tile-name' }, item.name));
      tile.addEventListener('click', () => {
        if (wearing.items[item.slot] === item.id) delete wearing.items[item.slot];
        else wearing.items[item.slot] = item.id;
        drawWardrobe();
        avatarChanged();
      });
      box.append(tile);
    }
    const empty = mine.length === 0;
    $('wardrobe-empty').hidden = !empty;
    $('wardrobe-empty').replaceChildren(empty ? 'Nothing here yet: ' : '', empty ? el('a', { href: '#items' }, 'get some in the Catalog') : '', empty ? '.' : '');
    avatarChanged();
  }

  async function saveAvatar() {
    await act(async () => {
      const { look } = await api('PUT', '/api/v1/me/avatar', { look: lookText(wearing) });
      savedLook = look;
      wearing = parseLook(look);
      avatarChanged();
      notice('Saved. Games you join from now on show you like this.');
    });
  }

  // --- The catalog -------------------------------------------------------------------------

  let shop = null; // { items, balance }
  let itemSlot = '';
  let openItem = null;
  let itemFigure = null;

  async function loadShop() {
    await loadArt();
    shop = await api('GET', '/api/v1/catalog');
    if (user) {
      const data = await loadMyAvatar();
      ownedItems = new Set(data.owned);
    }
  }

  async function itemsPage(itemId) {
    show('items-page');
    message('');
    document.title = 'Catalog';
    await act(async () => {
      await loadShop();
      drawItems();
      if (itemId) openItemDialog(itemId);
    });
  }

  function myLookFor(item) {
    const base = parseLook(user ? savedLook : '');
    return { skin: base.skin, items: { ...base.items, [item.slot]: item.id } };
  }

  function drawItems() {
    const chips = $('item-slots');
    chips.replaceChildren(...['', ...art.catalog.slots].map((slot) => {
      const b = el('button', { type: 'button', className: 'chip' }, slot ? SLOT_NAMES[slot] : 'All');
      b.setAttribute('aria-pressed', String(slot === itemSlot));
      b.addEventListener('click', () => { itemSlot = slot; drawItems(); });
      return b;
    }));
    const words = $('item-search').value.trim().toLowerCase();
    const order = $('item-sort').value;
    let items = shop.items.filter((i) => (!itemSlot || i.slot === itemSlot) && (!words || i.name.toLowerCase().includes(words)));
    if (order === 'cheap') items = [...items].sort((a, b) => a.price - b.price);
    else if (order === 'dear') items = [...items].sort((a, b) => b.price - a.price);
    else if (order === 'name') items = [...items].sort((a, b) => a.name.localeCompare(b.name));
    const list = $('item-list');
    list.replaceChildren(...items.map((item) => itemTile(item)));
    $('no-items').hidden = items.length > 0;
  }

  function openItemDialog(id) {
    const item = shop && shop.items.find((i) => i.id === id);
    if (!item) return;
    openItem = item;
    $('item-name').textContent = item.name;
    $('item-kind').textContent = SLOT_ONE[item.slot] + (item.starter ? ' · everyone has it' : '');
    $('item-description').textContent = item.description;
    $('item-price').textContent = item.price === 0 ? 'Free' : `${item.price} Pixels`;
    const owned = user && ownedItems.has(item.id);
    const balance = shop.balance ?? 0;
    $('item-buy').hidden = owned;
    $('item-buy').textContent = item.price === 0 ? 'Get it' : 'Buy';
    $('item-buy').disabled = user ? balance < item.price : false;
    $('item-wear').hidden = !owned;
    $('item-note').textContent = !user ? 'Log in to buy it.'
      : owned ? 'You have it.'
        : balance < item.price ? `You have ${balance} Pixels: ${item.price - balance} short.` : `You have ${balance} Pixels.`;
    if (!$('item-dialog').open) $('item-dialog').showModal();
    if (itemFigure) itemFigure.stop = true;
    itemFigure = animatedFigure($('item-preview'), 5);
    itemFigure.look = myLookFor(item);
    itemFigure.turning = setInterval(() => {
      if (!$('item-dialog').open) return;
      itemFigure.facing = DIRECTIONS[(DIRECTIONS.indexOf(itemFigure.facing) + 1) % 4];
    }, 1500);
  }

  function closeItemDialog() {
    if (itemFigure) {
      itemFigure.stop = true;
      clearInterval(itemFigure.turning);
    }
    if ($('item-dialog').open) $('item-dialog').close();
    if (/^#item=/.test(location.hash)) history.replaceState(null, '', location.pathname + location.search + '#items');
  }

  async function buyItem() {
    const item = openItem;
    if (!item) return;
    if (!user) {
      closeItemDialog();
      needLogin(`#item=${item.id}`);
      return;
    }
    $('item-dialog').close();
    const left = (shop.balance ?? 0) - item.price;
    const { ok } = await ask(item.price === 0 ? `Get ${item.name}?` : `Buy ${item.name} for ${item.price} Pixels?`,
      item.price === 0 ? 'It is free.' : `You will have ${left} Pixels left.`, item.price === 0 ? 'Get it' : 'Buy',
      false, true);
    if (!ok) {
      openItemDialog(item.id);
      return;
    }
    await act(async () => {
      const data = await api('POST', `/api/v1/catalog/${item.id}/buy`);
      shop.balance = data.balance;
      ownedItems.add(item.id);
      setBalance(data.balance);
      drawItems();
      notice(`${item.name} is yours. Wear it from here or on the Avatar page.`);
      openItemDialog(item.id);
    });
  }

  async function wearItem() {
    const item = openItem;
    await act(async () => {
      const look = myLookFor(item);
      const data = await api('PUT', '/api/v1/me/avatar', { look: lookText(look) });
      savedLook = data.look;
      closeItemDialog();
      drawItems();
      notice(`You are wearing ${item.name}.`);
    });
  }

  // --- Pixels ------------------------------------------------------------------------------

  function setBalance(n) {
    $('pixels-balance').textContent = Number(n).toLocaleString('en');
  }

  async function refreshBalance() {
    if (!user) return null;
    const wallet = await api('GET', '/api/v1/me/pixels');
    setBalance(wallet.balance);
    return wallet;
  }

  const KINDS = { welcome: 'Welcome gift', daily: 'Daily reward', purchase: 'Bought', gift: 'From the administrators',
    taken: 'Taken by the administrators', plus: 'Pixels+', pack: 'Pixel pack', game: 'Bought a game',
    pass: 'Bought a pass', product: 'Bought in a game', sale: 'Sold' };

  async function pixelsPage() {
    show('pixels-page');
    message('');
    document.title = 'Pixels';
    await act(async () => {
      const [wallet, { packs, store: shopState }] = await Promise.all([refreshBalance(), api('GET', '/api/v1/pixel-packs')]);
      drawWallet(wallet);
      $('store-test').hidden = shopState !== 'test';
      $('store-closed').hidden = shopState === 'test';
      $('packs').replaceChildren(...packs.map((pk) => {
        const b = button(shopState === 'test' ? 'Get it free' : 'At the launch', () => act(async () => {
          const summary = await api('POST', `/api/v1/pixel-packs/${pk.id}/buy`);
          setBalance(summary.balance);
          drawWallet(summary);
          notice(`+${Number(pk.pixels).toLocaleString('en')} Pixels. You have ${Number(summary.balance).toLocaleString('en')} now.`);
        }), shopState === 'test' ? '' : 'secondary');
        b.disabled = shopState !== 'test';
        return el('li', { className: 'pack', dataset: { pack: pk.id } },
          el('span', { className: 'pack-coins', ariaHidden: 'true' }, ...Array.from({ length: Math.min(5, packs.indexOf(pk) + 1) },
            () => el('span', { className: 'pixel-icon big' }))),
          el('strong', { className: 'pack-amount' }, Number(pk.pixels).toLocaleString('en')),
          el('span', { className: 'meta' }, pk.name), b);
      }));
    });
  }

  function drawWallet(wallet) {
    $('wallet-balance').textContent = Number(wallet.balance).toLocaleString('en');
    $('claim-daily').hidden = !wallet.canClaimDaily;
    $('claim-daily').textContent = `Get today's ${wallet.daily} Pixels`;
    $('daily-state').textContent = wallet.daily <= 0 ? '' : wallet.canClaimDaily ? '' :
      `You have had today's ${wallet.daily} Pixels. Come back tomorrow for more.`;
    const tier = wallet.plus ? wallet.plus.tier : 0;
    drawMembership(tier);
    $('plus-tip').hidden = !!tier;
  }

  // An account's Pixels history, for administrators (Moderation).
  function drawHistory(transactions) {
    $('pixel-history').replaceChildren(...transactions.map((t) => el('tr', null,
      el('td', null, when(t.created)),
      el('td', null, ['purchase', 'game', 'pass', 'product', 'sale'].includes(t.kind) ? t.detail : (KINDS[t.kind] || t.kind) +
        (t.detail && !['welcome', 'daily', 'purchase'].includes(t.kind) && t.detail !== KINDS[t.kind] ? `: ${t.detail}` : '') +
        (t.by ? ` (${t.by})` : '')),
      el('td', { className: 'num ' + (t.amount > 0 ? 'plus' : 'minus') }, (t.amount > 0 ? '+' : '') + t.amount),
      el('td', { className: 'num' }, String(t.balance)))));
  }

  async function lookUpPixels() {
    const who = $('lookup-name').value.trim();
    if (!who) return;
    await act(async () => {
      const w = await api('GET', `/api/v1/admin/users/${name(who)}/pixels`);
      $('lookup-result').hidden = false;
      $('lookup-summary').replaceChildren(personLink(w.username), ` has ${Number(w.balance).toLocaleString('en')} Pixels` +
        (w.plus && w.plus.tier ? ` and ${w.plus.name}` : '') + '. The last 50 changes:');
      drawHistory(w.transactions);
    });
  }

  async function claimDaily() {
    await act(async () => {
      const wallet = await api('POST', '/api/v1/me/pixels/daily');
      setBalance(wallet.balance);
      drawWallet(wallet);
      $('home-daily').hidden = true;
      notice(`+${wallet.daily} Pixels. See you tomorrow!`);
    });
  }


  // --- Search (the box at the top: one word, five places to look) ------------------------------

  const FIND_PLACES = [['games', 'Games', 'games'], ['people', 'People', 'people'], ['catalog', 'Catalog', 'catalog'],
    ['communities', 'Communities', 'communities'], ['groups', 'Groups', 'groups']];
  let findChoice = 0;

  function drawFindMenu() {
    const words = $('find').value.trim();
    const menu = $('find-menu');
    menu.hidden = !words;
    $('find').setAttribute('aria-expanded', String(!!words));
    if (!words) return;
    menu.replaceChildren(...FIND_PLACES.map(([kind, label, iconName], i) => {
      const item = el('li', { role: 'option', className: i === findChoice ? 'active' : '', id: `find-${kind}` },
        icon(iconName), el('strong', null, words), el('span', { className: 'meta' }, ` in ${label}`));
      item.setAttribute('aria-selected', String(i === findChoice));
      item.addEventListener('mousedown', (e) => {
        e.preventDefault(); // before the box loses focus
        find(kind);
      });
      return item;
    }));
    $('find').setAttribute('aria-activedescendant', `find-${FIND_PLACES[findChoice][0]}`);
    // On a short screen (a phone held sideways) the list scrolls, ending above the home bar.
    menu.style.maxHeight = '';
    const room = Math.floor(window.innerHeight - bottomInset() - 8 - menu.getBoundingClientRect().top);
    if (menu.getBoundingClientRect().height > room) menu.style.maxHeight = `${Math.max(96, room)}px`;
    const active = menu.querySelector('li.active');
    if (active) active.scrollIntoView({ block: 'nearest' });
  }

  function find(kind) {
    const words = $('find').value.trim();
    if (!words) return;
    $('find-menu').hidden = true;
    $('find').blur();
    go(`#search=${kind}/${encodeURIComponent(words)}`);
  }

  function findKey(e) {
    if ($('find-menu').hidden && e.key !== 'Enter') return;
    if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
      e.preventDefault();
      findChoice = (findChoice + (e.key === 'ArrowDown' ? 1 : FIND_PLACES.length - 1)) % FIND_PLACES.length;
      drawFindMenu();
    } else if (e.key === 'Enter') {
      e.preventDefault();
      find(FIND_PLACES[findChoice][0]);
    } else if (e.key === 'Escape') {
      $('find-menu').hidden = true;
    }
  }

  let searchCount = 0; // only the latest search's results are shown
  async function searchPage(kind, words) {
    const mine = ++searchCount;
    show('search-page');
    message('');
    document.title = `${words} · Search`;
    $('find').value = words;
    $('search-title').textContent = `Results for “${words}”`;
    for (const tab of document.querySelectorAll('#search-tabs button')) {
      tab.setAttribute('aria-selected', String(tab.dataset.in === kind));
      tab.onclick = () => go(`#search=${tab.dataset.in}/${encodeURIComponent(words)}`);
    }
    const list = $('search-results');
    list.replaceChildren();
    list.className = kind === 'games' ? 'cards' : kind === 'catalog' ? 'tiles shop' : 'people wide';
    $('no-results').hidden = true;
    const q = encodeURIComponent(words);
    try {
      let items = [];
      if (kind === 'games') {
        const { games } = await api('GET', `/api/v1/games?search=${q}&limit=50`);
        items = games.filter((g) => g.latestVersion).map(gameCard);
      } else if (kind === 'people') {
        if (words.length >= 2) {
          const { users } = await api('GET', `/api/v1/users?search=${q}`);
          items = users.map((u) => el('li', null, avatar(u.avatar, true), el('span', { className: 'grow' }, personLink(u.username))));
        }
      } else if (kind === 'catalog') {
        await loadShop();
        const lower = words.toLowerCase();
        items = shop.items.filter((i) => i.name.toLowerCase().includes(lower) || SLOT_ONE[i.slot].toLowerCase() === lower)
          .map((item) => itemTile(item));
      } else if (kind === 'groups') {
        const { groups } = await api('GET', `/api/v1/groups?search=${q}&limit=50`);
        items = groups.map((g) => groupItem(g));
      } else {
        const { communities } = await api('GET', `/api/v1/communities?search=${q}&limit=50`);
        items = communities.map((c) => communityItem(c));
      }
      if (shown !== 'search-page' || mine !== searchCount) return;
      list.replaceChildren(...items);
      $('no-results').hidden = items.length > 0;
      $('no-results').textContent = kind === 'people' && words.length < 2 ? 'Type at least two letters of a name.'
        : `Nothing found in ${FIND_PLACES.find((f) => f[0] === kind)[1]}. Try another word or another tab.`;
    } catch (e) {
      message(e.message);
    }
  }

  // An item as a tile that opens its window (the catalog, search, the inventory).
  function itemTile(item, { owned: showOwned } = {}) {
    const owned = user && ownedItems.has(item.id);
    const card = el('a', { href: `#item=${item.id}`, className: 'tile item', dataset: { item: item.id } });
    figure(myLookFor(item), { scale: 3 }).then((f) => card.prepend(f)).catch(() => {});
    card.append(el('span', { className: 'tile-name' }, item.name),
      showOwned ? el('span', { className: 'meta' }, SLOT_ONE[item.slot])
        : el('span', { className: 'price' + (owned ? ' owned' : '') },
          ...(owned ? ['Yours'] : item.price === 0 ? ['Free'] : [el('span', { className: 'pixel-icon', ariaHidden: 'true' }), ' ' + item.price])));
    card.addEventListener('click', (e) => {
      e.preventDefault();
      openItemDialog(item.id);
    });
    return el('li', null, card);
  }

  // --- Messages (between friends) ----------------------------------------------------------------

  let messagesWith = '';
  let oldestMessage = 0;

  async function messagesPage(who) {
    show('messages-page');
    message('');
    document.title = who ? `${who} · Messages` : 'Messages';
    messagesWith = who;
    oldestMessage = 0;
    $('inbox').classList.toggle('reading', !!who);
    $('thread').replaceChildren();
    $('message-body').value = '';
    await act(async () => {
      await refreshMessages(true);
      if (who) $('message-body').focus();
    });
  }

  // The list of conversations and, when one is open, its newest messages.
  async function refreshMessages(fresh) {
    const { conversations } = await api('GET', '/api/v1/messages');
    if (shown !== 'messages-page') return;
    $('conversation-list').replaceChildren(...conversations.map((c) => {
      const link = el('a', { href: `#messages=${name(c.username)}`, className: 'open' + (c.username === messagesWith ? ' current' : '') },
        el('span', { className: 'figure-box small' }),
        el('span', { className: 'grow stack' },
          el('span', { className: 'name' }, c.username, plusBadge(c.plus)),
          el('span', { className: 'meta excerpt' }, (c.last.mine ? 'You: ' : '') + c.last.body)),
        el('span', { className: 'stack end' }, el('span', { className: 'meta' }, when(c.last.created)),
          c.unread ? el('span', { className: 'badge' }, String(c.unread)) : null));
      figure(c.look, { scale: 1 }).then((f) => link.firstChild.replaceChildren(f)).catch(() => {});
      return el('li', { dataset: { user: c.username } }, link);
    }));
    $('no-conversations').hidden = conversations.length > 0;
    const talking = new Set(conversations.map((c) => c.username));
    const friends = social.friends.filter((f) => !talking.has(f.username));
    $('message-friends').replaceChildren(...friends.map((f) => el('li', null,
      el('a', { href: `#messages=${name(f.username)}`, className: 'chip' }, avatar(f.avatar), ' ', f.username))));
    $('no-message-friends').hidden = social.friends.length > 0;
    $('message-friends').previousElementSibling.hidden = friends.length === 0;
    $('thread-none').hidden = !!messagesWith;
    $('message-form').hidden = !messagesWith;
    if (!messagesWith) {
      $('thread-with').replaceChildren();
      $('older-messages').hidden = true;
      $('thread-empty').hidden = true;
      $('message-cannot').hidden = true;
      return;
    }
    await loadThread(fresh !== false);
    if (fresh !== false) refreshSocial().catch(() => {}); // read now: the badge goes down
  }

  async function loadThread(fresh) {
    const q = new URLSearchParams({ limit: '30' });
    if (!fresh && oldestMessage) q.set('before', String(oldestMessage));
    const data = await api('GET', `/api/v1/messages/${name(messagesWith)}?` + q.toString());
    const w = data.with;
    $('thread-with').href = `#user=${name(w.username)}`;
    $('thread-with').replaceChildren(avatar(w.avatar), ' ', w.username, plusBadge(w.plus));
    const list = $('thread');
    const items = data.messages.slice().reverse().map(messageItem);
    if (fresh) list.replaceChildren(...items);
    else list.prepend(...items);
    if (data.messages.length) oldestMessage = data.messages[data.messages.length - 1].id;
    $('older-messages').hidden = !data.more;
    $('thread-empty').hidden = list.children.length > 0;
    $('message-form').hidden = !w.canMessage;
    $('message-cannot').hidden = !!w.canMessage;
    $('message-cannot').textContent = w.why ? `${w.why}.` : '';
    if (fresh) list.lastElementChild && list.lastElementChild.scrollIntoView({ block: 'nearest' });
  }

  function messageItem(m) {
    const item = el('li', { className: m.mine ? 'mine' : 'theirs', dataset: { message: String(m.id) } },
      el('p', { className: 'bubble' }, m.body),
      el('span', { className: 'meta', title: new Date(m.created * 1000).toLocaleString() }, when(m.created)));
    if (!m.mine) {
      item.append(button('Report…', () => openReport('Report a message', `/api/v1/messages/${m.id}/reports`,
        `What is wrong with ${messagesWith}'s message? A moderator of the website reads every report.`), 'quiet small'));
    }
    return item;
  }

  async function sendMessage() {
    const body = $('message-body').value.trim();
    if (!body || !messagesWith) return;
    await act(async () => {
      await api('POST', `/api/v1/messages/${name(messagesWith)}`, { body });
      $('message-body').value = '';
      await refreshMessages(true);
    });
  }

  // --- Inventory ---------------------------------------------------------------------------------

  let inventorySlot = '';
  async function inventoryPage() {
    show('inventory-page');
    message('');
    document.title = 'Inventory';
    await act(async () => {
      await loadShop();
      drawInventory();
    });
  }

  function drawInventory() {
    const mine = shop.items.filter((i) => ownedItems.has(i.id));
    $('inventory-count').textContent = `You have ${plural(mine.length, 'thing', 'things')} to wear` +
      ` (${mine.filter((i) => !i.starter).length} bought, ${mine.filter((i) => i.starter).length} everyone has).`;
    $('inventory-slots').replaceChildren(...['', ...art.catalog.slots].map((slot) => {
      const n = mine.filter((i) => !slot || i.slot === slot).length;
      const b = el('button', { type: 'button', className: 'chip' }, `${slot ? SLOT_NAMES[slot] : 'All'} ${n}`);
      b.setAttribute('aria-pressed', String(slot === inventorySlot));
      b.disabled = n === 0;
      b.addEventListener('click', () => { inventorySlot = slot; drawInventory(); });
      return b;
    }));
    $('inventory-list').replaceChildren(...mine.filter((i) => !inventorySlot || i.slot === inventorySlot)
      .map((item) => itemTile(item, { owned: true })));
  }

  // --- Creations (docs/store.md#creations) ------------------------------------------------------

  async function creationsPage() {
    show('creations-page');
    message('');
    document.title = 'Creations';
    await act(async () => {
      const data = await api('GET', '/api/v1/me/creations');
      $('creations-share').textContent = String(data.share);
      $('creations-earned').textContent = Number(data.earned).toLocaleString('en');
      $('creations-sales').textContent = Number(data.sales).toLocaleString('en');
      $('creations-games').textContent = String(data.games.length);
      $('creations-none').hidden = data.games.length > 0;
      $('creations-games-box').hidden = data.games.length === 0;
      $('creations-list').replaceChildren(...data.games.map((g) => el('tr', { dataset: { game: String(g.id) } },
        el('td', null, el('a', { href: `#game=${g.id}` }, g.title),
          g.products.length ? el('span', { className: 'meta' }, ` · sells ${plural(g.products.length, 'thing', 'things')}`) : null,
          g.published ? null : el('span', { className: 'meta' }, ' · not published')),
        el('td', { className: 'num' }, g.price ? String(g.price) : 'Free'),
        el('td', { className: 'num' }, String(g.copies)),
        el('td', { className: 'num' }, String(g.items)),
        el('td', { className: 'num plus' }, Number(g.earned).toLocaleString('en')))));
      $('creations-no-sales').hidden = data.recent.length > 0;
      $('creations-recent-box').hidden = data.recent.length === 0;
      $('creations-recent').replaceChildren(...data.recent.map((s) => el('tr', null,
        el('td', null, when(s.created)),
        el('td', null, s.kind === 'game' ? `${s.game}` : `${s.name} in ${s.game}`,
          el('span', { className: 'meta' }, s.kind === 'game' ? ' (the game)' : s.kind === 'pass' ? ' (pass)' : '')),
        el('td', null, s.buyer ? personLink(s.buyer) : 'A deleted account'),
        el('td', { className: 'num' }, String(s.price)),
        el('td', { className: 'num plus' }, '+' + s.earned))));
    });
  }

  // --- Pixels+ -----------------------------------------------------------------------------------

  async function plusPage() {
    show('plus-page');
    message('');
    document.title = 'Pixels+';
    await act(async () => {
      const data = await api('GET', '/api/v1/me/plus');
      drawPlus(data);
    });
  }

  function drawPlus(data) {
    const mine = data.plus;
    $('plus-current').hidden = !mine.tier;
    if (mine.tier) {
      $('plus-current').replaceChildren(plusBadge(mine.tier), ` You have ${mine.name}. Next month's Pixels: ${day(mine.until)}.`);
    }
    $('plus-test').hidden = data.store !== 'test';
    $('plus-closed').hidden = data.store === 'test';
    drawMembership(mine.tier);
    $('plus-tiers').replaceChildren(...data.tiers.map((t) => {
      const current = t.id === mine.tier;
      const action = current
        ? button('Leave Pixels+', async () => {
          const { ok } = await ask(`Leave ${t.name}?`, 'You keep the Pixels you got. Your daily reward goes back to normal.', 'Leave');
          if (!ok) return;
          await act(async () => {
            const summary = await api('DELETE', '/api/v1/me/plus');
            setBalance(summary.balance);
            notice(`You left ${t.name}.`);
            drawPlus(await api('GET', '/api/v1/me/plus'));
          });
        }, 'secondary')
        : button(mine.tier ? `Switch to ${t.name}` : `Get ${t.name}`, () => act(async () => {
          const before = Number($('pixels-balance').textContent.replace(/,/g, ''));
          const summary = await api('POST', '/api/v1/me/plus', { tier: t.id });
          setBalance(summary.balance);
          const got = summary.balance - before;
          notice(`You have ${t.name} now${got > 0 ? `: +${got} Pixels` : ''}. Thank you!`);
          drawPlus(await api('GET', '/api/v1/me/plus'));
        }));
      action.disabled = data.store !== 'test' && !current;
      return el('li', { className: 'plan' + (current ? ' current' : ''), dataset: { tier: String(t.id) } },
        el('h2', null, t.name, current ? el('span', { className: 'tag good' }, 'Yours') : null),
        el('p', { className: 'plan-pixels' }, el('span', { className: 'pixel-icon big', ariaHidden: 'true' }),
          Number(t.monthly).toLocaleString('en'), el('span', { className: 'meta' }, ' Pixels a month')),
        el('ul', { className: 'perks' },
          el('li', null, `A daily reward of ${t.daily} Pixels (instead of ${t.daily - t.dailyBonus})`),
          el('li', null, 'The ', el('span', { className: 'plus-badge' }, '+'), ' badge next to your name'),
          el('li', null, data.store === 'test' ? 'Free while testing' : 'Comes at the launch')),
        action);
    }));
  }

  // --- Moderation (administrators) -----------------------------------------------------------------

  async function reportCounts() {
    if (!isAdmin()) return;
    const [a, b, c] = await Promise.all([api('GET', '/api/v1/admin/content-reports'), api('GET', '/api/v1/admin/reports'),
      api('GET', '/api/v1/admin/user-reports')]);
    const n = a.reports.length + b.reports.length + c.reports.length;
    $('reports-badge').textContent = String(n);
    $('reports-badge').hidden = n === 0;
    drawMenuBadge();
    return { content: a.reports, games: b.reports, people: c.reports };
  }

  // The pictures a report about a post kept (shown to administrators even after the post is gone).
  function reportPictures(x) {
    const box = el('div', { className: `post-pictures n${Math.min(x.pictures, 4)} report-pictures` });
    for (let i = 0; i < x.pictures; ++i) {
      const img = el('img', { alt: `Picture ${i + 1} in the reported post` });
      fetch(`/api/v1/admin/content-reports/${x.id}/pictures/${i}`, { headers: { Authorization: 'Bearer ' + token } })
        .then((res) => (res.ok ? res.blob() : null))
        .then((blob) => { if (blob) img.src = URL.createObjectURL(blob); })
        .catch(() => {});
      box.append(el('a', { className: 'post-picture', href: '#moderation', onclick: (e) => {
        e.preventDefault();
        if (img.src) window.open(img.src, '_blank', 'noopener');
      } }, img));
    }
    return box;
  }

  function reportItem(head, reason, excerpt, actions, pictures) {
    return el('li', null,
      el('div', { className: 'report-head' }, ...head),
      el('p', null, el('strong', null, 'Why: '), reason),
      excerpt ? el('blockquote', null, excerpt) : null,
      pictures || null,
      el('div', { className: 'buttons' }, ...actions));
  }

  function resolveButton(text, title, explain, path, action, className) {
    return button(text, async () => {
      const { ok, note } = await ask(title, explain, text, true);
      if (!ok) return;
      await act(async () => {
        await api('POST', path, { action, note });
        notice('Done.');
        await moderationPage();
      });
    }, className || 'secondary');
  }

  async function moderationPage() {
    show('moderation');
    message('');
    document.title = 'Moderation';
    try {
      const r = await reportCounts();
      const content = $('content-reports');
      content.replaceChildren(...r.content.map((x) => {
        const where = x.community ? el('a', { href: `#community=${x.communityId}` }, x.community) : 'a deleted community';
        const group = x.present ? el('a', { href: `#group=${x.targetId}` }, x.group) : 'a deleted group';
        const what = x.kind === 'post' ? ['A post by ', personLink(x.author), ' in ', where]
          : x.kind === 'message' ? ['A message from ', personLink(x.author), ' to ', personLink(x.reporter)]
            : x.kind === 'group' ? ['The group ', group, ' (owner ', personLink(x.author), ')', x.hidden ? ', hidden now' : '']
              : ['The community ', where, ' (owner ', personLink(x.author), ')'];
        const path = `/api/v1/admin/content-reports/${x.id}/resolve`;
        const hides = x.kind === 'community' || x.kind === 'group';
        return reportItem([...what, el('span', { className: 'meta' }, ` · reported by ${x.reporter} ${when(x.created)}`)], x.reason, x.excerpt, [
          resolveButton('Dismiss', 'Dismiss the report?', 'Nothing changes.', path, 'dismiss'),
          x.present ? resolveButton(x.kind === 'post' ? 'Remove the post' : x.kind === 'message' ? 'Remove the message' : `Hide the ${x.kind}`,
            hides ? `Hide the ${x.kind}?` : `Remove the ${x.kind}?`,
            hides ? 'Only administrators see it until you show it again.' : 'It goes for good.', path, 'remove') : null,
          resolveButton(`Ban ${x.author}`, `Ban ${x.author}?`, 'They are logged out, cannot log in, and their games disappear. You can unban them below.',
            path, 'ban_author', 'danger'),
        ].filter(Boolean), x.pictures ? reportPictures(x) : null);
      }));
      $('no-content-reports').hidden = r.content.length > 0;
      const games = $('game-reports');
      games.replaceChildren(...r.games.map((x) => {
        const path = `/api/v1/admin/reports/${x.id}/resolve`;
        return reportItem([el('a', { href: `#game=${x.gameId}` }, x.gameTitle),
          el('span', { className: 'meta' }, ` · reported by ${x.reporter} ${when(x.created)}`)], x.reason, '', [
          resolveButton('Dismiss', 'Dismiss the report?', 'Nothing changes.', path, 'dismiss'),
          resolveButton('Hide the game', 'Hide the game?', 'Only its owner and administrators see it until you show it again.', path, 'hide_game'),
          resolveButton('Ban the owner', 'Ban the game\'s owner?', 'They are logged out, cannot log in, and their games disappear.', path, 'ban_owner', 'danger'),
        ]);
      }));
      $('no-game-reports').hidden = r.games.length > 0;
      const people = $('people-reports');
      people.replaceChildren(...r.people.map((x) => {
        const path = `/api/v1/admin/user-reports/${x.id}/resolve`;
        return reportItem([personLink(x.username), el('span', { className: 'meta' }, ` · reported by ${x.reporter} ${when(x.created)}`)], x.reason, '', [
          resolveButton('Dismiss', 'Dismiss the report?', 'Nothing changes.', path, 'dismiss'),
          resolveButton('Clear their page', 'Clear their bio and portrait?', 'Their bio is emptied and their portrait reset.', path, 'clear_profile'),
          resolveButton(`Ban ${x.username}`, `Ban ${x.username}?`, 'They are logged out, cannot log in, and their games disappear.', path, 'ban', 'danger'),
        ]);
      }));
      $('no-people-reports').hidden = r.people.length > 0;
      const { entries } = await api('GET', '/api/v1/admin/audit?limit=50');
      $('audit-list').replaceChildren(...entries.map((e) => el('li', null,
        el('span', { className: 'meta' }, `${when(e.at)} · `), `${e.actor}: ${e.action.replace(/_/g, ' ')} · ${e.target}`,
        e.detail ? el('span', { className: 'meta' }, ` (${e.detail})`) : null)));
    } catch (e) {
      message(e.message);
    }
  }

  async function grantPixels() {
    const who = $('grant-name').value.trim();
    const amount = Number($('grant-amount').value);
    if (!who || !Number.isInteger(amount) || amount === 0) {
      message('Type a name and a whole number of Pixels (not 0).');
      return;
    }
    await act(async () => {
      const data = await api('POST', `/api/v1/admin/users/${name(who)}/pixels`, { amount, note: $('grant-note').value.trim() });
      notice(`${data.username} has ${data.balance} Pixels now.`);
      $('grant-note').value = '';
      if (user && data.username === user.username) setBalance(data.balance);
      await moderationPage();
    });
  }

  async function setBanned(banned) {
    const who = $('ban-name').value.trim();
    if (!who) return;
    await act(async () => {
      await api('POST', `/api/v1/admin/users/${name(who)}/ban`, { banned, note: $('ban-note').value.trim() });
      notice(banned ? `${who} is banned.` : `${who} is no longer banned.`);
      $('ban-name').value = '';
      $('ban-note').value = '';
      await moderationPage();
    });
  }

  // --- You ---------------------------------------------------------------------------------------

  // Your portrait in the sidebar and in the top bar's account button.
  function setOwnAvatar(avatar) {
    $('who-avatar').className = `avatar av${avatar}`;
    $('me-avatar').className = `avatar av${avatar}`;
  }

  // The search box in the very middle of the top bar: both side columns as wide as the
  // wider side, when the bar has room for that (play.css reads --side).
  function centreSearch() {
    const header = document.querySelector('header');
    const start = document.querySelector('.header-start');
    const end = document.querySelector('.header-end');
    const fit = () => {
      if (getComputedStyle(start).display !== 'flex') {
        header.style.removeProperty('--side');
        return;
      }
      const side = Math.ceil(Math.max(start.getBoundingClientRect().width, end.getBoundingClientRect().width));
      const style = getComputedStyle(header);
      const gap = parseFloat(style.columnGap) || 0;
      const room = header.clientWidth - parseFloat(style.paddingLeft) - parseFloat(style.paddingRight) - 2 * gap - 2 * side;
      if (room >= 14 * parseFloat(getComputedStyle(document.documentElement).fontSize)) {
        header.style.setProperty('--side', side + 'px');
      } else {
        header.style.removeProperty('--side');
      }
    };
    const observer = new ResizeObserver(fit);
    for (const el of [header, start, end]) observer.observe(el);
    fit();
  }

  // The account menu in the top bar (avatar and name): Profile, Avatar, Settings, Log out.
  function closeMeMenu() {
    $('me-menu').hidden = true;
    $('me-button').setAttribute('aria-expanded', 'false');
  }

  function toggleMeMenu() {
    const open = $('me-menu').hidden;
    $('me-menu').hidden = !open;
    $('me-button').setAttribute('aria-expanded', open ? 'true' : 'false');
    if (open) {
      keepMenuOnScreen($('me-menu'));
      $('me-menu').querySelector('a, button').focus();
    }
  }

  // On a narrow phone the account button can sit on the left of the top bar, and the
  // menu (lined up with the button's right edge) would go past the screen's edge:
  // move it in, keeping clear of rounded corners (docs/website.md#on-a-phone).
  function keepMenuOnScreen(menu) {
    menu.style.transform = '';
    const r = menu.getBoundingClientRect();
    const margin = 8;
    let shift = 0;
    if (r.left < margin) shift = margin - r.left;
    else if (r.right > window.innerWidth - margin) shift = window.innerWidth - margin - r.right;
    if (shift) menu.style.transform = `translateX(${Math.round(shift)}px)`;
  }

  // The height of the home bar (or rounded corners) at the bottom of a phone's
  // screen: what env(safe-area-inset-bottom) is, read from a hidden probe.
  let insetProbe = null;
  function bottomInset() {
    if (!insetProbe) {
      insetProbe = el('div', { className: 'inset-probe', ariaHidden: 'true' });
      document.body.append(insetProbe);
    }
    return insetProbe.getBoundingClientRect().height;
  }

  // A "…" menu opens downwards, or upwards when the screen has no room for it below
  // (a member at the end of a list, above a phone's home bar). When it fits neither
  // way (a phone held sideways), the page scrolls just enough to show all of it.
  function placeMenu(details) {
    const items = details.querySelector('.menu-items');
    if (!items || !details.open) return;
    items.classList.remove('up');
    keepMenuOnScreen(items);
    const floor = window.innerHeight - bottomInset() - 8;
    const ceiling = document.querySelector('header').getBoundingClientRect().bottom + 8;
    const own = details.getBoundingClientRect();
    const r = items.getBoundingClientRect();
    const gap = r.top - own.bottom;
    if (r.bottom <= floor) return;
    const top = own.top - gap - r.height; // where it starts when it opens upwards
    // The page can scroll up unless it is at its start, where the menu has the room below.
    if (top >= ceiling || window.scrollY >= ceiling - top) {
      items.classList.add('up');
      if (top < ceiling) window.scrollBy(0, top - ceiling);
    } else {
      window.scrollBy(0, r.bottom - floor);
    }
  }

  async function loadProfile() {
    ({ profile } = await api('GET', `/api/v1/users/${name(user.username)}`));
    setOwnAvatar(profile.avatar);
    drawMembership(profile.plus || 0);
  }

  function drawMembership(tier) {
    $('who-plus').hidden = !tier;
    $('side-plus').hidden = !!tier;
  }

  let chosenAvatar = 0;
  function drawProfile() {
    $('you-avatar').className = `avatar big av${chosenAvatar}`;
    $('you-name').textContent = profile.user.username;
    const joinedOn = new Date(profile.user.created * 1000).toISOString().slice(0, 10);
    $('you-meta').textContent = `Joined ${joinedOn} · ${plural(profile.friends, 'friend', 'friends')}`;
    const picker = $('avatar-picker');
    picker.replaceChildren();
    for (let i = 0; i < 16; ++i) {
      const b = el('button', { type: 'button', className: 'pick' + (i === chosenAvatar ? ' chosen' : ''), ariaLabel: `Portrait ${i + 1}` },
        avatar(i, true));
      b.setAttribute('aria-pressed', String(i === chosenAvatar));
      b.addEventListener('click', () => {
        chosenAvatar = i;
        drawProfile();
      });
      picker.append(b);
    }
    $('bio-count').textContent = `${$('bio').value.length} / 200`;
  }

  async function youPage() {
    show('you');
    message('');
    $('you-public').href = `#user=${name(user.username)}`;
    await act(async () => {
      await loadProfile();
      chosenAvatar = profile.avatar;
      $('bio').value = profile.bio || '';
      $('status').value = profile.status || '';
      chosenBanner = profile.banner || 0;
      drawSwatches($('banner-picker'), chosenBanner, (i) => { chosenBanner = i; });
      favorites = (profile.favorites || []).map((g) => ({ id: g.id, title: g.title }));
      $('show-likes').checked = profile.showLikes !== false;
      for (const r of document.querySelectorAll('input[name=message-policy]')) r.checked = r.value === (profile.messagePolicy || 'friends');
      for (const r of document.querySelectorAll('input[name=mention-policy]')) r.checked = r.value === (profile.mentionPolicy || 'everyone');
      $('show-friends').checked = profile.showFriends !== false;
      $('show-groups').checked = profile.showGroups !== false;
      drawFavorites();
      delete $('main-group').dataset.loaded;
      loadMainGroupChoices().catch(() => {});
      loadFavoriteChoices().catch(() => {});
      for (const r of document.querySelectorAll('input[name=join-policy]')) r.checked = r.value === profile.joinPolicy;
      drawProfile();
      const { blocked } = await api('GET', '/api/v1/blocks');
      const list = $('blocked-list');
      list.replaceChildren(...blocked.map((b) => el('li', null, avatar(b.avatar), el('span', { className: 'grow' }, b.username),
        button('Unblock', () => act(async () => {
          await api('DELETE', `/api/v1/blocks/${name(b.username)}`);
          notice(`${b.username} is no longer blocked.`);
          await youPage();
        }), 'secondary'))));
      $('no-blocked').hidden = blocked.length > 0;
      await loadAccount();
    });
  }

  // Banner colours: 8 swatches (the same on people's and communities' pages).
  const BANNERS = 8;
  let chosenBanner = 0;
  function drawSwatches(box, chosen, onPick) {
    box.replaceChildren();
    for (let i = 0; i < BANNERS; ++i) {
      const b = el('button', { type: 'button', className: `swatch b${i}${i === chosen ? ' chosen' : ''}`, ariaLabel: `Colour ${i + 1}` });
      b.setAttribute('role', 'radio');
      b.setAttribute('aria-checked', String(i === chosen));
      b.addEventListener('click', () => {
        onPick(i);
        drawSwatches(box, i, onPick);
      });
      box.append(b);
    }
  }

  // Favourite games: chosen from your games, games you like and games you played.
  let favorites = [];
  function drawFavorites() {
    $('favorite-list').replaceChildren(...favorites.map((f, i) => el('li', null,
      el('span', { className: 'grow' }, f.title),
      i > 0 ? button('\u2191', () => { [favorites[i - 1], favorites[i]] = [favorites[i], favorites[i - 1]]; drawFavorites(); }, 'quiet small') : null,
      button('Remove', () => { favorites.splice(i, 1); drawFavorites(); }, 'quiet small'))));
    $('favorite-add').disabled = favorites.length >= 6;
    for (const o of $('favorite-add').options) o.hidden = !!o.value && favorites.some((f) => String(f.id) === o.value);
  }

  async function loadFavoriteChoices() {
    const [{ games: mine }, { games: recent }, page] = await Promise.all([
      api('GET', '/api/v1/games/mine'), api('GET', '/api/v1/me/recent?limit=30'),
      api('GET', `/api/v1/users/${name(user.username)}`),
    ]);
    const seen = new Set();
    const options = [el('option', { value: '' }, 'Add a game\u2026')];
    for (const g of [...mine, ...(page.profile.liked || []), ...recent]) {
      if (!g.latestVersion || seen.has(g.id)) continue;
      seen.add(g.id);
      options.push(el('option', { value: String(g.id) }, g.title));
    }
    $('favorite-add').replaceChildren(...options);
    drawFavorites();
  }

  function addFavorite() {
    const select = $('favorite-add');
    const id = Number(select.value);
    if (id && favorites.length < 6 && !favorites.some((f) => f.id === id)) {
      favorites.push({ id, title: select.options[select.selectedIndex].textContent });
    }
    select.value = '';
    drawFavorites();
  }

  // The groups you are in, to choose your main group from.
  async function loadMainGroupChoices() {
    const { groups } = await api('GET', `/api/v1/users/${name(user.username)}/groups`);
    const select = $('main-group');
    select.replaceChildren(el('option', { value: '' }, groups.length ? 'None' : 'None (you are in no group yet)'),
      ...groups.map((g) => el('option', { value: String(g.id) }, `${g.name} (${g.theirRole.name})`)));
    select.value = profile.mainGroup ? String(profile.mainGroup.id) : '';
    select.dataset.loaded = '1';
  }

  async function saveProfile() {
    const policy = document.querySelector('input[name=join-policy]:checked');
    await act(async () => {
      ({ profile } = await api('PATCH', '/api/v1/me', {
        bio: $('bio').value, avatar: chosenAvatar, joinPolicy: policy ? policy.value : 'friends',
        status: $('status').value.trim(), banner: chosenBanner, favorites: favorites.map((f) => f.id),
        showLikes: $('show-likes').checked, showFriends: $('show-friends').checked,
        messagePolicy: (document.querySelector('input[name=message-policy]:checked') || { value: 'friends' }).value,
        mentionPolicy: (document.querySelector('input[name=mention-policy]:checked') || { value: 'everyone' }).value,
        showGroups: $('show-groups').checked,
        // Only once the list is there: an empty list must not clear your main group.
        ...($('main-group').dataset.loaded ? { mainGroup: $('main-group').value ? Number($('main-group').value) : null } : {}),
      }));
      setOwnAvatar(profile.avatar);
      notice('Saved.');
    });
  }

  // --- Your account (docs/accounts.md) -------------------------------------------------------

  // The address without its #token, so it stays out of the history.
  function forgetLink() {
    history.replaceState(null, '', location.pathname + location.search + (user ? '#you' : ''));
  }

  async function confirmEmail(t) {
    forgetLink();
    try {
      const data = await api('POST', '/api/v1/email-verifications', { token: t });
      route();
      notice(`Thank you: ${data.email} is confirmed for ${data.username}.`);
    } catch (e) {
      route();
      message(e.message);
    }
  }

  function resetPage(t) {
    resetToken = t;
    forgetLink();
    show('reset-page');
    message('');
    $('reset-password').focus();
  }

  async function completeReset() {
    const password = $('reset-password').value;
    if (password !== $('reset-repeat').value) {
      message('The two passwords are not the same.');
      return;
    }
    await act(async () => {
      const data = await api('POST', '/api/v1/password-resets/complete', { token: resetToken, password });
      resetToken = null;
      $('reset-password').value = '';
      $('reset-repeat').value = '';
      loggedOut(); // every session ended, this page's too
      $('forgot-line').hidden = !platform.mail;
      $('username').value = data.username;
      $('password').focus();
      notice('Your password is changed. Log in with the new one.');
    });
  }

  async function requestReset() {
    const n = $('forgot-name').value.trim();
    if (!n) {
      message('Enter your name or email address.');
      return;
    }
    await act(async () => {
      const data = await api('POST', '/api/v1/password-resets', { name: n });
      notice(data.status);
    });
  }

  function drawAccount(acc) {
    const state = $('email-state');
    state.className = 'meta';
    if (!acc.email) {
      state.textContent = 'No email address. With a confirmed one you can reset a forgotten password.';
    } else if (acc.emailVerified) {
      state.textContent = `${acc.email} · confirmed`;
      state.classList.add('confirmed');
    } else {
      state.textContent = `${acc.email} · not confirmed yet: open the link sent there`;
      state.classList.add('unconfirmed');
    }
    if (acc.emailRequiredToPublish && !acc.emailVerified) {
      state.textContent += '. Publishing games on this platform needs a confirmed address.';
    }
    $('resend-email').hidden = !acc.mail || !acc.email || acc.emailVerified;
    $('email-form').hidden = !acc.mail && !acc.email;
    $('no-mail').hidden = acc.mail;
    $('email').value = acc.email;
    $('email-password').value = '';
  }

  // Only the newest answer is drawn: an older request (the page opening)
  // must not overwrite what a change just showed.
  let accountRequests = 0;
  async function loadAccount() {
    const mine = ++accountRequests;
    const acc = await api('GET', '/api/v1/me/account');
    if (mine === accountRequests) drawAccount(acc);
  }

  async function saveEmail() {
    const email = $('email').value.trim();
    await act(async () => {
      await api('PUT', '/api/v1/me/email', { email, password: $('email-password').value });
      await loadAccount();
      notice(email ? `A link is on its way to ${email.toLowerCase()}: open it to confirm the address.` : 'Your email address is removed.');
    });
  }

  async function changePassword() {
    await act(async () => {
      await api('PUT', '/api/v1/me/password', { current: $('current-password').value, password: $('new-password').value });
      $('current-password').value = '';
      $('new-password').value = '';
      notice('Your password is changed. Everywhere else, you are logged out.');
    });
  }

  async function exportData() {
    await act(async () => {
      const res = await fetch('/api/v1/me/export', { headers: { Authorization: 'Bearer ' + token } });
      if (!res.ok) throw new Error(`Could not download your data (${res.status})`);
      const url = URL.createObjectURL(await res.blob());
      const a = el('a', { href: url, download: `${user.username}-account.json` });
      document.body.append(a);
      a.click();
      a.remove();
      setTimeout(() => URL.revokeObjectURL(url), 60000);
    });
  }

  async function deleteAccount() {
    const password = $('delete-password').value;
    message('');
    try {
      const data = await api('DELETE', '/api/v1/me', { password });
      $('delete-dialog').close();
      $('delete-password').value = '';
      loggedOut();
      $('forgot-line').hidden = !platform.mail;
      notice(data.games ? `Your account and its ${plural(data.games, 'game', 'games')} are deleted.` : 'Your account is deleted.');
    } catch (e) {
      $('delete-dialog').close();
      message(e.message);
    }
  }

  // --- Playing -----------------------------------------------------------------------------------

  // Extra player arguments for automated tests, from the page's address.
  // Only these: the platform decides what to connect to.
  function testArguments() {
    const out = [];
    const q = new URLSearchParams(location.search);
    const frames = q.get('frames');
    if (frames && /^\d{1,7}$/.test(frames)) out.push('--frames', frames);
    const script = q.get('inputScript');
    if (script && /^\/examples\/[A-Za-z0-9_\-/]{1,100}\.input$/.test(script) && !script.includes('..')) {
      out.push('--input-script', script);
    }
    if (q.get('debug') === '1') out.push('--debug');
    return out;
  }

  function gameStatus(text) {
    $('game-status').textContent = text;
  }

  function playerLine(text) {
    console.log(text); // tests read the console
    const line = String(text);
    if (/The player closed \(left\)/.test(line) && !new URLSearchParams(location.search).has('frames')) {
      // Left from the game's menu: back to its page (a fresh page: the player cannot restart).
      // Test runs with ?frames= end by themselves and stay, so their results can be read.
      go(playingGame ? `#game=${playingGame}` : '#friends');
      return;
    }
    if (/The player closed/.test(line)) {
      gameStatus('The game has ended.');
      $('stage').hidden = true;
      return;
    }
    if (/Joined/.test(line)) {
      gameStatus('Playing. Have fun!');
      joined = true;
      drawInvitePanel();
    } else if (/WARN|ERROR/.test(line)) {
      gameStatus(line.replace(/^\[\s*[\d.]+\]\s*/, ''));
    }
  }

  // Friends to invite to the game server you are on.
  function drawInvitePanel() {
    $('invite-panel').hidden = false;
    const list = $('invite-list');
    list.replaceChildren();
    for (const f of social.friends) {
      const done = invited.has(f.username);
      const b = button(done ? 'Invited' : 'Invite', () => act(async () => {
        b.disabled = true;
        await api('POST', `/api/v1/friends/${name(f.username)}/invite`);
        invited.add(f.username);
        b.textContent = 'Invited';
        console.log(`Invited ${f.username}`);
      }), 'secondary');
      b.disabled = done;
      list.append(el('li', null, avatar(f.avatar),
        el('span', { className: 'grow stack' }, el('span', null, f.username),
          el('span', { className: 'presence ' + f.presence.state }, presenceText(f.presence))), b));
    }
    $('no-invites').hidden = social.friends.length > 0;
  }

  async function play(id) {
    if (started) return;
    playingGame = id;
    show('game');
    message('');
    $('game-title').textContent = 'Game ' + id;
    gameStatus('Finding a game server…');
    try {
      const { game } = await api('GET', `/api/v1/games/${id}`);
      $('game-title').textContent = game.title;
      document.title = game.title;
      if (forSale(game)) {
        nextNotice = `Buy ${game.title} first (${game.price} Pixels).`;
        history.replaceState(null, '', `#game=${game.id}`);
        details(game.id);
        return;
      }
      const { ticket } = await api('POST', `/api/v1/games/${id}/join`);
      startPlayer(ticket);
    } catch (e) {
      failedToStart(e);
    }
  }

  async function playServer(id, number) {
    if (started) return;
    playingGame = id;
    show('game');
    message('');
    $('game-title').textContent = 'Game ' + id;
    gameStatus(`Joining server ${number}…`);
    try {
      const { game } = await api('GET', `/api/v1/games/${id}`);
      $('game-title').textContent = game.title;
      document.title = game.title;
      const { ticket } = await api('POST', `/api/v1/games/${id}/servers/${number}/join`);
      console.log(`Joining server ${number}`);
      startPlayer(ticket);
    } catch (e) {
      failedToStart(e);
    }
  }

  async function joinFriend(friend) {
    if (started) return;
    show('game');
    message('');
    $('game-title').textContent = `${friend}'s game`;
    gameStatus(`Joining ${friend}…`);
    try {
      const { ticket } = await api('POST', `/api/v1/friends/${name(friend)}/join`);
      const f = social.friends.find((x) => x.username === friend);
      if (f && f.presence.gameId) playingGame = f.presence.gameId;
      if (f && f.presence.gameTitle) {
        $('game-title').textContent = f.presence.gameTitle;
        document.title = f.presence.gameTitle;
      }
      console.log(`Joining ${friend}`);
      startPlayer(ticket);
    } catch (e) {
      failedToStart(e);
    }
  }

  function failedToStart(e) {
    gameStatus('');
    message(e.message);
    if (e.status === 401) {
      store.del('px.token');
      token = null;
    }
  }

  function startPlayer(ticket) {
    if (!ticket.webSocket) throw new Error('The servers of this platform do not accept browsers yet.');
    if (location.protocol === 'https:' && ticket.webSocket.startsWith('ws:')) {
      throw new Error('This page is secure but the game server is not (ws://); ask the platform to turn on TLS.');
    }
    started = true;
    // The package downloads while the player loads; the player waits for it.
    const pkg = fetch('/api/v1/packages/' + encodeURIComponent(ticket.packageHash), {
      headers: { Authorization: 'Bearer ' + token },
    }).then((r) => {
      if (!r.ok) throw new Error(`Could not download the game (${r.status})`);
      return r.arrayBuffer();
    });
    gameStatus('Loading the player…');
    const canvas = $('canvas');
    canvas.addEventListener('contextmenu', (e) => e.preventDefault());
    window.Module = {
      canvas,
      // px-player.wasm and .data next to px-player.js, not next to this page.
      locateFile: (path) => '/play/player/' + path,
      noUrlArguments: true,
      pxPackage: pkg,
      arguments: ['--package', '/game.pxpkg', '--connect', ticket.webSocket, '--token', ticket.token,
        ...(ticket.serverKey ? ['--server-key', ticket.serverKey] : []),
        '--name', user.username, ...testArguments()],
      print: playerLine,
      printErr: playerLine,
      setStatus: (s) => { if (s) gameStatus(s); },
      onAbort: (what) => gameStatus('The player stopped: ' + what),
      onExit: () => playerLine('The player closed (stopped)'),
    };
    const script = document.createElement('script');
    script.src = '/play/player/px-player.js';
    script.onerror = () => gameStatus('Could not load the player.');
    document.body.append(script);
    canvas.focus();
  }

  function fullscreen() {
    const stage = $('stage');
    const req = stage.requestFullscreen || stage.webkitRequestFullscreen;
    if (!req) return;
    Promise.resolve(req.call(stage)).then(() => {
      if (screen.orientation && screen.orientation.lock) screen.orientation.lock('landscape').catch(() => {});
      $('canvas').focus();
    }).catch(() => {});
  }

  // The on-screen keyboard takes part of a phone's screen: the field being typed
  // in stays in the part that is left (most browsers do this themselves, but
  // not when the page or a dialog was laid out for the taller screen).
  function keepFieldInView() {
    const typing = () => {
      const e = document.activeElement;
      return e && (e.tagName === 'TEXTAREA' || (e.tagName === 'INPUT' && !['checkbox', 'radio', 'button', 'submit'].includes(e.type))) ? e : null;
    };
    let pending = 0;
    const show = () => {
      cancelAnimationFrame(pending);
      pending = requestAnimationFrame(() => {
        const e = typing();
        if (!e) return;
        const r = e.getBoundingClientRect();
        const v = window.visualViewport;
        const top = v ? v.offsetTop : 0;
        const bottom = top + (v ? v.height : innerHeight);
        if (r.top < top || r.bottom > bottom) e.scrollIntoView({ block: 'center', inline: 'nearest' });
      });
    };
    if (window.visualViewport) window.visualViewport.addEventListener('resize', show);
    window.addEventListener('resize', show);
  }

  // --- Start -------------------------------------------------------------------------------------

  async function start() {
    $('login-form').addEventListener('submit', (e) => { e.preventDefault(); logIn(false); });
    $('register').addEventListener('click', () => logIn(true));
    // Phones (docs/website.md#on-a-phone): Enter (Next) in the name goes to the
    // password; Enter (Go) there logs in.
    $('username').addEventListener('keydown', (e) => {
      if (e.key === 'Enter' && !$('password').value) {
        e.preventDefault();
        $('password').focus();
      }
    });
    keepFieldInView();
    $('logout').addEventListener('click', logOut);
    $('me-logout').addEventListener('click', logOut);
    centreSearch();
    $('me-button').addEventListener('click', (e) => {
      e.stopPropagation();
      toggleMeMenu();
    });
    $('me-menu').addEventListener('click', (e) => {
      if (e.target.closest('a')) closeMeMenu();
    });
    $('me-menu').addEventListener('keydown', (e) => {
      const items = [...$('me-menu').querySelectorAll('a, button')];
      const at = items.indexOf(document.activeElement);
      if (e.key === 'Escape') {
        closeMeMenu();
        $('me-button').focus();
      } else if (e.key === 'ArrowDown' || e.key === 'ArrowUp') {
        e.preventDefault();
        items[(at + (e.key === 'ArrowDown' ? 1 : items.length - 1)) % items.length].focus();
      }
    });
    document.addEventListener('click', (e) => {
      if (!$('me-menu').hidden && !e.target.closest('#me')) closeMeMenu();
    });
    $('back').addEventListener('click', () => { location.href = '/play' + location.search; });
    $('fullscreen').addEventListener('click', fullscreen);
    $('search').addEventListener('input', () => {
      clearTimeout(searchTimer);
      searchTimer = setTimeout(catalog, 250);
    });
    $('sort').addEventListener('change', catalog);
    for (const r of document.querySelectorAll('input[name=board-scope]')) r.addEventListener('change', drawBoards);
    for (const a of document.querySelectorAll('#nav a, #side a, a.back')) {
      a.addEventListener('click', (e) => {
        if (!started) return;
        e.preventDefault();
        go(a.getAttribute('href'));
      });
    }
    $('add-friend').addEventListener('submit', (e) => { e.preventDefault(); addFriend($('add-name').value); });
    $('add-name').addEventListener('input', () => {
      clearTimeout(suggestTimer);
      suggestTimer = setTimeout(suggest, 300);
    });
    $('profile').addEventListener('submit', (e) => { e.preventDefault(); saveProfile(); });
    $('bio').addEventListener('input', () => { $('bio-count').textContent = `${$('bio').value.length} / 200`; });
    $('report-cancel').addEventListener('click', () => $('report-dialog').close());
    $('forgot').addEventListener('click', () => {
      show('forgot-page');
      message('');
      $('forgot-name').value = $('username').value.trim();
      $('forgot-name').focus();
    });
    $('forgot-back').addEventListener('click', () => route());
    $('forgot-form').addEventListener('submit', (e) => { e.preventDefault(); requestReset(); });
    $('reset-form').addEventListener('submit', (e) => { e.preventDefault(); completeReset(); });
    $('email-form').addEventListener('submit', (e) => { e.preventDefault(); saveEmail(); });
    $('resend-email').addEventListener('click', () => act(async () => {
      await api('POST', '/api/v1/me/email/verification', {});
      notice('The link is sent again.');
    }));
    $('password-form').addEventListener('submit', (e) => { e.preventDefault(); changePassword(); });
    $('export').addEventListener('click', exportData);
    $('delete-account').addEventListener('click', () => {
      $('delete-password').value = '';
      $('delete-dialog').showModal();
    });
    $('delete-cancel').addEventListener('click', () => $('delete-dialog').close());
    $('delete-form').addEventListener('submit', (e) => { e.preventDefault(); deleteAccount(); });
    $('report-form').addEventListener('submit', () => {
      const reason = $('report-reason').value.trim();
      if (!reason || !reportTarget) return;
      const target = reportTarget;
      act(async () => {
        await api('POST', target.path, { reason });
        notice('Thank you: a moderator will look at it.');
      });
    });
    $('details-like').addEventListener('click', toggleLike);
    $('details-edit-open').addEventListener('click', editGame);
    $('details-edit-cancel').addEventListener('click', () => { $('details-edit').hidden = true; });
    $('details-edit').addEventListener('submit', (e) => { e.preventDefault(); saveGame(); });
    $('details-report').addEventListener('click', () => openReport(`Report ${shownGame.title}`,
      `/api/v1/games/${shownGame.id}/reports`, 'What is wrong with this game? A moderator reads every report.'));
    for (const chip of document.querySelectorAll('#types .chip')) {
      chip.addEventListener('click', () => {
        gameType = chip.dataset.type;
        catalog();
      });
    }
    $('community-search').addEventListener('input', () => {
      clearTimeout(searchTimer);
      searchTimer = setTimeout(communitiesPage, 250);
    });
    $('community-sort').addEventListener('change', communitiesPage);
    $('community-new').addEventListener('click', openCommunityForm);
    $('community-form-cancel').addEventListener('click', () => { $('community-form').hidden = true; });
    $('community-form').addEventListener('submit', (e) => { e.preventDefault(); createCommunity(); });
    $('community-edit').addEventListener('submit', (e) => { e.preventDefault(); saveCommunity(); });
    $('community-edit-cancel').addEventListener('click', () => { $('community-edit').hidden = true; });
    $('community-delete').addEventListener('click', deleteCommunity);
    $('group-search').addEventListener('input', () => {
      clearTimeout(searchTimer);
      searchTimer = setTimeout(groupsPage, 250);
    });
    $('group-sort').addEventListener('change', groupsPage);
    $('group-new').addEventListener('click', openGroupForm);
    $('group-form-cancel').addEventListener('click', () => { $('group-form').hidden = true; });
    $('group-form').addEventListener('submit', (e) => { e.preventDefault(); createGroup(); });
    $('group-edit').addEventListener('submit', (e) => { e.preventDefault(); saveGroup(); });
    $('group-edit-cancel').addEventListener('click', () => { $('group-edit').hidden = true; });
    $('group-delete').addEventListener('click', deleteGroup);
    $('group-shout-form').addEventListener('submit', (e) => { e.preventDefault(); postShout(); });
    $('group-shout-clear').addEventListener('click', clearShout);
    for (const tab of ['about', 'games', 'members', 'requests', 'roles', 'log']) $(`gtab-${tab}`).addEventListener('click', () => groupTab(tab));
    $('group-role-filter').addEventListener('change', () => act(() => loadGroupMembers(true)));
    $('group-member-search').addEventListener('input', () => {
      clearTimeout(groupMemberTimer);
      groupMemberTimer = setTimeout(() => act(() => loadGroupMembers(true)), 250);
    });
    $('group-more-members').addEventListener('click', () => act(() => loadGroupMembers(false)));
    $('group-older-log').addEventListener('click', () => act(() => loadGroupLog(false)));
    $('group-role-form').addEventListener('submit', (e) => { e.preventDefault(); addGroupRole(); });
    const postDraft = composer($('post-body'), $('post-pictures'), $('post-picture-input'), $('post-mentions'));
    $('post-form').addEventListener('submit', (e) => {
      e.preventDefault();
      sendPost(postDraft, 0, () => loadPosts(true));
    });
    $('post-add-picture').addEventListener('click', () => $('post-picture-input').click());
    $('more-post-replies').addEventListener('click', () => act(() => loadPostThread(threadShown, false)));
    $('picture-prev').addEventListener('click', () => stepPicture(-1));
    $('picture-next').addEventListener('click', () => stepPicture(1));
    $('picture-close').addEventListener('click', () => $('picture-dialog').close());
    $('picture-dialog').addEventListener('keydown', (e) => {
      if (e.key === 'ArrowLeft' && viewer.list.length > 1) stepPicture(-1);
      if (e.key === 'ArrowRight' && viewer.list.length > 1) stepPicture(1);
    });
    // A tap beside the picture closes it.
    $('picture-dialog').addEventListener('click', (e) => { if (e.target === $('picture-dialog')) $('picture-dialog').close(); });
    $('people-close').addEventListener('click', () => $('people-dialog').close());
    $('older-posts').addEventListener('click', () => act(() => loadPosts(false)));
    $('tab-posts').addEventListener('click', () => showTab('posts'));
    $('tab-members').addEventListener('click', () => showTab('members'));
    $('tab-requests').addEventListener('click', () => showTab('requests'));
    $('menu-button').addEventListener('click', () => openMenu(!document.body.classList.contains('menu-open')));
    $('side-shade').addEventListener('click', () => openMenu(false));
    $('side').addEventListener('click', (e) => { if (e.target.closest('a')) openMenu(false); });
    document.addEventListener('keydown', (e) => { if (e.key === 'Escape') openMenu(false); });
    $('find').addEventListener('input', () => { findChoice = 0; drawFindMenu(); });
    $('find').addEventListener('focus', drawFindMenu);
    // Hidden a moment after the box loses focus (a click on the menu comes first), unless it has
    // the focus again by then: typing straight after a search kept its menu hidden.
    $('find').addEventListener('blur', () => setTimeout(() => {
      if (document.activeElement !== $('find')) $('find-menu').hidden = true;
    }, 150));
    $('find').addEventListener('keydown', findKey);
    // (toggle does not bubble: caught on its way down.)
    document.addEventListener('toggle', (e) => {
      if (e.target instanceof HTMLDetailsElement && e.target.classList.contains('menu')) placeMenu(e.target);
    }, true);
    $('message-form').addEventListener('submit', (e) => { e.preventDefault(); sendMessage(); });
    $('message-body').addEventListener('keydown', (e) => {
      if (e.key === 'Enter' && !e.shiftKey) {
        e.preventDefault();
        sendMessage();
      }
    });
    $('older-messages').addEventListener('click', () => act(() => loadThread(false)));
    $('lookup-form').addEventListener('submit', (e) => { e.preventDefault(); lookUpPixels(); });
    $('home-daily').addEventListener('click', claimFromHome);
    $('favorite-add').addEventListener('change', addFavorite);
    for (const chip of document.querySelectorAll('#chart-types .chip')) {
      chip.addEventListener('click', () => {
        chartType = chip.dataset.type;
        const m = /^#chart=([a-z]+)$/.exec(location.hash);
        chartsPage(m ? m[1] : '');
      });
    }
    $('ban-form').addEventListener('submit', (e) => { e.preventDefault(); setBanned(true); });
    $('grant-form').addEventListener('submit', (e) => { e.preventDefault(); grantPixels(); });
    $('avatar-save').addEventListener('click', saveAvatar);
    $('avatar-undo').addEventListener('click', () => { wearing = parseLook(savedLook); drawWardrobe(); });
    $('avatar-walk').addEventListener('click', () => {
      if (!editorFigure) return;
      editorFigure.walking = !editorFigure.walking;
      $('avatar-walk').textContent = editorFigure.walking ? 'Walking' : 'Standing';
      $('avatar-walk').setAttribute('aria-pressed', String(editorFigure.walking));
    });
    for (const b of document.querySelectorAll('[data-turn]')) {
      b.addEventListener('click', () => {
        if (!editorFigure) return;
        const i = DIRECTIONS.indexOf(editorFigure.facing) + (b.dataset.turn === 'left' ? 3 : 1);
        editorFigure.facing = DIRECTIONS[i % 4];
      });
    }
    $('item-search').addEventListener('input', () => { if (shop) drawItems(); });
    $('item-sort').addEventListener('change', () => { if (shop) drawItems(); });
    $('item-buy').addEventListener('click', buyItem);
    $('item-wear').addEventListener('click', wearItem);
    $('item-close').addEventListener('click', closeItemDialog);
    $('item-dialog').addEventListener('close', () => {
      if (itemFigure && !$('item-dialog').open) clearInterval(itemFigure.turning);
    });
    $('claim-daily').addEventListener('click', claimDaily);
    $('unban').addEventListener('click', () => setBanned(false));
    $('login-link').addEventListener('click', () => {
      if (location.hash !== '#login') store.set('px.after', location.hash || '#home');
    });
    document.addEventListener('securitypolicyviolation', (e) => {
      console.log('CSP blocked ' + e.blockedURI + ' (' + e.violatedDirective + ')');
    });
    window.addEventListener('hashchange', () => { if (!started) route(); });
    try {
      const info = await api('GET', '/api/v1/platform');
      platform = { webPlayer: !!info.webPlayer, mail: !!info.mail, firstAccountAdmin: !!info.firstAccountAdmin, name: info.name,
        creatorShare: info.creatorShare };
      $('platform-name').textContent = info.name;
      document.title = info.name;
      document.body.classList.toggle('no-player', !info.webPlayer);
      if (!info.webPlayer) $('login').querySelector('.lead').textContent =
        'Log in, or make an account, to like games, join communities and add friends. Play the games in the Project Pixel app.';
    } catch (e) {
      message('Could not reach the platform: ' + e.message);
      return;
    }
    if (token) {
      try {
        await signedIn((await api('GET', '/api/v1/me')).user);
      } catch {
        token = null;
        store.del('px.token');
      }
    }
    route();
  }

  start();
})();
