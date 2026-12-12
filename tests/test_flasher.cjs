// SPDX-License-Identifier: GPL-3.0-or-later
// The flasher's DFU code against a simulated STM32 DfuSe bootloader.
// The model follows AN3156: commands on block 0, data on block n at
// pointer + (n - 2) * transfer size, uploads only from idle, flash that can
// only clear bits until a page is erased.
const assert = require('assert');
const fs = require('fs');
const F = require('../flasher/dfu.js');

const IDLE = 2, DNBUSY = 4, DNLOAD_IDLE = 5, MANIFEST = 7, UPLOAD_IDLE = 9, ERROR = 10;

class FakeBootloader {
  constructor() {
    this.flash = new Uint8Array(F.FLASH_SIZE);
    for (let i = 0; i < this.flash.length; ++i) this.flash[i] = (i * 7 + (i >> 8)) & 0xff;
    this.state = IDLE; this.status = 0; this.pointer = F.FLASH; this.pending = null;
    this.erased = new Set(); this.left = false; this.opened = false;
    this.stuck = -1;            // flash offset of a cell that loses bit 0
    this.readProtected = false;
    this.configuration = null;
    this.layout = '@Internal Flash  /0x08000000/064*0002Kg';
  }
  async open() { this.opened = true; }
  async close() { this.opened = false; }
  async selectConfiguration(n) {
    this.configuration = { configurationValue: n, interfaces: [{ interfaceNumber: 0,
      alternates: [{ alternateSetting: 0, interfaceName: this.layout }] }] };
  }
  async claimInterface(n) { assert.strictEqual(n, 0); }
  async selectAlternateInterface(i, alt) { assert.deepStrictEqual([i, alt], [0, 0]); }

  async controlTransferOut(setup, data) {
    assert(this.opened && setup.requestType === 'class' && setup.recipient === 'interface');
    const bytes = data ? new Uint8Array(data.buffer || data, data.byteOffset || 0, data.byteLength) : new Uint8Array(0);
    if (setup.request === 4) {                       // CLRSTATUS
      this.state = IDLE; this.status = 0;
    } else if (setup.request === 6) {                // ABORT
      this.state = IDLE;
    } else if (setup.request === 1) {                // DNLOAD
      if (this.state !== IDLE && this.state !== DNLOAD_IDLE) { this.state = ERROR; this.status = 15; return { status: 'ok' }; }
      this.pending = { value: setup.value, bytes: bytes.slice() };
      this.state = DNBUSY;                           // carried out on GETSTATUS
    } else assert.fail('unexpected request ' + setup.request);
    return { status: 'ok' };
  }

  run() {
    const { value, bytes } = this.pending;
    this.pending = null;
    const fail = (code) => { this.state = ERROR; this.status = code; };
    if (value === 0 && bytes.length === 0) { this.state = MANIFEST; this.left = true; return; }
    if (value === 0) {
      const address = new DataView(bytes.buffer).getUint32(1, true);
      if (bytes[0] === 0x21) this.pointer = address;
      else if (bytes[0] === 0x41) {
        if (this.readProtected) return fail(11);
        const off = address - F.FLASH;
        if (off < 0 || off >= F.FLASH_SIZE || off % F.PAGE) return fail(8);
        this.flash.fill(0xff, off, off + F.PAGE);
        this.erased.add(off / F.PAGE);
      } else return fail(15);
    } else {
      const off = this.pointer - F.FLASH + (value - 2) * F.BLOCK;
      if (off < 0 || off + bytes.length > F.FLASH_SIZE) return fail(8);
      for (let i = 0; i < bytes.length; ++i) {
        this.flash[off + i] &= bytes[i];             // flash only clears bits
        if (off + i === this.stuck) this.flash[off + i] &= 0xfe;
      }
    }
    this.state = DNLOAD_IDLE;
  }

  async controlTransferIn(setup, length) {
    assert(this.opened);
    if (setup.request === 3) {                       // GETSTATUS
      const reply = new Uint8Array([this.status, 1, 0, 0, this.state, 0]);
      if (this.state === DNBUSY) this.run();         // the first poll reports busy
      return { status: 'ok', data: new DataView(reply.buffer) };
    }
    assert.strictEqual(setup.request, 2);            // UPLOAD
    assert(this.state === IDLE || this.state === UPLOAD_IDLE, 'upload from state ' + this.state);
    const off = this.pointer - F.FLASH + (setup.value - 2) * F.BLOCK;
    this.state = UPLOAD_IDLE;
    return { status: 'ok', data: new DataView(this.flash.slice(off, off + length).buffer) };
  }
}

function image(length) {
  const b = new Uint8Array(length);
  for (let i = 0; i < length; ++i) b[i] = (i * 13 + 5) & 0xff;
  const v = new DataView(b.buffer);
  v.setUint32(0, 0x20000200, true);
  v.setUint32(4, 0x080001c1, true);
  b.set(Buffer.from('Version: Field-test\0'), 4096);
  return b;
}

(async () => {
  // Image checks never need a device.
  const good = image(90001);
  assert.strictEqual(F.checkImage(good), null);
  assert.strictEqual(F.imageVersion(good), 'Field-test');
  assert.match(F.checkImage(image(F.APP_SIZE + 1)), /larger/);
  assert.match(F.checkImage(new Uint8Array(100)), /too small/);
  assert.match(F.checkImage(new Uint8Array(5000)), /does not look/);
  const thumb = image(5000); new DataView(thumb.buffer).setUint32(4, 0x080001c0, true);
  assert.match(F.checkImage(thumb), /does not look/);
  assert.strictEqual(await F.sha256(new Uint8Array([97, 98, 99])),
    'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad');

  // Backup reads everything and changes nothing.
  let dev = new FakeBootloader();
  const original = dev.flash.slice();
  let dfu = new F.Dfu(dev);
  await dfu.open();
  let ticks = 0;
  const saved = await F.backup(dfu, () => ++ticks);
  assert.deepStrictEqual(saved, original);
  assert.deepStrictEqual(dev.flash, original);
  assert.strictEqual(ticks, 64);
  assert.strictEqual(dev.erased.size, 0);

  // Install erases only the pages the image covers and leaves the settings alone.
  const phases = new Set();
  await F.install(dfu, good, (phase) => phases.add(phase));
  assert.deepStrictEqual([...phases], ['write', 'verify']);
  assert.deepStrictEqual(dev.flash.slice(0, good.length), good);
  const pages = Math.ceil(good.length / F.PAGE);
  assert.deepStrictEqual([...dev.erased].sort((a, b) => a - b), [...Array(pages).keys()]);
  assert(pages * F.PAGE <= F.APP_SIZE);
  assert.deepStrictEqual(dev.flash.slice(F.APP_SIZE), original.slice(F.APP_SIZE));
  assert(!dev.left);
  await dfu.leave();
  assert(dev.left);

  // A bad image is refused before anything is erased.
  dev = new FakeBootloader(); dfu = new F.Dfu(dev); await dfu.open();
  await assert.rejects(F.install(dfu, image(F.APP_SIZE + 2048)), /larger/);
  await assert.rejects(F.install(dfu, new Uint8Array(4096)), /does not look/);
  assert.strictEqual(dev.erased.size, 0);

  // A cell that does not take the data is caught by the read-back.
  dev.stuck = 12345;
  good[12345] |= 1;
  await assert.rejects(F.install(dfu, good), /does not contain what was written/);

  // Restore puts the whole backup back, settings included.
  dev.stuck = -1;
  const whole = new Uint8Array(F.FLASH_SIZE);
  whole.set(image(F.APP_SIZE));
  for (let i = F.APP_SIZE; i < whole.length; ++i) whole[i] = (i * 3) & 0xff;
  await assert.rejects(F.restore(dfu, whole.subarray(0, 1000)), /131,072/);
  await assert.rejects(F.restore(dfu, new Uint8Array(F.FLASH_SIZE)), /valid firmware/);
  await F.restore(dfu, whole);
  assert.deepStrictEqual(dev.flash, whole);
  assert.strictEqual(dev.erased.size, 64);

  // A read-protected chip gives a clear message and the session recovers.
  dev = new FakeBootloader(); dev.readProtected = true; dfu = new F.Dfu(dev); await dfu.open();
  await assert.rejects(F.install(dfu, image(8000)), /read-protected/);
  dev.readProtected = false;
  await F.install(dfu, image(8000));

  // A session that starts in an error state is cleared first.
  dev = new FakeBootloader(); dev.state = ERROR; dev.status = 10; dfu = new F.Dfu(dev);
  await dfu.open();
  assert.strictEqual(dev.state, IDLE);

  // Another STM32 in DFU mode (the H4's F303 has 128 pages) is refused untouched.
  dev = new FakeBootloader(); dev.layout = '@Internal Flash  /0x08000000/128*0002Kg'; dfu = new F.Dfu(dev);
  await assert.rejects(dfu.open(), /not a NanoVNA-H/);
  assert.strictEqual(dev.erased.size, 0);
  dev = new FakeBootloader(); dev.layout = undefined; dfu = new F.Dfu(dev);
  await dfu.open();                                  // a browser that hides the name is not blocked

  // The real build, when present, passes the image check.
  const built = 'firmware/build-cuf/ch.bin';
  if (fs.existsSync(built)) {
    const bytes = new Uint8Array(fs.readFileSync(built));
    assert.strictEqual(F.checkImage(bytes), null);
    assert.match(F.imageVersion(bytes), /^Field-/);
  }
  console.log('PASS • flasher backup, install, verify, restore, wrong chip and bad image refusals against a simulated DfuSe bootloader');
})().catch((e) => { console.error(e); process.exit(1); });
