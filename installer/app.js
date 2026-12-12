import { validateProgram, validateIntegrated } from './program.mjs';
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
  for (const el of document.querySelectorAll('button,input')) {
    el.disabled = busy || (!supported && !el.closest('.tabs') && el.id !== 'downloadWorkspace');
  }
  $('flash').disabled = busy || !supported || !$('consent').checked;
}
const feedback = document.querySelector('.feedback');
$('unsupported').hidden = supported;
$('guestAccess').onchange = () => { $('publicRisk').hidden = !$('guestAccess').checked; };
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
function tab(name) {
  for (const button of secrets) visibility(button, false);
  if (name !== 'install') {
    $('consent').checked = false;
    controls();
  }
  const inline = name === 'install' && $('setup').checked;
  $(inline ? 'inline' : 'settings').append($('wifi'));
  for (const id of ['install','wifi','program']) {
    $(id).hidden = id !== name && !(inline && id === 'wifi');
    $(id+'Tab').setAttribute('aria-pressed', String(id === name));
  }
  $('save').hidden = $('status').hidden = inline;
}
for (const id of ['install','wifi','program']) $(id+'Tab').onclick = () => tab(id);
$('setup').onchange = () => tab('install');
function hostname() {
  return $('directory').checked ? 'storage' : 'storage-' + ($('user').value || 'office');
}
function preview() {
  $('address').textContent = hostname()+'.local on networks with mDNS. Use the IP address if local names fail.';
}
$('user').oninput = $('directory').onchange = preview;
preview();
$('consent').onchange = controls;
function displayImage() {
  const custom = $('integrated').files[0];
  $('resetImage').hidden = !custom;
  $('imageName').textContent = custom ? 'Integrated firmware' : 'Standard firmware';
  $('imageHint').textContent = custom ? 'Local file selected' : 'Storage OS with GPIO monitor';
  $('version').textContent = custom ? custom.name : images.at(-1).sha256.slice(0,12);
  $('consent').checked = false;
  controls();
}
$('integrated').onchange = displayImage;
$('resetImage').onclick = () => {
  $('integrated').value = '';
  displayImage();
  $('integrated').focus();
};
displayImage();
controls();
if (!supported) message('Open this page over HTTPS or localhost in desktop Chrome or Edge with Web Serial enabled.', true);
window.addEventListener('beforeunload', event => {
  if (busy) {event.preventDefault(); event.returnValue = true;}
});

async function action(fn, requiresSerial = true) {
  if (busy || (requiresSerial && !supported)) return;
  for (const button of secrets) visibility(button, false);
  $('verified').hidden = true;
  busy = true;
  feedback.dataset.state = 'busy';
  message(requiresSerial ? 'Choose the COM / UART port for your board.' : 'Preparing download…');
  controls();
  $('local').hidden = $('open').hidden = true;
  $('progress').hidden = true;
  feedback.scrollIntoView({block:'nearest'});
  try { await fn(); }
  catch (err) {
    const cancelled = err.name === 'NotFoundError';
    const hint = ['NetworkError','InvalidStateError'].includes(err.name)
      ? ' Close serial monitors and check the COM cable before retrying.' : '';
    message(cancelled ? 'No USB port selected. No changes made.' : err.message + hint, !cancelled);
    $('progress').hidden = true;
  } finally {
    selected = installedMac = undefined;
    busy = false;
    const result = $('message');
    const cancelled = /cancelled|^No USB port|^No access changes/i.test(result.textContent);
    feedback.dataset.state = result.classList.contains('error') ? 'error' : cancelled ? 'idle' : 'done';
    controls();
    feedback.scrollIntoView({block:'nearest'});
  }
}

async function loadImage({name, address, sha256, size, encoded}) {
  const data = Uint8Array.from(atob(encoded), c => c.charCodeAt(0));
  const digest = bytesToHex(new Uint8Array(await crypto.subtle.digest('SHA-256', data)));
  if (data.length !== size || digest !== sha256) throw Error('Image integrity check failed for ' + name);
  return {address, data, name};
}

async function programImage() {
  const file = $('binary').files[0];
  if (file && file.size > 0x400000) throw Error('Program exceeds 4 MiB.');
  const data = file ? new Uint8Array(await file.arrayBuffer()) : Uint8Array.from(atob(DEMO), c => c.charCodeAt(0));
  const digest = await validateProgram(data);
  return {data, digest, address:0x410000, name:file?.name || 'USB Inspect'};
}

async function install(mode = 'install') {
  const full = mode === 'install';
  if (full && !$('consent').checked) return;
  const setup = full && $('setup').checked;
  if (setup) settings();
  selected = undefined;
  installedMac = undefined;
  const port = await navigator.serial.requestPort();
  message('Checking firmware files…');
  const program = mode === 'launch' ? await programImage() : null;
  const bundle = await Promise.all(images.map(loadImage));
  const custom = $('integrated').files[0];
  if (custom) {
    if (custom.size > 0x400000) throw Error('The integrated image exceeds 4 MiB.');
    const data = new Uint8Array(await custom.arrayBuffer());
    await validateIntegrated(data);
    bundle[3] = {data,address:0x10000,name:custom.name};
  }
  let fileArray = bundle;
  let installedAddress;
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
    if (!full) {
      for (const {address,data} of [bundle[1],bundle[3]]) {
        if (await loader.flashMd5sum(address,data.length) !== bytesToHex(md5(data)))
          throw Error('Storage OS or partition layout differs. Use the matching installer for this board.');
      }
      // Reset boot selection before touching slot 1, even if power fails during upload.
      fileArray = program ? [bundle[2], program] : [bundle[2]];
    }
    const prompt = program ? 'Replace slot 1 on ' + mac + ' and start ' + program.name +
      '?\nThis replaces the previous app or OTA backup. Unplug storage first.\nOnly continue with a trusted program. It can erase Storage OS and access all data.' :
      'Select Storage OS on ' + mac + '? This resets OTA boot selection. Unplug storage first.';
    if (!confirm(!full ? prompt : 'Flash ESP32-S3 ' + mac + '?' + (custom ? '\nIntegrated image: '+custom.name+'\nIt has full access to settings and drives.' : '') + '\n\nThis will overwrite the existing program, bootloader and partition table. Your current code will stop running. Back up anything you need first.\n\nSaved settings and data may remain. Unplug storage and keep power connected during flashing. Continue?')) {
      message('Installation cancelled. No flash written.');
      return;
    }
    $('progress').hidden = false;
    $('progress').value = 0;
    const sizes = fileArray.map(i => i.data.length);
    const sum = list => list.reduce((a,b) => a+b,0);
    await loader.writeFlash({
      fileArray, flashMode:'keep', flashFreq:'keep', flashSize:'keep',
      eraseAll:false, compress:true, calculateMD5Hash: data => bytesToHex(md5(data)),
      reportProgress(index, written, total) {
        const fraction = Math.min(1, written / Math.max(1,total));
        $('progress').value = 99*(sum(sizes.slice(0,index))+fraction*sizes[index])/sum(sizes);
        const percent = Math.floor($('progress').value);
        message(percent + '% · Writing and verifying ' + fileArray[index].name + '. Keep the board connected.');
      }
    });
    $('progress').value = 100;
    $('verified').textContent = 'Flash verified on ' + mac + '.';
    $('verified').hidden = !full;
    installedAddress = mac;
    installedMac = mac.replaceAll(':','');
    selected = port;
    $('consent').checked = false;
    if (full) tab('wifi');
    message('Flash verified on ' + mac + '. Keep the board connected for Wi-Fi setup.');
  } finally {
    try { if (loader.chip) await loader.after('hard_reset'); }
    finally { await transport.disconnect(); }
  }
  // A few USB bridges stay in download mode after the loader disconnects.
  // Pulse EN and confirm a real boot even when retaining existing settings.
  await configure(setup,program?.digest);
  if (full && !$('message').classList.contains('error')) {
    message('Flash verified on '+installedAddress+'. '+$('message').textContent);
    $('verified').hidden = true;
  }
}

// Wait for a known firmware response before sending any secrets. Trim boot
// output to a bounded window and never render raw UART bytes in the page.
function settings() {
  const user = $('user').value;
  if (!/^[a-z0-9](?:[a-z0-9-]{0,18}[a-z0-9])?$/.test(user)) throw Error('Enter a valid login ID.');
  const fields = [$('ssid').value, $('key').value, $('admin').value];
  if (fields[1] !== $('keyAgain').value) throw Error('Wi-Fi passwords do not match.');
  if (fields[2] !== $('adminAgain').value) throw Error('Dashboard passwords do not match.');
  if (!fields[2] && !$('guestAccess').checked)
    throw Error('Set a dashboard password or explicitly allow public read-only access.');
  if (fields[2] && $('guestAccess').checked)
    throw Error('Uncheck public access to use a dashboard password.');
  const lengths = fields.map(v => encoder.encode(v).length);
  if (fields.some(v => /[\0\t\r\n]/.test(v)) || !lengths[0] || lengths[0] > 32)
    throw Error('Use a network name of 1–32 bytes and avoid tabs and line breaks.');
  if (lengths[1] && (lengths[1] < 8 || lengths[1] > 63))
    throw Error('Use 8–63 bytes for Wi-Fi or leave both fields blank for an open network.');
  if (lengths[2] > 63) throw Error('The dashboard password exceeds 63 bytes.');
  return [fields[2] ? 'USER' : 'GUEST',user,Number($('directory').checked),...fields].join('\t')+'\n';
}

async function configure(save, digest, permission) {
  const command = save ? encoder.encode(settings()) : undefined;
  const port = selected || await navigator.serial.requestPort();
  selected = undefined;
  message('Identifying the connected Storage Hub…');
  const decoder = new TextDecoder();
  let timeout, query, reader, writer, opened=false;
  try {
    await port.open({baudRate:115200});
    opened=true;
    reader = port.readable.getReader();
    writer = port.writable.getWriter();
    let pending = '';
    let sent = false;
    let retries = 0;
    let saved = false;
    let access = '';
    timeout = setTimeout(() => reader.cancel().catch(()=>{}), 50000);
    // USB bridges can leave a board in the ROM loader after installation.
    // Pulse EN with BOOT released, then wait for a complete firmware response.
    if (!permission) {
      await port.setSignals({dataTerminalReady:false, requestToSend:true});
      await pause(120);
    }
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
        if (line.trim() === '[ACCESS] guest') access = 'Login off · public read-only access';
        if (line.trim() === '[ACCESS] private') access = 'Login required';
        if (save && sent && !saved && line.includes('[NET] USB busy.') && retries++ < 3) {
          message('Waiting for USB storage to finish starting…');
          await pause(1500);
          await writer.write(command);
          continue;
        }
        if (line.includes('Invalid settings') || line.includes('USB busy')) throw Error('Board could not save settings.');
        if (line.includes('[NET] Settings saved.')) saved = true;
        if (permission && sent && line.startsWith('[APP]')) {
          if (line.includes('Workspace opened') && permission === 'WORKSPACE') message('Workspace opened read-only. Choose Enable writes to save files.');
          else if (line.includes('Writes enabled') && permission === 'ON') message('Writes enabled for this volume. Refresh the dashboard.');
          else if (line.includes('Writes disabled') && permission === 'OFF') message('Shared Wi-Fi writes disabled.');
          else throw Error('Access unchanged. Check the drive format and write support.');
          return;
        }
        if (digest && sent && line.startsWith('[APP]')) {
          if (!line.includes('Starting app1.')) throw Error('Program launch refused by Storage OS.');
          message('Program verified and selected. Restarting into slot 1.');
          return;
        }
        const match = line.trim().match(/^\[HUB2\] hub-([a-f0-9]{12}) ([a-z0-9-]{1,31}) (offline|\d{1,3}(?:\.\d{1,3}){3}) ([a-z0-9-]{1,20})$/);
        if (!save && !digest && !permission && /^\[NET\] hub-[a-f0-9]{12} setup$/.test(line.trim())) {
          message('Storage OS is ready for Wi-Fi setup.');
          return;
        }
        if (!match) continue;
        const [, mac, host, ip, user] = match;
        if (installedMac && mac !== installedMac) throw Error('The attached board changed. Select it again.');
        if (permission) {
          if (sent) continue;
          if (ip === 'offline') throw Error('Connect the board to Wi-Fi first.');
          const operation = permission === 'WORKSPACE' ? 'Open HUBSTORE.IMG read-only' : 'Set Wi-Fi writes '+permission;
          if (!confirm(operation+' for '+user+' on hub-'+mac+'? Only use backed-up media on a trusted network.')) {
            message('No access changes requested.');
            return;
          }
          sent = true;
          await writer.write(encoder.encode('WRITE '+permission+'\n'));
          continue;
        }
        if (digest) {
          if (!sent) await writer.write(encoder.encode('RUN\t'+digest+'\n'));
          sent = true;
          continue;
        }
        if (save && !sent) {
          const warning = (!$('key').value ? '\n\nThe board will join an open Wi-Fi network.' : '') +
            (!$('admin').value ? '\n\nDashboard login will be OFF. Anyone who can reach the board can browse and download files.' : '');
          if (!confirm('Save Wi-Fi and dashboard settings to hub-' + mac + ' and restart it?\nLogin ID: ' +
            $('user').value + '\nAddress: ' + hostname() + '.local' + warning)) {
            message('Setup cancelled. No settings changed.');
            return;
          }
          await writer.write(command);
          $('guestAccess').checked = false;
          $('publicRisk').hidden = true;
          access = '';
          for (const id of ['key', 'keyAgain', 'admin', 'adminAgain']) $(id).value = '';
          sent = true;
          message('Waiting for hub-' + mac + ' to join Wi-Fi…');
        } else if (ip !== 'offline' && (!save || (saved && user === $('user').value && host === hostname())) && ip.split('.').every(n => Number(n)<=255)) {
          $('open').href = 'http://' + ip + '/';
          $('open').hidden = false;
          $('local').href = 'http://'+host+'.local/dashboard';
          $('local').textContent = host+'.local';
          $('local').hidden = false;
          message('hub-' + mac + ' · ID ' + user + ' · IP ' + ip + (access ? ' · '+access : '') + ' · Open from the same network.');
          return;
        }
      }
    }
  } finally {
    clearInterval(query);
    clearTimeout(timeout);
    command?.fill(0);
    writer?.releaseLock();
    if (reader) {
      await reader.cancel().catch(()=>{});
      reader.releaseLock();
    }
    if (opened) await port.close();
  }
}
$('flash').onclick = () => action(install);
for (const mode of ['launch','restore']) $(mode).onclick = () => action(() => install(mode));
$('wifi').onsubmit = event => {event.preventDefault(); if (!$('save').hidden) action(() => configure(true));};
$('status').onclick = () => action(() => configure(false));

$('enableWrites').onclick = () => action(() => configure(false, undefined, 'ON'));
$('disableWrites').onclick = () => action(() => configure(false, undefined, 'OFF'));
$('openWorkspace').onclick = () => action(() => configure(false, undefined, 'WORKSPACE'));
$('downloadWorkspace').onclick = () => action(async () => {
  const gzip = Uint8Array.from(atob(WORKSPACE), c => c.charCodeAt(0));
  const stream = new Blob([gzip]).stream().pipeThrough(new DecompressionStream('gzip'));
  const image = await new Response(stream).blob();
  if (image.size !== 8396800) throw Error('Invalid workspace size.');
  const link = document.createElement('a');
  link.href = URL.createObjectURL(image);
  link.download = 'HUBSTORE.IMG';
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 60000);
  message('Copy HUBSTORE.IMG to an NTFS test stick. Keep any existing workspace intact.');
}, false);
