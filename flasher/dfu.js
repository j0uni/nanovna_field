// SPDX-License-Identifier: GPL-3.0-or-later
// STM32 DfuSe over WebUSB for the NanoVNA-H (STM32F072xB), and the three
// jobs of the flasher: back up, install, restore. No dependencies. Runs in a
// browser and, for tests, under Node with a simulated device.
(function (root) {
  'use strict';

  const FLASH = 0x08000000;
  const FLASH_SIZE = 0x20000;      // 128 KiB
  const APP_SIZE = 0x18000;        // application; settings and calibration live above
  const PAGE = 0x800;
  const BLOCK = 2048;              // wTransferSize of the STM32 bootloader
  const USB_FILTER = { vendorId: 0x0483, productId: 0xdf11 };
  const SERIAL_FILTER = { usbVendorId: 0x0483, usbProductId: 0x5740 };

  const DNLOAD = 1, UPLOAD = 2, GETSTATUS = 3, CLRSTATUS = 4, ABORT = 6;
  const IDLE = 2, DNBUSY = 4, DNLOAD_IDLE = 5, MANIFEST = 7, ERROR = 10;

  class DfuError extends Error {}

  const sleep = (ms) => new Promise((done) => setTimeout(done, ms));

  class Dfu {
    constructor(device) {
      this.device = device;
    }

    async open() {
      const d = this.device;
      await d.open();
      if (!d.configuration) await d.selectConfiguration(1);
      await d.claimInterface(0);
      await d.selectAlternateInterface(0, 0);   // internal flash
      const name = this.memory();
      if (name && !/\/0x08000000\/0*64\*0*2K/.test(name))
        throw new DfuError('This is not a NanoVNA-H. Its chip reports a different memory layout (' +
          name.replace(/^@/, '').trim() + '), so nothing was changed.');
      await this.idle();
    }

    // The bootloader names its memory, 64 pages of 2 KiB on the STM32F072xB.
    memory() {
      const c = this.device.configuration;
      const i = c && c.interfaces && c.interfaces.find((x) => x.interfaceNumber === 0);
      const a = i && i.alternates && i.alternates.find((x) => x.alternateSetting === 0);
      return (a && a.interfaceName) || null;
    }

    async close() {
      try { await this.device.close(); } catch (e) { /* already gone */ }
    }

    async out(request, value, data) {
      const r = await this.device.controlTransferOut(
        { requestType: 'class', recipient: 'interface', request, value, index: 0 }, data);
      if (r.status !== 'ok') throw new DfuError('USB transfer failed (' + r.status + ')');
    }

    async in(request, value, length) {
      const r = await this.device.controlTransferIn(
        { requestType: 'class', recipient: 'interface', request, value, index: 0 }, length);
      if (r.status !== 'ok') throw new DfuError('USB transfer failed (' + r.status + ')');
      return new Uint8Array(r.data.buffer, r.data.byteOffset, r.data.byteLength);
    }

    async status() {
      const b = await this.in(GETSTATUS, 0, 6);
      return { status: b[0], wait: b[1] | b[2] << 8 | b[3] << 16, state: b[4] };
    }

    // Leave any error or half-finished transfer behind.
    async idle() {
      let s = await this.status();
      if (s.state === ERROR) {
        await this.out(CLRSTATUS, 0);
        s = await this.status();
      }
      if (s.state !== IDLE) {
        await this.out(ABORT, 0);
        s = await this.status();
      }
      if (s.state !== IDLE) throw new DfuError('The bootloader did not become ready (state ' + s.state + ')');
    }

    // A download block is carried out during the following status requests.
    async download(value, data, what) {
      await this.out(DNLOAD, value, data);
      let s = await this.status();
      while (s.state === DNBUSY) {
        await sleep(s.wait);
        s = await this.status();
      }
      if (s.status !== 0 || s.state !== DNLOAD_IDLE) {
        try { await this.out(CLRSTATUS, 0); } catch (e) { /* report the first error */ }
        throw new DfuError(what + ' failed (status ' + s.status + ', state ' + s.state + '). ' +
          'If the chip is read-protected it cannot be updated this way.');
      }
    }

    command(code, address) {
      const b = new Uint8Array(5);
      b[0] = code;
      new DataView(b.buffer).setUint32(1, address, true);
      return b;
    }

    async setAddress(address) {
      await this.download(0, this.command(0x21, address), 'Setting the address');
    }

    async erasePage(address) {
      await this.download(0, this.command(0x41, address), 'Erasing');
    }

    async read(address, length, progress) {
      const out = new Uint8Array(length);
      await this.idle();
      await this.setAddress(address);
      await this.out(ABORT, 0);                 // uploads start from idle
      for (let at = 0, n = 0; at < length; at += BLOCK, ++n) {
        const want = Math.min(BLOCK, length - at);
        const part = await this.in(UPLOAD, 2 + n, want);
        if (part.length !== want) throw new DfuError('Short read at ' + (address + at).toString(16));
        out.set(part, at);
        if (progress) progress(at + want, length);
      }
      await this.idle();
      return out;
    }

    // Erase the pages the data covers, then program them.
    async write(address, data, progress) {
      if (address % PAGE) throw new DfuError('Writes start on a page boundary');
      const pages = Math.ceil(data.length / PAGE);
      const total = pages + Math.ceil(data.length / BLOCK);
      let done = 0;
      await this.idle();
      for (let p = 0; p < pages; ++p) {
        await this.erasePage(address + p * PAGE);
        if (progress) progress(++done, total);
      }
      await this.setAddress(address);
      for (let at = 0, n = 0; at < data.length; at += BLOCK, ++n) {
        await this.download(2 + n, data.subarray(at, Math.min(at + BLOCK, data.length)), 'Writing');
        if (progress) progress(++done, total);
      }
      await this.idle();
    }

    // Start the application. The device drops off the bus, so errors after
    // the request are expected.
    async leave() {
      await this.idle();
      await this.setAddress(FLASH);
      try {
        await this.out(DNLOAD, 0);
        await this.status();
      } catch (e) { /* gone */ }
    }
  }

  function same(a, b) {
    if (a.length !== b.length) return false;
    for (let i = 0; i < a.length; ++i) if (a[i] !== b[i]) return false;
    return true;
  }

  // A plausible STM32F072 application: it fits below the settings area and
  // its first two words are a RAM stack pointer and a flash reset vector.
  function checkImage(bytes) {
    if (bytes.length < 1024) return 'This file is too small to be firmware.';
    if (bytes.length > APP_SIZE) return 'This file is larger than the 96 KiB the device has for firmware.';
    const v = new DataView(bytes.buffer, bytes.byteOffset, 8);
    const sp = v.getUint32(0, true), reset = v.getUint32(4, true);
    if (sp < 0x20000000 || sp > 0x20004000 || reset < FLASH || reset >= FLASH + APP_SIZE || !(reset & 1))
      return 'This file does not look like NanoVNA-H (STM32F072) firmware.';
    return null;
  }

  // Version text embedded by the build, for display only.
  function imageVersion(bytes) {
    const text = new TextDecoder('latin1').decode(bytes);
    const m = /Version: ([\x20-\x7e]{1,40})/.exec(text);
    return m ? m[1] : null;
  }

  async function sha256(bytes) {
    const digest = await (root.crypto || require('crypto').webcrypto).subtle.digest('SHA-256', bytes);
    return Array.from(new Uint8Array(digest), (b) => b.toString(16).padStart(2, '0')).join('');
  }

  // Read the whole flash twice over nothing: one pass, then a spot check of
  // the first block, so a flaky cable shows up before anything is erased.
  async function backup(dfu, progress) {
    const all = await dfu.read(FLASH, FLASH_SIZE, progress);
    const again = await dfu.read(FLASH, BLOCK);
    if (!same(all.subarray(0, BLOCK), again)) throw new DfuError('Two reads of the device disagree. Try another USB cable or port.');
    return all;
  }

  // Write the application area only and compare it with what was sent.
  // Settings and calibration above APP_SIZE are never touched.
  async function install(dfu, image, progress) {
    const problem = checkImage(image);
    if (problem) throw new DfuError(problem);
    await dfu.write(FLASH, image, (n, of) => progress && progress('write', n, of));
    const back = await dfu.read(FLASH, image.length, (n, of) => progress && progress('verify', n, of));
    if (!same(back, image)) throw new DfuError('The device does not contain what was written. Do not unplug it: run the installation again, or restore your backup.');
  }

  // Put a full backup back, settings and calibration included.
  async function restore(dfu, all, progress) {
    if (all.length !== FLASH_SIZE) throw new DfuError('A backup is exactly 131,072 bytes. This file is not one.');
    const problem = checkImage(all.subarray(0, APP_SIZE));
    if (problem) throw new DfuError('This backup does not start with valid firmware.');
    await dfu.write(FLASH, all, (n, of) => progress && progress('write', n, of));
    const back = await dfu.read(FLASH, all.length, (n, of) => progress && progress('verify', n, of));
    if (!same(back, all)) throw new DfuError('The device does not contain what was written. Do not unplug it: run the restore again.');
  }

  const api = { Dfu, DfuError, backup, install, restore, checkImage, imageVersion, sha256,
                FLASH, FLASH_SIZE, APP_SIZE, PAGE, BLOCK, USB_FILTER, SERIAL_FILTER };
  if (typeof module !== 'undefined' && module.exports) module.exports = api;
  else root.FieldDfu = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
