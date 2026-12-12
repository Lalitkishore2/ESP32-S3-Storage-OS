import assert from 'node:assert/strict';
import {readFile} from 'node:fs/promises';
import {validateProgram, validateIntegrated} from './program.mjs';

const demo = await readFile('../.pio/build/usb-inspect/firmware.bin');
assert.equal(await validateProgram(demo), demo.subarray(-32).toString('hex'));
for (const index of [0, 12, 23, 31, 32, 100, demo.length-33, demo.length-1]) {
  const broken = Uint8Array.from(demo);
  broken[index] ^= 1;
  await assert.rejects(validateProgram(broken));
}
for (const length of [0, 319, demo.length-1, demo.length-16])
  await assert.rejects(validateProgram(demo.subarray(0,length)));
console.log('PASS program image checks and digest for USB launch');

await assert.rejects(validateIntegrated(demo), /combined Storage OS/);
