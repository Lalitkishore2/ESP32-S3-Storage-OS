// Offline regression tests. Run with Node 20+ and playwright-core on NODE_PATH.
// Use installed Edge on Windows or set BROWSER_PATH to a Chromium executable.
'use strict';
const { test, before, after } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { chromium } = require('playwright-core');

const source = fs.readFileSync(path.join(__dirname, '../src/dashboard.inc'), 'utf8');
const [, html] = source.match(/R"HTML\(([\s\S]*?)\)HTML"/);
const origin = 'http://dashboard.invalid';
const password = 'local-fixture';
const auth = 'Basic ' + Buffer.from('lab:' + password).toString('base64');
const payload = Buffer.from([0, 128, 255, 10, 13, 0]);
let browser;

before(async () => {
  browser = await chromium.launch(process.env.BROWSER_PATH
    ? { executablePath: process.env.BROWSER_PATH }
    : { channel: process.platform === 'win32' ? 'msedge' : undefined });
});
after(async () => browser?.close());

// All traffic is intercepted before navigation, including downloads. The API
// stores file contents and session state only for this test's browser context.
async function board(t, width = 1280, guest = false) {
  const ctx = await browser.newContext({ viewport: { width, height: 844 }, serviceWorkers: 'block' });
  const page = await ctx.newPage();
  const errors = [];
  const files = new Map([['example.txt', Buffer.from('example')]]);
  let loggedIn = false, mode = 'storage', log = '';
  const stats = {
    mounted: true, format: 'FAT32', usbState: 'mounted', generation: 23,
    writable: false, writeCapable: true, readOnly: false, station: true, guest,
    login: 'lab', device: 'storage-lab', ip: '192.0.2.1', usbId: 'ffff:0102',
    model: 'Test flash drive', manufacturer: 'Lab', deviceBytes: 32212254720,
    capacity: 32194428928, free: 30194000000, sectorBytes: 512, clusterBytes: 16384,
    startSector: 2048, layout: 'MBR 0C @ 2048 + 62912512', cpuMHz: 240,
    flash: 16777216, psram: 8388608, freePsram: 6029312, largestPsram: 6000000,
    heap: 140800, largestHeap: 120000, pages: 1, dirty: 0, hits: 123, misses: 4,
    slot: 'app0', ota: 'disabled', uptime: 333, resetReason: 1,
  };
  page.setDefaultTimeout(7000);
  page.on('pageerror', e => errors.push(e.message));
  t.after(async () => {
    await ctx.close();
    assert.deepEqual(errors, [], 'Browser errors or unexpected requests');
  });
  await ctx.route('**/*', async route => {
    const req = route.request();
    const url = new URL(req.url());
    const headers = req.headers();
    const method = req.method();
    const action = url.searchParams.get('action');
    const name = url.searchParams.get('path')?.slice(1);
    const reply = (status, body = '') => route.fulfill({status, body});
    const reject = message => { errors.push(message); return reply(400, message); };
    if (url.origin !== origin) return reject('Unexpected origin ' + url.origin);
    if (url.pathname === '/dashboard') return route.fulfill({ contentType: 'text/html', body: html });
    if (url.pathname === '/favicon.ico') return reply(204);
    const endpoint = method + ' ' + url.pathname;
    if (method !== 'GET' && headers['x-storage-request'] !== '1') return reject('Missing request header');
    if (endpoint === 'POST /api/login') {
      loggedIn = headers.authorization === auth;
      return loggedIn ? reply(200) : reply(401, 'Incorrect password');
    }
    if (!loggedIn && !guest) return reply(401, 'Please sign in');
    if (guest && method !== 'GET') return reject('Guest write');
    if (method !== 'GET' && !['/api/logout', '/api/project'].includes(url.pathname)) {
      if (headers['x-storage-generation'] !== String(stats.generation)) return reply(409, 'Drive changed');
    }
    switch (endpoint) {
      case 'POST /api/logout': loggedIn = false; return reply(200);
      case 'GET /api/stats':
        if (stats.delayNext) {
          const delay = stats.delayNext;
          stats.delayNext = 0;
          await new Promise(resolve => setTimeout(resolve, delay));
        }
        return route.fulfill({json: stats});
      case 'GET /api/project':
        return route.fulfill({json: { mode, log, sketch: 'SerialEcho', name: mode === 'integrated' ? 'Echo' : '', ticks: 48, standalone: true }});
      case 'POST /api/project':
        if (action === 'start') mode = 'integrated';
        else if (action === 'input' && mode === 'integrated') log = 'Received: ' + req.postData();
        else if (action === 'stop') mode = 'storage';
        else return reject('Unexpected project action ' + action);
        return reply(200);
      case 'GET /api/list':
        if (stats.failListing) return reply(503, 'Listing unavailable');
        if (stats.folder && !name) return route.fulfill({json: {
          items: [{name: 'Photos', directory: true, size: 0}]
        }});
        return route.fulfill({json: {items: Array.from(files, ([name, data]) => ({name, directory: false, size: data.length}))}});
      case 'POST /api/access':
        if (!['on', 'off'].includes(action)) return reject('Unexpected access action');
        stats.writable = action === 'on';
        return reply(200);
      case 'PUT /api/upload':
        if (!stats.writable || !name || files.has(name)) return reject('Invalid upload');
        files.set(name, req.postDataBuffer());
        return reply(201);
      case 'GET /api/download':
        if (!files.has(name)) return reject('Missing file');
        return route.fulfill({body: files.get(name), contentType: 'application/octet-stream'});
      case 'POST /api/delete':
        if (!stats.writable || !files.delete(name)) return reject('Invalid deletion');
        return reply(200);
      case 'POST /api/eject':
        Object.assign(stats, { mounted: false, writable: false, usbState: 'ejected' });
        return reply(200, 'Safe to unplug.');
      default: return reject(endpoint);
    }
  });
  await page.goto(origin + '/dashboard#lab');
  return {page, files, stats, expire: () => { loggedIn = false; }};
}

async function signIn(page) {
  await page.fill('#password', password);
  await page.click('#submit');
  await page.waitForSelector('#rows a');
}

async function fits(page) {
  const overflow = await page.evaluate(() => document.documentElement.scrollWidth - innerWidth);
  assert.ok(overflow <= 0, 'Horizontal overflow of ' + overflow + 'px');
}

async function downloadFile(page, name, expected) {
  await page.check('#rows input[value="' + name + '"]');
  const [download] = await Promise.all([page.waitForEvent('download'), page.click('#downloads')]);
  assert.equal(download.suggestedFilename(), name);
  assert.deepEqual(fs.readFileSync(await download.path()), expected);
}

test('NTFS shows direct writes without requiring a workspace', async t => {
  const {page,stats,files} = await board(t, 390);
  Object.assign(stats, {format:'NTFS',readOnly:true,free:0});
  await signIn(page);
  assert(await page.isVisible('#writeMode'));
  assert(await page.isHidden('#workspace'));
  assert(await page.isHidden('#usage'));
  files.set('HUBSTORE.IMG', Buffer.alloc(8396800));
  await page.click('#refresh');
  await page.waitForSelector('#workspace:visible');
  await fits(page);
});

test('V1 theme and file layout switch locally without losing selection', async t => {
  const { page } = await board(t, 320);
  await signIn(page);
  assert(await page.isHidden('#downloads'));
  await page.locator('#rows input').first().check();
  await page.click('#layout');
  await page.click('#theme');
  await page.waitForSelector('html.light #files.tiles');
  assert(await page.locator('#rows input').first().isChecked());
  assert(await page.isVisible('#downloads'));
  await fits(page);
  await page.reload();
  await page.waitForSelector('html.light #files.tiles #rows a');
  await page.click('#layout');
  await page.click('#theme');
  await page.waitForSelector('html:not(.light) #files:not(.tiles)');
});

test('locking the same drive preserves the folder, replacing it resets the path', async t => {
  const {page, stats} = await board(t, 390);
  await signIn(page);
  stats.folder = true;
  await page.click('#refresh');
  await page.getByRole('button', {name: 'Photos', exact: true}).click();
  await page.waitForSelector('#rows a');
  page.on('dialog', d => d.accept());
  for (const writable of [true, false]) {
    await page.click('#writeMode');
    await page.waitForSelector('#refresh:enabled');
    assert.equal(stats.writable, writable);
    assert.equal(await page.innerText('#path'), '/Photos');
    assert(await page.locator('#rows a').first().isVisible());
  }
  stats.generation++;
  await page.click('#refresh');
  await page.getByRole('button', {name: 'Photos', exact: true}).waitFor();
  assert.equal(await page.innerText('#path'), '/');
});

test('sign-in rejects invalid credentials, masks the password and signs out', async t => {
  const { page } = await board(t, 390);
  await page.waitForSelector('#login');
  await fits(page);
  assert.equal(await page.inputValue('#user'), 'lab');
  await page.fill('#password', 'incorrect');
  await page.click('#show');
  assert.equal(await page.getAttribute('#password', 'type'), 'text');
  await page.click('#submit');
  await page.waitForSelector('#error:not(:empty)');
  assert(await page.isHidden('#panel'));
  assert.equal(await page.getAttribute('#password', 'type'), 'password');
  assert.equal(await page.inputValue('#password'), '');
  await signIn(page);
  await page.click('#logout');
  await page.waitForSelector('#login');
  assert(await page.isHidden('#panel'));
});

test('guests can download, with project and write controls hidden', async t => {
  const { page } = await board(t, 320, true);
  await page.waitForSelector('#rows a');
  for (const id of ['writeMode', 'mkdir', 'upload', 'projects', 'deletes', 'eject'])
    assert(await page.isHidden('#' + id), id);
  await fits(page);
  await downloadFile(page, 'example.txt', Buffer.from('example'));
});

test('a drive swap before confirmation cannot authorize writes to the next drive', async t => {
  const { page, stats } = await board(t);
  await signIn(page);
  page.once('dialog', d => {
    stats.generation++;
    return d.accept();
  });
  await page.click('#writeMode');
  await page.waitForFunction(() => document.getElementById('notice').textContent.includes('Drive changed'));
  assert(!stats.writable);
  assert(await page.isHidden('#upload'));
});

test('a failed listing after a drive swap cannot expose old files or queued uploads', async t => {
  const {page, stats, files} = await board(t);
  await signIn(page);
  page.once('dialog', d => d.accept());
  await page.click('#writeMode');
  await page.setInputFiles('#file', {name:'queued.txt', mimeType:'text/plain', buffer:payload});
  await page.check('#all');
  stats.generation++;
  stats.failListing = true;
  await page.click('#refresh');
  await page.waitForFunction(() => document.querySelector('#notice').textContent.includes('Listing unavailable'));
  assert.equal(await page.locator('#rows tr').count(), 0);
  assert.equal(await page.inputValue('#file'), '');
  assert(await page.isDisabled('#upload'));
  assert(await page.isDisabled('#deletes'));
  stats.failListing = false;
  files.clear();
  files.set('replacement.txt',payload);
  await page.click('#refresh');
  await page.waitForSelector('#rows a');
  assert.equal(await page.innerText('#rows a'), 'replacement.txt');
});

test('console polling allows storage refresh and a slow poll does not block interaction', async t => {
  const {page,stats} = await board(t);
  await signIn(page);
  await page.click('#console summary');
  stats.delayNext = 4000;
  await page.waitForRequest(req => req.url().endsWith('/api/stats'), {timeout:7000});
  assert(await page.isEnabled('#start'));
  await page.click('#start');
  await page.waitForSelector('#live:visible', {timeout:3000});
  await page.fill('#command', 'still responsive');
  await page.click('#send');
  await page.waitForFunction(() => document.querySelector('#terminal').textContent.includes('still responsive'));
  stats.generation++;
  stats.mounted = false;
  stats.usbState = 'disconnected';
  await page.waitForSelector('#empty', {timeout:7000});
  assert(await page.isHidden('#files'));
});

test('an expired session returns to login and clears the previous directory', async t => {
  const { page, expire } = await board(t);
  await signIn(page);
  expire();
  await page.click('#refresh');
  await page.waitForSelector('#login');
  assert(await page.isHidden('#panel'));
  assert.equal(await page.locator('#rows tr').count(), 0);
});

test('refresh recognizes a newly mounted drive and renders long filenames literally', async t => {
  const { page, files, stats } = await board(t, 320);
  Object.assign(stats, { mounted: false, usbState: 'waiting' });
  await page.fill('#password', password);
  await page.click('#submit');
  await page.waitForSelector('#empty');
  assert(await page.isHidden('#files'));
  const name = 'x'.repeat(210) + ' & résumé.txt';
  files.set(name, Buffer.alloc(0));
  Object.assign(stats, { mounted: true, usbState: 'mounted', generation: 24 });
  await page.click('#refresh');
  await page.getByRole('link', {name, exact: true}).waitFor();
  await fits(page);
});

for (const width of [390, 1280]) {
  test('integrated terminal and file access work at ' + width + 'px', async t => {
    const { page, files, stats } = await board(t, width);
    await signIn(page);
    await fits(page);
    assert(await page.isHidden('#upload'));
    assert(await page.isDisabled('#standalone'));
    await page.click('#start');
    await page.waitForSelector('#live');
    if (await page.isHidden('#command')) await page.click('#console summary');
    await page.fill('#command', 'hello from browser');
    await page.press('#command', 'Enter');
    await page.waitForFunction(() => document.querySelector('#terminal').textContent.includes('Received: hello from browser'));
    await fits(page);

    page.once('dialog', d => d.accept());
    await page.click('#writeMode');
    await page.waitForSelector('#upload:enabled');
    assert(stats.writable);
    const name = 'binary & 42.bin';
    await page.setInputFiles('#file', {name, mimeType: 'application/octet-stream', buffer: payload});
    await page.click('#upload');
    const link = page.getByRole('link', { name, exact: true });
    await link.waitFor();
    assert.deepEqual(files.get(name), payload);
    await page.fill('#filter', 'binary');
    assert.equal(await page.locator('#rows tr:visible').count(), 1);
    await fits(page);
    await page.click('#writeMode');
    await page.waitForSelector('#upload', {state: 'hidden'});
    assert(!stats.writable);
    await downloadFile(page, name, payload);

    await page.click('#stop');
    await page.waitForSelector('#start:enabled');
    page.once('dialog', d => d.accept());
    await page.click('#writeMode');
    await page.waitForSelector('#upload:enabled');
    await page.check('#rows input[value="' + name + '"]');
    page.once('dialog', d => d.accept());
    await page.click('#deletes');
    await link.waitFor({state: 'detached'});
    assert.deepEqual([...files.keys()], ['example.txt']);
    await page.click('#eject');
    await page.waitForSelector('#empty');
    assert(await page.isHidden('#files'));
    assert(!stats.mounted);
    await fits(page);
  });
}
