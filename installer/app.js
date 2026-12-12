import { ESPLoader, Transport } from 'esptool-js';
import { md5 } from '@noble/hashes/legacy';
import { bytesToHex } from '@noble/hashes/utils';

const $ = id => document.getElementById(id);
const images = IMAGES;
const supported = window.isSecureContext && !!navigator.serial;
const encoder = new TextEncoder();
const pause = ms => new Promise(resolve => setTimeout(resolve, ms));
let busy = false;
let selected;
let installedMac;

function message(text, error = false) {
  $('message').textContent = text;
  $('message').classList.toggle('error', error);
}
function controls() {
  for (const el of document.querySelectorAll('button,input')) el.disabled = busy || !supported;
  $('flash').disabled = busy || !supported || !$('consent').checked;
}
const secrets = [...document.querySelectorAll('.secret button')];
function visibility(button, show) {
  const input = $(button.getAttribute('aria-controls'));
  input.type = show ? 'text' : 'password';
  button.textContent = show ? 'Hide' : 'Show';
  button.setAttribute('aria-label', button.textContent + ' ' + input.labels[0].textContent);
}
for (const button of secrets) {
  button.onclick = () => visibility(button, $(button.getAttribute('aria-controls')).type === 'password');
}
function tab(wifi) {
  for (const button of secrets) visibility(button, false);
  $('install').hidden = wifi;
  $('wifi').hidden = !wifi;
  $('wifiTab').setAttribute('aria-pressed', String(wifi));
  $('installTab').setAttribute('aria-pressed', String(!wifi));
}
$('installTab').onclick = () => tab(false);
$('wifiTab').onclick = () => tab(true);
$('consent').onchange = controls;
$('version').textContent = images.at(-1).sha256.slice(0, 12);
controls();
if (!supported) message('Open this page over HTTPS or localhost in desktop Chrome or Edge with Web Serial enabled.', true);
window.addEventListener('beforeunload', event => {
  if (busy) {event.preventDefault(); event.returnValue = true;}
});

async function action(fn) {
  if (busy || !supported) return;
  busy = true;
  controls();
  $('open').hidden = true;
  $('progress').hidden = true;
  try { await fn(); }
  catch (err) {
    message(err.name === 'NotFoundError' ? 'No USB port selected.' :
      err.message + ' Close serial monitors and check the UART cable before retrying.', true);
  } finally {
    busy = false;
    controls();
  }
}

async function loadImage({name, address, sha256, size, encoded}) {
  const data = Uint8Array.from(atob(encoded), c => c.charCodeAt(0));
  const digest = bytesToHex(new Uint8Array(await crypto.subtle.digest('SHA-256', data)));
  if (data.length !== size || digest !== sha256) throw Error('Image integrity check failed for ' + name);
  return {address, data};
}

async function install() {
  if (!$('consent').checked) return;
  selected = undefined;
  installedMac = undefined;
  const port = await navigator.serial.requestPort();
  message('Checking firmware files…');
  const fileArray = await Promise.all(images.map(loadImage));
  const transport = new Transport(port);
  const terminal = {clean(){}, write(){}, writeLine(){}};
  const loader = new ESPLoader({transport, baudrate:460800, terminal});
  try {
    message('Checking chip and flash memory…');
    await loader.main();
    if (loader.chip.CHIP_NAME !== 'ESP32-S3' || await loader.detectFlashSize() !== '16MB' ||
        await loader.chip.getPsramCap(loader) !== 1)
      throw Error('This installer requires an ESP32-S3 N16R8. No flash written.');
    const security = await loader.getSecurityInfo();
    if (security.flags & 5 || security.flashCryptCnt)
      throw Error('Protected devices require their original provisioning tools.');
    const mac = (await loader.chip.readMac(loader)).toLowerCase();
    if (!confirm('Flash ESP32-S3 ' + mac + '?\n\nThis will overwrite the existing program, bootloader and partition table. Your current code will stop running. Back up anything you need first.\n\nThis does not securely erase all stored data. Continue?')) {
      message('Installation cancelled. No flash written.');
      return;
    }
    $('progress').hidden = false;
    $('progress').value = 0;
    const sizes = images.map(i => i.size);
    const sum = list => list.reduce((a,b) => a+b,0);
    await loader.writeFlash({
      fileArray, flashMode:'keep', flashFreq:'keep', flashSize:'keep',
      eraseAll:false, compress:true, calculateMD5Hash: data => bytesToHex(md5(data)),
      reportProgress(index, written, total) {
        const fraction = Math.min(1, written / Math.max(1,total));
        $('progress').value = 99*(sum(sizes.slice(0,index))+fraction*sizes[index])/sum(sizes);
        message('Writing and verifying ' + images[index].name + ' · ' + mac);
      }
    });
    $('progress').value = 100;
    installedMac = mac.replaceAll(':','');
    selected = port;
    $('consent').checked = false;
    tab(true);
    message('Flash verified on ' + mac + '. Keep the board connected for Wi-Fi setup.');
  } finally {
    try { if (loader.chip) await loader.after('hard_reset'); }
    finally { await transport.disconnect(); }
  }
}

// Wait for a known firmware response before sending any secrets. Trim boot
// output to a bounded window and never render raw UART bytes in the page.
async function configure(save) {
  let command, noLogin;
  if (save) {
    const fields = [$('ssid').value, $('key').value, $('admin').value];
    if (fields[1] !== $('keyAgain').value) return message('Wi-Fi passwords do not match.', true);
    if (fields[2] !== $('adminAgain').value) return message('Dashboard passwords do not match.', true);
    const lengths = fields.map(v => encoder.encode(v).length);
    if (fields.some(v => /[\0\t\r\n]/.test(v)) || !lengths[0] || lengths[0] > 32)
      return message('Use a network name of 1–32 bytes and avoid tabs and line breaks.', true);
    if (lengths[1] && (lengths[1] < 8 || lengths[1] > 63))
      return message('Use 8–63 bytes for Wi-Fi or leave both fields blank for an open network.', true);
    if (lengths[2] > 63) return message('The dashboard password exceeds 63 bytes.', true);
    noLogin = !fields[2];
    command = encoder.encode((fields[2] ? 'STA\t' : 'PUBLIC\t') + fields.join('\t') + '\n');
    for (const button of secrets) visibility(button, false);
  }
  const port = selected || await navigator.serial.requestPort();
  message('Identifying the connected Storage Hub…');
  await port.open({baudRate:115200});
  const reader = port.readable.getReader();
  const writer = port.writable.getWriter();
  const decoder = new TextDecoder();
  let timeout, query;
  try {
    let pending = '';
    let sent = false;
    let retries = 0;
    let saved = false;
    timeout = setTimeout(() => reader.cancel().catch(()=>{}), 50000);
    // USB bridges can leave a board in the ROM loader after installation.
    // Pulse EN with BOOT released, then wait for a complete firmware response.
    await port.setSignals({dataTerminalReady:false, requestToSend:true});
    await pause(120);
    await port.setSignals({dataTerminalReady:false, requestToSend:false});
    const request = () => writer.write(encoder.encode('\nSTATUS\n')).catch(()=>{});
    await pause(1200);
    await request();
    query = setInterval(request, 3000);
    while (true) {
      const {done, value} = await reader.read();
      if (done) throw Error('No dashboard address received. Check the 2.4 GHz network and retry Wi-Fi setup.');
      pending = (pending + decoder.decode(value,{stream:true})).slice(-4096);
      const lines = pending.split('\n');
      pending = lines.pop();
      for (const line of lines) {
        if (sent && !saved && line.includes('[NET] USB busy.') && retries++ < 3) {
          message('Waiting for USB storage to finish starting…');
          await pause(1500);
          await writer.write(command);
          continue;
        }
        if (line.includes('Invalid settings') || line.includes('USB busy')) throw Error('Board could not save settings.');
        if (line.includes('[NET] Settings saved.')) saved = true;
        const match = line.trim().match(/^\[NET\] hub-([a-f0-9]{12})(?:\.local http:\/\/(\d{1,3}(?:\.\d{1,3}){3})\/| (?:connecting|setup))$/);
        if (!match) continue;
        const [, mac, ip] = match;
        if (installedMac && mac !== installedMac) throw Error('The attached board changed. Select it again.');
        if (save && !sent) {
          const warning = (!$('key').value ? '\n\nThe board will join an open Wi-Fi network.' : '') +
            (!$('admin').value ? '\n\nDashboard login will be OFF. Anyone who can reach the board can browse and download files.' : '');
          if (!confirm('Save Wi-Fi and dashboard settings to hub-' + mac + ' and restart it?' + warning)) {
            message('Setup cancelled. No settings changed.');
            return;
          }
          await writer.write(command);
          for (const id of ['key', 'keyAgain', 'admin', 'adminAgain']) $(id).value = '';
          sent = true;
          message('Waiting for hub-' + mac + ' to join Wi-Fi…');
        } else if (ip && (!save || saved) && ip.split('.').every(n => Number(n)<=255)) {
          $('open').href = 'http://' + ip + '/';
          $('open').hidden = false;
          message('hub-' + mac + '.local · ' + ip + (save && noLogin ? ' · Login off' : ' · Open from the same network.'));
          return;
        } else if (!save && line.trim().endsWith(' setup')) {
          message('hub-' + mac + ' is ready for Wi-Fi setup.');
          return;
        }
      }
    }
  } finally {
    clearInterval(query);
    clearTimeout(timeout);
    command?.fill(0);
    writer.releaseLock();
    await reader.cancel().catch(()=>{});
    reader.releaseLock();
    await port.close();
    selected = installedMac = undefined;
  }
}
$('flash').onclick = () => action(install);
$('wifi').onsubmit = event => {event.preventDefault(); action(() => configure(true));};
$('status').onclick = () => action(() => configure(false));
