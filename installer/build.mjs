import { build } from 'esbuild';
import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { createHash } from 'node:crypto';
import { homedir } from 'node:os';
import { join } from 'node:path';

const firmware = '../.pio/build/esp32-s3-devkitc-1';
const framework = join(process.env.PLATFORMIO_CORE_DIR || join(homedir(), '.platformio'),
  'packages/framework-arduinoespressif32/tools/partitions');
await mkdir('dist', {recursive: true});
const images = [];
for (const [address, name, limit] of [
  [0, 'bootloader.bin', 0x8000], [0x8000, 'partitions.bin', 0x9000],
  [0xe000, 'boot_app0.bin', 0x10000], [0x10000, 'firmware.bin', 0x410000]
]) {
  const data = await readFile(join(name === 'boot_app0.bin' ? framework : firmware, name));
  if (!data.length || address + data.length > limit) throw Error('Invalid size for ' + name);
  if ((address === 0 || address === 0x10000) && (data[0] !== 0xe9 || data.readUInt16LE(12) !== 9))
    throw Error('Wrong image target');
  images.push({address, name, encoded:data.toString('base64'), size:data.length, sha256:createHash('sha256').update(data).digest('hex')});

}
const demo = await readFile('../.pio/build/usb-inspect/firmware.bin');
const workspace = await readFile('workspace.gz');
const result = await build({entryPoints:['app.js'], bundle:true, minify:true, target:'es2022',
  write:false, define:{WORKSPACE:JSON.stringify(workspace.toString('base64')),
    DEMO:JSON.stringify(demo.toString('base64')),IMAGES:JSON.stringify(images)}, legalComments:'inline'});
const js = result.outputFiles[0].text;
const css = (await readFile('style.css', 'utf8')).replaceAll('\r\n','\n');
const hash = text => "'sha256-" + createHash('sha256').update(text).digest('base64') + "'";
const revision = process.env.GITHUB_SHA || process.env.STORAGE_OS_REVISION || 'main';
if (!/^(main|[0-9a-f]{40})$/.test(revision)) throw Error('Invalid source revision');
const source = 'https://github.com/Lalitkishore2/ESP32-S3-Storage-OS/tree/' + revision;
const notices = ['NTFS-3G (GPL)\n' + await readFile('../src/filesystems/ntfs3g/PORT.md', 'utf8') +
  '\n' + await readFile('../src/filesystems/ntfs3g/COPYING', 'utf8')];
for (const file of ['esptool-js/LICENSE', '@noble/hashes/LICENSE', 'pako/LICENSE', 'atob-lite/LICENSE.md']) {
  notices.push(file + '\n' + await readFile(join('node_modules',file), 'utf8'));
}
const licenses = notices.join('\n\n').replaceAll('&','&amp;').replaceAll('<','&lt;');
// Include the reference photos in the offline installer without third-party requests.
const photo = async side => 'data:image/jpeg;base64,' +
  (await readFile('n16r8-' + side + '.jpg')).toString('base64');
const page = (await readFile('index.html', 'utf8'))
  .replace('n16r8-front.jpg', await photo('front'))
  .replace('n16r8-back.jpg', await photo('back'))
  .replace("default-src 'self'; connect-src 'self';", "default-src 'none'; img-src data:; script-src " + hash(js) + "; style-src " + hash(css) + ";")
  .replace('<link rel="stylesheet" href="style.css"><script defer src="app.js"></script>', () => '<style>' + css + '</style>')
  .replace('</main>', () => `</main><details><summary>Third-party licenses</summary><p><a href="${source}" target="_blank" rel="noopener noreferrer">Firmware source and build instructions</a></p><pre>` + licenses + '</pre></details>')
  .replace('</body>', () => '<script>' + js + '</script></body>');
await writeFile('dist/index.html', page);
console.log('Built USB installer', images.at(-1).sha256);
