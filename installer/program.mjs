import { bytesToHex } from '@noble/hashes/utils';

// The bootloader performs its own validation before boot selection.
export async function validateProgram(data) {
  const view = new DataView(data.buffer,data.byteOffset,data.byteLength);
  if (data.length < 320 || data.length > 0x400000 || data.length % 16 ||
      data[0] !== 0xe9 || data[1] < 1 || data[1] > 16 || data[23] !== 1 ||
      view.getUint16(12,true) !== 9 || view.getUint32(32,true) !== 0xabcd5432)
    throw Error('Select a standalone ESP32-S3 application with an appended SHA-256.');
  let offset = 24, checksum = 0xef;
  for (let i=0; i<data[1]; ++i) {
    if (offset+8 > data.length-32) throw Error('Truncated segment.');
    const size = view.getUint32(offset+4,true);
    offset += 8;
    if (offset+size > data.length-32) throw Error('Invalid segment size.');
    for (const byte of data.subarray(offset,offset+size)) checksum ^= byte;
    offset += size;
  }
  const digest = bytesToHex(new Uint8Array(await crypto.subtle.digest('SHA-256',data.subarray(0,-32))));
  if ((offset | 15) !== data.length-33 || checksum !== data.at(-33) || digest !== bytesToHex(data.slice(-32)))
    throw Error('Application integrity check failed.');
  return digest;
}

export async function validateIntegrated(data) {
  await validateProgram(data);
  // A format marker prevents accidental selection. It is not a signature.
  if (!new TextDecoder('latin1').decode(data).includes('STORAGE_OS_INTEGRATED_V1:'))
    throw Error('Expected a combined Storage OS image. Use Programs for a standalone binary.');
}
