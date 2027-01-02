/******************************************************************************/
/* pcap.js -- represent a pcap file
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const fs = require('fs');
const cryptoLib = require('crypto');
const ipaddr = require('ipaddr.js');
const zlib = require('zlib');
const ArkimeUtil = require('../common/arkimeUtil');
const { LRUCache } = require('lru-cache');

// Compressed pcap is read in slices that end mid-frame, so the decoder must
// hand back what it has instead of failing on the truncated tail. For zstd that
// is ZSTD_e_flush: Z_SYNC_FLUSH has the value of ZSTD_e_end, which Node 24.22+
// treats as "the input must be complete" and rejects with Z_BUF_ERROR.
const ZSTD_FINISH_FLUSH = zlib.constants.ZSTD_e_flush;

const pr2name = {
  1: 'icmp',
  2: 'igmp',
  6: 'tcp',
  17: 'udp',
  47: 'gre',
  50: 'esp',
  51: 'ah',
  58: 'icmpv6',
  89: 'ospf',
  103: 'pim',
  132: 'sctp'
};

const EMPTY_BUFFER = Buffer.alloc(0);
const pcaps = new Map();

class Pcap {
  #count = 0;
  #closingTimeout = null;
  #lastMsg;

  static #etherCBs = new Map();
  static #unknownLogged = new Map();

  // --------------------------------------------------------------------------
  // Each unknown type is logged at most once a minute, a session full of them, or crafted
  // packets, would otherwise log a line for every packet that is decoded
  static #logUnknown (what, type, ...extra) {
    const key = `${what}-${type}`;
    const now = Date.now();
    let entry = Pcap.#unknownLogged.get(key);
    if (entry && now - entry.last < 60000) {
      entry.skipped++;
      return;
    }
    if (!entry) {
      if (Pcap.#unknownLogged.size >= 1000) {
        // Make room from the ones not logged in the last minute, otherwise once full nothing
        // new would ever be logged
        for (const [oldKey, old] of Pcap.#unknownLogged) {
          if (now - old.last >= 60000) { Pcap.#unknownLogged.delete(oldKey); }
        }
        if (Pcap.#unknownLogged.size >= 1000) { return; }
      }
      entry = { last: 0, skipped: 0 };
      Pcap.#unknownLogged.set(key, entry);
    }
    const skipped = entry.skipped ? [`(${entry.skipped} more since last logged)`] : [];
    entry.last = now;
    entry.skipped = 0;
    console.log('Unknown', what, type, ...extra, ...skipped, 'Please open a new protocol issue with sample pcap - https://github.com/arkime/arkime/issues/new/choose');
  }

  // --------------------------------------------------------------------------
  constructor (key) {
    this.key = key;
    this.blockCache = new LRUCache({ max: 11 });
    return this;
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  /// / High Level
  /// ///////////////////////////////////////////////////////////////////////////////

  // --------------------------------------------------------------------------
  static get (key) {
    if (pcaps.has(key)) {
      return pcaps.get(key);
    }

    const pcap = new Pcap(key);
    pcaps.set(key, pcap);
    return pcap;
  }

  // --------------------------------------------------------------------------
  static getOrOpen (info) {
    const key = `${info.node}:${info.num}`;
    if (pcaps.has(key)) {
      return pcaps.get(key);
    }

    const pcap = new Pcap(key);
    pcap.open(info);
    pcaps.set(key, pcap);
    return pcap;
  }

  // --------------------------------------------------------------------------
  // Decompress a gzip or zstd block, stopping after maxLength bytes.
  // Gzip blocks are one deflate stream separated by Z_FULL_FLUSH, so the
  // compressed slice inflates on into following blocks; everything past the
  // current block is unused, so truncating loses nothing and bounds memory.
  static decompressBlock (compression, buffer, maxLength) {
    return new Promise((resolve, reject) => {
      const stream = compression === 'gzip'
        ? zlib.createInflateRaw({ finishFlush: zlib.constants.Z_SYNC_FLUSH })
        : zlib.createZstdDecompress({ finishFlush: ZSTD_FINISH_FLUSH });
      const chunks = [];
      let len = 0;
      let done = false;

      const finish = () => {
        if (done) { return; }
        done = true;
        stream.destroy();
        const out = Buffer.concat(chunks, len);
        resolve(out.length > maxLength ? out.subarray(0, maxLength) : out);
      };

      stream.on('data', (chunk) => {
        if (done) { return; }
        chunks.push(chunk);
        len += chunk.length;
        if (len >= maxLength) { finish(); }
      });
      stream.on('end', finish);
      stream.on('error', (err) => {
        if (done) { return; }
        done = true;
        reject(err);
      });
      stream.end(buffer);
    });
  }

  // --------------------------------------------------------------------------
  // Sync gzip or zstd decompress of the longest prefix of buffer that fits in maxLength bytes
  static decompressPrefixSync (compression, buffer, maxLength) {
    let len = buffer.length;
    while (true) {
      try {
        const input = buffer.subarray(0, len);
        return compression === 'gzip'
          ? zlib.gunzipSync(input, { finishFlush: zlib.constants.Z_SYNC_FLUSH, maxOutputLength: maxLength })
          : zlib.zstdDecompressSync(input, { finishFlush: ZSTD_FINISH_FLUSH, maxOutputLength: maxLength });
      } catch (e) {
        if (e.code !== 'ERR_BUFFER_TOO_LARGE' || len <= 1) { throw e; }
        len = Math.floor(len / 2);
      }
    }
  }

  // --------------------------------------------------------------------------
  static make (key, header, interfaceOffsets) {
    const pcap = new Pcap(key);
    pcap.headBuffer = header;

    const magic = pcap.headBuffer.readUInt32LE(0);

    // pcapng Section Header Block: learn every interface's link type so packets
    // read back from the block reader decode with the right DLT, exactly like a
    // pcapng file opened from disk.
    if (magic === 0x0a0d0d0a) {
      pcap.isPcapNG = true;
      pcap.ngInterfaces = Pcap.parseNgInterfaces(header, interfaceOffsets);
      pcap.linkType = pcap.ngInterfaces[0]?.linkType ?? 0;
      return pcap;
    }

    pcap.bigEndian = (magic === 0xd4c3b2a1 || magic === 0x4d3cb2a1);
    pcap.nanosecond = (magic === 0xa1b23c4d || magic === 0x4d3cb2a1);
    if (magic === 0xa1b2c3d5) {
      pcap.shortHeader = pcap.headBuffer.readUInt32LE(8);
    }

    if (pcap.bigEndian) {
      pcap.linkType = pcap.headBuffer.readUInt32BE(20);
    } else {
      pcap.linkType = pcap.headBuffer.readUInt32LE(20);
    }
    return pcap;
  }

  // --------------------------------------------------------------------------
  isOpen () {
    return this.fd !== undefined;
  }

  // --------------------------------------------------------------------------
  isCorrupt () {
    return this.corrupt;
  }

  // --------------------------------------------------------------------------
  get headerLen () {
    return this.shortHeader === undefined ? 16 : 6;
  }

  // --------------------------------------------------------------------------
  open (info) {
    if (this.fd) {
      return;
    }
    this.filename = info.name;
    this.encoding = info.encoding ?? 'normal';
    this.interfaceOffsets = info.interfaceOffsets;

    if (info.dek) {
      if (info.dekEncoding === 'aes-256-gcm') {
        // New method: PBKDF2 + AES-256-GCM
        this.encKey = ArkimeUtil.decryptDEKWithGCM(
          info.kek,
          Buffer.from(info.dek, 'hex'),
          Buffer.from(info.dekSalt, 'hex'),
          Buffer.from(info.dekIv, 'hex'),
          Buffer.from(info.dekTag, 'hex')
        );
      } else {
        // Old method: EVP_BytesToKey + AES-192-CBC
        const decipher = ArkimeUtil.createDecipherAES192NoIV(info.kek);
        this.encKey = Buffer.concat([decipher.update(Buffer.from(info.dek, 'hex')), decipher.final()]);
      }
    }

    if (info.uncompressedBits) {
      this.uncompressedBits = info.uncompressedBits;
      this.uncompressedBitsSize = Math.pow(2, this.uncompressedBits);
      this.compression = 'gzip';
    }

    if (info.compression) {
      this.compression = info.compression;
    }

    if (info.iv) {
      const iv = Buffer.from(info.iv, 'hex');
      this.iv = Buffer.alloc(16);
      iv.copy(this.iv);
    }

    this.fd = fs.openSync(info.name, 'r');
    try {
      this.readHeader();
    } catch (err) {
      delete this.fd;
      throw err;
    }
  }

  // --------------------------------------------------------------------------
  openReadWrite (info) {
    if (info.uncompressedBits !== undefined) {
      this.corrupt = true;
      throw new Error(`Can't write gzip files`);
    }
    if (info.encoding !== undefined) {
      this.corrupt = true;
      throw new Error(`Can't write encrypted files`);
    }

    if (this.fd) {
      return;
    }
    this.filename = info.name;
    this.fd = fs.openSync(info.name, 'r+');
    try {
      this.readHeader();
    } catch (err) {
      delete this.fd;
      throw err;
    }
  }

  // --------------------------------------------------------------------------
  ref () {
    this.#count++;
    if (this.#closingTimeout) {
      clearTimeout(this.#closingTimeout);
      this.#closingTimeout = null;
    }
  }

  // --------------------------------------------------------------------------
  unref () {
    this.#count--;
    if (this.#count > 0) {
      return;
    }

    if (this.#closingTimeout) {
      return;
    }

    this.#closingTimeout = setTimeout(() => {
      this.#closingTimeout = null;
      pcaps.delete(this.key);
      if (this.fd) {
        fs.close(this.fd, () => {});
      }
      delete this.fd;
      this.blockCache.clear();
    }, 2000);
  }

  // --------------------------------------------------------------------------
  createDecipher (pos) {
    this.iv.writeUInt32BE(pos, 12);
    return cryptoLib.createDecipheriv(this.encoding, this.encKey, this.iv);
  }

  // --------------------------------------------------------------------------
  readHeader () {
    if (this.headBuffer) {
      return this.headBuffer;
    }

    // pcap header is 24 but reading extra because of gzip/encryption
    this.headBuffer = Buffer.alloc(64);
    const len = fs.readSync(this.fd, this.headBuffer, 0, this.headBuffer.length, 0);

    // Need to read in at least 24
    if (len < 24) {
      this.corrupt = true;
      fs.close(this.fd, () => {});
      throw new Error(`Missing PCAP header, only have ${len} bytes`);
    }

    if (this.encoding === 'aes-256-ctr') {
      const decipher = this.createDecipher(0);
      this.headBuffer = Buffer.concat([decipher.update(this.headBuffer),
        decipher.final()]);
    } else if (this.encoding === 'xor-2048') {
      for (let i = 0; i < this.headBuffer.length; i++) {
        this.headBuffer[i] ^= this.encKey[i % 256];
      }
    }

    if (this.uncompressedBits) {
      try {
        if (this.compression === 'gzip') {
          this.headBuffer = zlib.gunzipSync(this.headBuffer, { finishFlush: zlib.constants.Z_SYNC_FLUSH });
        } else if (this.compression === 'zstd') {
          this.headBuffer = zlib.zstdDecompressSync(this.headBuffer, { finishFlush: ZSTD_FINISH_FLUSH });
        }
      } catch (e) {
        this.corrupt = true;
        fs.close(this.fd, () => {});
        throw new Error(`Missing PCAP header, couldn't uncompress`);
      }
    }

    const magic = this.headBuffer.readUInt32LE(0);

    // pcapng - Section Header Block magic
    if (magic === 0x0a0d0d0a) {
      this.isPcapNG = true;
      this.parseNgHeader();
      return this.headBuffer;
    }

    // Actual pcap header is 24, that is all we need
    this.headBuffer = this.headBuffer.slice(0, 24);

    this.bigEndian = (magic === 0xd4c3b2a1 || magic === 0x4d3cb2a1);
    this.nanosecond = (magic === 0xa1b23c4d || magic === 0x4d3cb2a1);

    if (!this.bigEndian && magic !== 0xa1b2c3d4 && magic !== 0xa1b23c4d && magic !== 0xa1b2c3d5) {
      this.corrupt = true;
      fs.close(this.fd, () => {});
      throw new Error('Corrupt PCAP header');
    }

    // arkime short header
    if (magic === 0xa1b2c3d5) {
      this.shortHeader = this.headBuffer.readUInt32LE(8);
      this.headBuffer[0] = 0xd4; // Reset header to normal since all apis pretend it is
    }

    if (this.bigEndian) {
      this.linkType = this.headBuffer.readUInt32BE(20);
    } else {
      this.linkType = this.headBuffer.readUInt32LE(20);
    }

    return this.headBuffer;
  }

  // --------------------------------------------------------------------------
  // Decode an aes/xor/gzip/zstd encoded region read from the start of the file.
  #decodeRegion (buf) {
    if (this.encoding === 'aes-256-ctr') {
      const decipher = this.createDecipher(0);
      buf = Buffer.concat([decipher.update(buf), decipher.final()]);
    } else if (this.encoding === 'xor-2048') {
      buf = Buffer.from(buf);
      for (let i = 0; i < buf.length; i++) {
        buf[i] ^= this.encKey[i % 256];
      }
    }
    if (this.uncompressedBits && (this.compression === 'gzip' || this.compression === 'zstd')) {
      try {
        buf = Pcap.decompressPrefixSync(this.compression, buf, this.uncompressedBitsSize + 0x20000);
      } catch (e) {
        console.log('PCAP uncompress issue', this.key, e);
        buf = Buffer.alloc(0);
      }
    }
    return buf;
  }

  // --------------------------------------------------------------------------
  // Parse the leading Section Header + Interface Description Blocks of a pcapng
  // file to learn each interface's link type (indexed by interface_id) so that
  // packets read back from arbitrary offsets can be decoded with the right DLT.
  parseNgHeader () {
    this.ngInterfaces = [];

    const region = Buffer.alloc(65536);
    const len = fs.readSync(this.fd, region, 0, region.length, 0);
    const buf = this.#decodeRegion(region.slice(0, len));

    // Fast path: the files index has the IDB offset of each interface, so parse
    // each one directly instead of scanning. interfaceOffsets is indexed by
    // pcapng interface_id (offsets are into the uncompressed stream).
    if (Array.isArray(this.interfaceOffsets) && this.interfaceOffsets.length > 0) {
      for (const off of this.interfaceOffsets) {
        const iface = this.#parseNgIdb(buf, off);
        this.ngInterfaces.push(iface ?? { linkType: 0, snaplen: 0, tsresol: 1000000 });
      }
      if (this.ngInterfaces.length > 0) {
        this.linkType = this.ngInterfaces[0].linkType;
      }
      return;
    }

    let pos = 0;
    while (pos + 12 <= buf.length) {
      const blockType = buf.readUInt32LE(pos);
      const blockLen = buf.readUInt32LE(pos + 4);
      if (blockLen < 12 || pos + blockLen > buf.length) {
        break;
      }

      if (blockType === 0x00000001) { // Interface Description Block
        // #parseNgIdb returns undefined for a malformed/too-short IDB (capture
        // accepts block_total_length down to 16, stricter than our 20); default
        // it like the fast path above so ngInterfaces never holds undefined.
        this.ngInterfaces.push(this.#parseNgIdb(buf, pos) ?? { linkType: 0, snaplen: 0, tsresol: 1000000 });
      } else if (blockType === 0x00000006 || blockType === 0x00000003) {
        // First Enhanced/Simple Packet Block - interfaces seen so far are enough
        break;
      }

      pos += blockLen;
    }

    if (this.ngInterfaces.length > 0) {
      this.linkType = this.ngInterfaces[0]?.linkType;
    }
  }

  // --------------------------------------------------------------------------
  // Parse a single Interface Description Block at pos in buf, returning
  // { linkType, snaplen, tsresol } or undefined if pos isn't a valid IDB.
  #parseNgIdb (buf, pos) {
    if (pos < 0 || pos + 12 > buf.length) { return undefined; }
    const blockType = buf.readUInt32LE(pos);
    const blockLen = buf.readUInt32LE(pos + 4);
    if (blockType !== 0x00000001 || blockLen < 20 || pos + blockLen > buf.length) {
      return undefined;
    }

    const linkType = buf.readUInt16LE(pos + 8);
    const snaplen = buf.readUInt32LE(pos + 12);
    let tsresol = 1000000;
    // Walk options for if_tsresol (code 9)
    let o = pos + 16;
    const optsEnd = pos + blockLen - 4;
    while (o + 4 <= optsEnd) {
      const otype = buf.readUInt16LE(o);
      const olen = buf.readUInt16LE(o + 2);
      o += 4;
      if (otype === 0) { break; }
      if (otype === 9 && olen >= 1) {
        const v = buf.readUInt8(o);
        if (v & 0x80) {
          tsresol = Math.pow(2, v & 0x7f);
        } else {
          tsresol = Math.pow(10, v);
        }
      }
      o += olen + ((4 - (olen & 3)) & 3);
    }
    return { linkType, snaplen, tsresol };
  }

  // --------------------------------------------------------------------------
  async readAndSliceBlock (pos) {
    let insideOffset;
    const blockSize = this.uncompressedBits ? this.uncompressedBitsSize * 2 : 128 * 1024;

    // Get the start offset and inside offset
    if (this.uncompressedBits) {
      insideOffset = pos & (this.uncompressedBitsSize - 1);
      pos = Math.floor(pos / this.uncompressedBitsSize);
    } else {
      // For uncompressed files, align to block boundaries
      insideOffset = pos % blockSize;
      pos = pos - insideOffset;
    }

    // Calculate block start position accounting for encryption
    let posoffset = 0;
    if (this.encoding === 'aes-256-ctr') {
      posoffset = pos % 16;
      pos = pos - posoffset;
    } else if (this.encoding === 'xor-2048') {
      posoffset = pos % 256;
      pos = pos - posoffset;
    }

    const blockStart = pos;

    // Check cache first (could be a promise or resolved buffer)
    const cached = this.blockCache.get(blockStart);
    if (cached) {
      if (cached instanceof Promise) {
        const block = await cached;
        return block ? block.slice(insideOffset) : null;
      } else {
        return cached.slice(insideOffset);
      }
    }

    // Create promise for this read
    const promise = new Promise((resolve) => {
      const buffer = Buffer.alloc(blockSize);

      try {
        fs.read(this.fd, buffer, 0, buffer.length, blockStart, async (err, bytesRead, readBuffer) => {
          readBuffer = readBuffer.slice(0, bytesRead);

          // Make sure we have at least some data
          if (readBuffer.length - posoffset < 1) {
            resolve(null);
            return;
          }

          // Decrypt if needed
          if (this.encoding === 'aes-256-ctr') {
            const decipher = this.createDecipher(blockStart / 16);
            readBuffer = Buffer.concat([
              decipher.update(readBuffer),
              decipher.final()
            ]).slice(posoffset);
          } else if (this.encoding === 'xor-2048') {
            for (let i = posoffset; i < readBuffer.length; i++) {
              readBuffer[i] ^= this.encKey[i % 256];
            }
            readBuffer = readBuffer.slice(posoffset);
          }

          // Uncompress if needed
          if (this.uncompressedBits) {
            try {
              if (this.compression === 'gzip' || this.compression === 'zstd') {
                readBuffer = await Pcap.decompressBlock(this.compression, readBuffer, this.uncompressedBitsSize + 0x20000);
              }
            } catch (e) {
              console.log('PCAP uncompress issue', this.key, blockStart, buffer.length, bytesRead, e);
              resolve(null);
              return;
            }
          }

          // Replace cache with full buffer
          this.blockCache.set(blockStart, readBuffer);
          // Resolve with full buffer
          resolve(readBuffer);
        });
      } catch (e) {
        resolve(null);
      }
    });

    // Cache the promise so others can wait on it
    this.blockCache.set(blockStart, promise);

    const result = await promise;
    return result ? result.slice(insideOffset) : null;
  }

  // --------------------------------------------------------------------------
  async readPacket (pos) {
    // Hacky!! File isn't actually opened
    while (!this.fd) {
      await ArkimeUtil.yield(10);
    }

    if (this.isPcapNG) {
      return this.readPacketNg(pos);
    }

    try {
      let readBuffer = await this.readAndSliceBlock(pos);
      if (!readBuffer) {
        return undefined;
      }

      // Get the packetLen
      let packetLen;
      const headerLen = (this.shortHeader === undefined) ? 16 : 6;

      // Wasn't enough for header, add next block
      if (readBuffer.length < headerLen) {
        if (this.uncompressedBits) { return undefined; }
        const readBuffer2 = await this.readAndSliceBlock(pos + readBuffer.length);
        if (!readBuffer2 || readBuffer2.length < headerLen) {
          const msg = `Not enough data ${readBuffer.length} for header ${headerLen} in ${this.filename} - See https://arkime.com/faq#zero-byte-pcap-files`;
          if (this.#lastMsg !== msg) {
            this.#lastMsg = msg;
            console.log(msg);
          }
          return undefined;
        }
        readBuffer = Buffer.concat([readBuffer, readBuffer2]);
      }

      if (this.shortHeader === undefined) {
        packetLen = (this.bigEndian ? readBuffer.readUInt32BE(8) : readBuffer.readUInt32LE(8));
      } else {
        packetLen = (this.bigEndian ? readBuffer.readUInt16BE(0) : readBuffer.readUInt16LE(0));
      }

      if (packetLen < 0 || packetLen > 0xffff) {
        return undefined;
      }

      // Wasn't enough for packet data, add next block
      if (readBuffer.length < (headerLen + packetLen)) {
        if (this.uncompressedBits) { return undefined; }
        const readBuffer2 = await this.readAndSliceBlock(pos + readBuffer.length);
        if (!readBuffer2 || readBuffer.length + readBuffer2.length < headerLen + packetLen) {
          const msg = `Not enough data ${readBuffer.length} for packet ${headerLen + packetLen} in ${this.filename} - See https://arkime.com/faq#zero-byte-pcap-files`;
          if (this.#lastMsg !== msg) {
            this.#lastMsg = msg;
            console.log(msg);
          }
          return undefined;
        }
        readBuffer = Buffer.concat([readBuffer, readBuffer2]);
      }

      // Full packet fit
      if ((headerLen + packetLen) <= readBuffer.length) {
        if (this.shortHeader !== undefined) {
          const t = readBuffer.readUInt32LE(2);
          const sec = (t >>> 20) + this.shortHeader;
          const usec = t & 0xfffff;

          // Make a new buffer with standard pcap header and packet data
          const newBuffer = Buffer.allocUnsafe(16 + packetLen);
          newBuffer.writeUInt32LE(sec, 0);
          newBuffer.writeUInt32LE(usec, 4);
          newBuffer.writeUInt32LE(packetLen, 8);
          newBuffer.writeUInt32LE(packetLen, 12);
          readBuffer.copy(newBuffer, 16, 6, packetLen + 6);
          return newBuffer;
        }
        return Pcap.ownPacket(readBuffer.subarray(0, headerLen + packetLen));
      }

      return null;
    } catch (err) {
      return undefined;
    }
  }

  // --------------------------------------------------------------------------
  // A packet that is part of a file block keeps the whole block in memory for as long as the packet is used.
  // A small one is copied so it doesn't, a big one isn't worth the copy.
  static ownPacket (packet) {
    return packet.length < 0x4000 ? Buffer.from(packet) : packet;
  }

  // --------------------------------------------------------------------------
  // Read one pcapng Enhanced/Simple Packet Block at pos and return a buffer in
  // the classic "[16-byte pcap record header][frame]" shape so the rest of the
  // decode/reassembly code is unchanged. The per-packet link type (from the
  // referenced interface) is attached as buffer.ngLinkType.
  async readPacketNg (pos) {
    try {
      let readBuffer = await this.readAndSliceBlock(pos);
      if (!readBuffer || readBuffer.length < 32) {
        const more = await this.readAndSliceBlock(pos + (readBuffer ? readBuffer.length : 0));
        if (!more) { return undefined; }
        readBuffer = readBuffer ? Buffer.concat([readBuffer, more]) : more;
        if (readBuffer.length < 32) { return undefined; }
      }

      const blockType = readBuffer.readUInt32LE(0);
      const blockLen = readBuffer.readUInt32LE(4);

      let interfaceId, tsHigh, tsLow, caplen, dataOffset;
      if (blockType === 0x00000006) { // Enhanced Packet Block
        interfaceId = readBuffer.readUInt32LE(8);
        tsHigh = readBuffer.readUInt32LE(12);
        tsLow = readBuffer.readUInt32LE(16);
        caplen = readBuffer.readUInt32LE(20);
        dataOffset = 28;
      } else if (blockType === 0x00000003) { // Simple Packet Block
        interfaceId = 0;
        tsHigh = 0;
        tsLow = 0;
        caplen = blockLen - 16;
        dataOffset = 12;
      } else {
        return null;
      }

      if (caplen < 0 || caplen > 0xffff) {
        return undefined;
      }

      // Make sure we have the whole packet
      if (readBuffer.length < dataOffset + caplen) {
        const more = await this.readAndSliceBlock(pos + readBuffer.length);
        if (!more || readBuffer.length + more.length < dataOffset + caplen) {
          return undefined;
        }
        readBuffer = Buffer.concat([readBuffer, more]);
      }

      const iface = this.ngInterfaces?.[interfaceId];
      const tsresol = iface?.tsresol ?? 1000000;
      const ts = tsHigh * 0x100000000 + tsLow;
      const sec = Math.floor(ts / tsresol);
      const usec = Math.floor((ts % tsresol) * 1000000 / tsresol);

      const newBuffer = Buffer.allocUnsafe(16 + caplen);
      newBuffer.writeUInt32LE(sec >>> 0, 0);
      newBuffer.writeUInt32LE(usec >>> 0, 4);
      newBuffer.writeUInt32LE(caplen, 8);
      newBuffer.writeUInt32LE(caplen, 12);
      readBuffer.copy(newBuffer, 16, dataOffset, dataOffset + caplen);
      newBuffer.ngLinkType = iface ? iface.linkType : this.linkType;
      return newBuffer;
    } catch (err) {
      return undefined;
    }
  }

  // --------------------------------------------------------------------------
  // Where the headers that scrubbing keeps end, relative to the start of the pcap record
  #headersEnd (packet) {
    // No ip layer, like arp or an unknown ethertype, there are no headers known to be safe
    // to keep so only the pcap record header is
    if (!packet.ip) { return 16; }

    const frag = packet.ip.frag;
    if (frag) {
      // A first ip4 fragment still has the headers after its ip header, for a tunnel the
      // inner ones too, so decode them like a whole packet to keep them
      if (frag.v === 4 && frag.off === 0) {
        try {
          const ip = { ...packet.ip, p: frag.p };
          delete ip.data;
          const obj = { pcap: packet.pcap, ip };
          this.ip4payload(frag.buffer, obj, frag.pos);
          if (obj.ip !== ip) { return this.#headersEnd(obj); }
        } catch (e) {
          // The inner headers aren't all in this fragment, keep what the outer ones say
        }
      }

      // Only the first fragment has a transport header to keep
      const payloadPos = frag.pos + frag.hdrLen + (frag.v === 6 ? 8 : 0);
      if (frag.off !== 0) {
        return payloadPos;
      } else if (frag.p === 6) {
        return payloadPos + (frag.payload.length > 12 ? 4 * ((frag.payload[12] >> 4) & 0xf) : 20);
      } else {
        return payloadPos + 8;
      }
    }

    switch (packet.ip.p) {
    case 1:
    case 58:
      if (packet.icmp) { return packet.icmp._pos + 8; }
      break;
    case 6:
      if (packet.tcp) { return packet.tcp._pos + 4 * packet.tcp.off; }
      break;
    case 17:
      if (packet.udp) { return packet.udp._pos + 8; }
      break;
    case 50:
      if (packet.esp) { return packet.esp._pos + 8; } // spi and sequence number
      break;
    case 132:
      if (packet.sctp) { return packet.sctp._pos + 8; }
      break;
    }

    // No transport header to keep, from another protocol or one too short to decode, so keep
    // just the ip header
    return packet.ip.dataPos ?? 16;
  }

  // --------------------------------------------------------------------------
  scrubPacket (packet, pos, buf, entire) {
    this.blockCache.clear();
    const headerLen = (this.shortHeader === undefined) ? 16 : 6;

    let len = packet.pcap.incl_len + headerLen;
    if (entire) {
      pos += headerLen; // Don't delete pcap header
      len -= headerLen;
    } else {
      let skip = Math.min(this.#headersEnd(packet), packet.pcap.incl_len + 16);
      // decode() runs on the buffer readPacket rebuilds with a standard
      // 16 byte header, so _pos values are 16-based even when the on-disk
      // record header is 6 bytes
      skip -= (16 - headerLen);
      pos += skip;
      len -= skip;
    }

    fs.writeSync(this.fd, buf, 0, len, pos);
    fs.fsyncSync(this.fd);
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  /// / Utilities
  /// ///////////////////////////////////////////////////////////////////////////////

  // --------------------------------------------------------------------------
  static protocol2Name (num) {
    return pr2name[num] || ('' + num);
  }

  // --------------------------------------------------------------------------
  static inet_ntoa (num) {
    return (num >> 24 & 0xff) + '.' + (num >> 16 & 0xff) + '.' + (num >> 8 & 0xff) + '.' + (num & 0xff);
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  /// / Decode pcap buffers and build up simple objects
  /// ///////////////////////////////////////////////////////////////////////////////

  // --------------------------------------------------------------------------
  icmp (buffer, obj, pos) {
    // Too short for the header, the payload is all there is, like a fragment
    if (buffer.length < 4) {
      obj.ip.data = buffer;
      return;
    }

    obj.icmp = {
      _pos: pos,
      length: buffer.length,
      type: buffer[0],
      code: buffer[1],
      sum: buffer.readUInt16BE(2)
      // id:        buffer.readUInt16BE(4),
      // sequence:  buffer.readUInt16BE(6)
    };

    obj.icmp.data = buffer;
  }

  // --------------------------------------------------------------------------
  tcp (buffer, obj, pos) {
    // Too short for the header, the payload is all there is, like a fragment
    if (buffer.length < 20) {
      obj.ip.data = buffer;
      return;
    }

    obj.tcp = {
      _pos: pos,
      length: buffer.length,
      sport: buffer.readUInt16BE(0),
      dport: buffer.readUInt16BE(2),
      seq: buffer.readUInt32BE(4),
      ack: buffer.readUInt32BE(8),
      off: ((buffer[12] >> 4) & 0xf),
      res1: (buffer[12] & 0xf),
      flags: buffer[13],
      res2: (buffer[13] >> 6 & 0x3),
      urgflag: (buffer[13] >> 5 & 0x1),
      ackflag: (buffer[13] >> 4 & 0x1),
      pshflag: (buffer[13] >> 3 & 0x1),
      rstflag: (buffer[13] >> 2 & 0x1),
      synflag: (buffer[13] >> 1 & 0x1),
      finflag: (buffer[13] >> 0 & 0x1),
      win: buffer.readUInt16BE(14),
      sum: buffer.readUInt16BE(16),
      urp: buffer.readUInt16BE(18)
    };

    if (4 * obj.tcp.off > buffer.length) {
      obj.tcp.data = EMPTY_BUFFER;
    } else {
      obj.tcp.data = buffer.slice(4 * obj.tcp.off);
    }
  }

  // --------------------------------------------------------------------------
  udp (buffer, obj, pos) {
    // Too short for the header, the payload is all there is, like a fragment
    if (buffer.length < 8) {
      obj.ip.data = buffer;
      return;
    }

    obj.udp = {
      _pos: pos,
      length: buffer.length,
      sport: buffer.readUInt16BE(0),
      dport: buffer.readUInt16BE(2),
      ulen: buffer.readUInt16BE(4),
      sum: buffer.readUInt16BE(6)
    };

    // Like capture the datagram ends where the udp length says, unless it says more than there is
    const end = (obj.udp.ulen >= 8 && obj.udp.ulen <= buffer.length) ? obj.udp.ulen : buffer.length;
    obj.udp.data = buffer.slice(8, end);
    const data = obj.udp.data;

    // vxlan
    if ((obj.udp.dport === 4789) && (data.length > 8) && ((data[0] & 0x77) === 0) && ((data[1] & 0xb7) === 0)) {
      Pcap.#enterTunnel(obj);
      // Like capture the outermost non zero id is kept
      if ((data[0] & 0x08) && !obj.vni) { obj.vni = data.readUIntBE(4, 3); }
      this.ether(buffer.slice(16), obj, pos + 16);
    }

    // vxlan gpe
    if ((obj.udp.dport === 4790) && (data.length > 8) && ((data[0] & 0xf0) === 0) && ((data[1] & 0xff) === 0)) {
      Pcap.#enterTunnel(obj);
      // Like capture the outermost non zero id is kept
      if ((data[0] & 0x08) && !obj.vni) { obj.vni = data.readUIntBE(4, 3); }
      switch (data[3]) {
      case 1:
        return this.ip4(buffer.slice(16), obj, pos + 16);
      case 2:
        return this.ip6(buffer.slice(16), obj, pos + 16);
      case 3:
        return this.ether(buffer.slice(16), obj, pos + 16);
      case 4:
        return this.nsh(buffer.slice(16), obj, pos + 16);
      }
    }

    // geneve
    if ((obj.udp.dport === 6081) && (data.length > 8) && ((data[0] & 0xc0) === 0) && ((data[1] & 0x3f) === 0)) {
      Pcap.#enterTunnel(obj);
      const optlen = data[0] & 0x3f;
      const protocol = (data[2] << 8) | data[3];
      if (!obj.vni) { obj.vni = data.readUIntBE(4, 3); }
      const offset = 8 + optlen * 4;

      if (8 + offset < buffer.length) {
        this.ethertyperun(protocol, buffer.slice(8 + offset), obj, pos + 8 + offset);
      }
    }

    // gtp
    if ((obj.udp.dport === 2152) && (data.length > 8) && ((data[0] & 0xf0) === 0x30) && (data[1] === 0xff)) {
      Pcap.#enterTunnel(obj);
      let offset = 8;
      let next = 0;
      if (data[0] & 0x7) {
        offset += 3;
        next = data[offset];
        offset++;
      }
      while (next !== 0 && offset < data.length) {
        const extlen = data[offset];
        offset++;
        if (extlen === 0) { break; }
        offset += extlen * 4 - 2;
        if (offset < 0 || offset >= data.length) { break; }
        next = data[offset];
        offset++;
      }

      if (offset >= data.length) { return; }

      if ((data[offset] & 0xf0) === 0x60) {
        this.ip6(data.slice(offset), obj, pos + 8 + offset);
      } else {
        this.ip4(data.slice(offset), obj, pos + 8 + offset);
      }
    }

    // l2tp, like capture only one side has to use the port
    if ((obj.udp.dport === 1701 || obj.udp.sport === 1701)) {
      Pcap.#enterTunnel(obj);
      this.l2tp(data, obj, pos + 8);
    }
  }

  // --------------------------------------------------------------------------
  // What the packet was before a tunnel at this ip layer was decoded. Capture leaves a tunnel
  // as it is when the ip fragment in it is never completed, defrag() goes back to this then.
  static #enterTunnel (obj, ipData) {
    const before = { ...obj };
    if (ipData) { before.ip = { ...obj.ip, data: ipData }; }
    (obj.beforeTunnel ??= [])[obj.ipDepth] = before;
  }

  // --------------------------------------------------------------------------
  // L2TPv2 (RFC 2661) data message, the PPP in it is decoded when it is IP, like capture.
  // Control messages and other PPP stay part of the tunnel's udp session.
  l2tp (data, obj, pos) {
    if (data.length < 6 || (data[0] & 0x34) || data[1] !== 2 || (data[0] & 0x80)) { return; }

    let end = data.length;
    let offset = 6;
    if (data[0] & 0x40) {
      if (data.length < 8) { return; }
      const msgLen = data.readUInt16BE(2);
      if (msgLen < 8) { return; }
      end = Math.min(end, msgLen);
      offset += 2;
    }
    if (data[0] & 0x08) { offset += 4; }
    if (data[0] & 0x02) {
      if (offset + 2 > end) { return; }
      offset += 2 + data.readUInt16BE(offset);
    }
    if (offset + 2 > end) { return; }

    // PPP protocol after the optional address and control bytes, one byte when odd
    let p = offset;
    if (data[p] === 0xff) { p += 2; }
    if (p >= end) { return; }
    const type = (data[p] & 0x01) ? data[p] : (p + 1 < end ? data.readUInt16BE(p) : 0);
    if (type !== 0x21 && type !== 0x57) { return; }

    this.ppp(data.slice(offset, end), obj, pos + offset);
  }

  // --------------------------------------------------------------------------
  sctp (buffer, obj, pos) {
    // Too short for the common header, the payload is all there is, like a fragment
    if (buffer.length < 12) {
      obj.ip.data = buffer;
      return;
    }

    obj.sctp = {
      _pos: pos,
      length: buffer.length,
      sport: buffer.readUInt16BE(0),
      dport: buffer.readUInt16BE(2)
    };

    obj.sctp.data = buffer.slice(12);
  }

  // --------------------------------------------------------------------------
  esp (buffer, obj, pos) {
    obj.esp = {
      _pos: pos,
      length: buffer.length
    };

    obj.esp.data = buffer;
  }

  // --------------------------------------------------------------------------
  gre (buffer, obj, pos) {
    if (buffer.length < 4) {
      obj.ip.data = buffer;
      return;
    }

    // As GRE that can't be decapsulated, an ip session of its own
    Pcap.#enterTunnel(obj, buffer);

    obj.gre = {
      flags_version: buffer.readUInt16BE(0),
      type: buffer.readUInt16BE(2)
    };

    let bpos = 4;
    if (obj.gre.flags_version & (0x8000 | 0x4000)) {
      bpos += 4;
    }

    // key
    if (obj.gre.flags_version & 0x2000) {
      bpos += 4;
    }

    // sequence number
    if (obj.gre.flags_version & 0x1000) {
      bpos += 4;
    }

    // routing
    if (obj.gre.flags_version & 0x4000) {
      while (true) {
        bpos += 3;
        if (bpos + 1 > buffer.length) { break; }
        const len = buffer[bpos]; // SRE Length is 1 byte (RFC 1701)
        bpos++;
        if (len === 0) { break; }
        bpos += len;
        if (bpos > buffer.length) { break; }
      }
    }

    // ack number
    if (obj.gre.flags_version & 0x0080) {
      bpos += 4;
    }

    if (obj.gre.type === 0x88be && (obj.gre.flags_version & 0x1000) === 0) {
      this.ethertyperun(0, buffer.slice(bpos), obj, pos + bpos);
    } else if (!this.ethertyperun(obj.gre.type, buffer.slice(bpos), obj, pos + bpos)) {
      this.#undecoded(buffer.slice(bpos), obj);
      Pcap.#logUnknown('gre.type', obj.gre.type);
    }
  }

  // --------------------------------------------------------------------------
  erspan (buffer, obj, pos) {
    this.ether(buffer.slice(8), obj, pos + 8);
  }

  // --------------------------------------------------------------------------
  erspan3 (buffer, obj, pos) {
    obj.erspan3 = {
      subheader: buffer.readUInt16BE(10)
    };

    let bpos = 12;
    if (obj.erspan3.subheader & 0x0001) {
      bpos += 8;
    }

    this.ethertyperun(0, buffer.slice(bpos), obj, pos + bpos);
  }

  // --------------------------------------------------------------------------
  // What can't be decoded, a header that isn't all there or an unknown type, is data of the
  // layer it is in so what is around it can still be shown, an outer ip when tunneled, else
  // the ethernet frame
  #undecoded (buffer, obj) {
    if (obj.ip) {
      obj.ip.data = buffer;
    } else {
      obj.ether ??= {};
      obj.ether.data = buffer;
    }
  }

  // --------------------------------------------------------------------------
  ip4 (buffer, obj, pos) {
    // Which ip layer this is, like capture fragments are only put back together with
    // fragments from the same layer, an outer and inner header can have the same id
    obj.ipDepth = (obj.ipDepth ?? 0) + 1;
    if (buffer.length < 20) {
      this.#undecoded(buffer, obj);
      return;
    }

    obj.ip = {
      length: buffer.length,
      hl: (buffer[0] & 0xf),
      v: ((buffer[0] >> 4) & 0xf),
      tos: buffer[1],
      len: buffer.readUInt16BE(2) || buffer.length, // 0 is segmentation offload, like capture all of it
      id: buffer.readUInt16BE(4),
      off: buffer.readUInt16BE(6),
      ttl: buffer[8],
      p: buffer[9],
      sum: buffer.readUInt16BE(10),
      addr1: Pcap.inet_ntoa(buffer.readUInt32BE(12)),
      addr2: Pcap.inet_ntoa(buffer.readUInt32BE(16))
    };

    // Capture saves the fragments as they were on the wire, Pcap.defrag() stitches them back
    // into the datagram. Until then a fragment has no transport layer.
    if ((obj.ip.off & 0x3fff) !== 0) {
      obj.ip.frag = {
        pcap: this,
        v: 4,
        depth: obj.ipDepth,
        buffer,
        pos,
        hdrLen: obj.ip.hl * 4,
        id: obj.ip.id,
        p: obj.ip.p,
        off: (obj.ip.off & 0x1fff) * 8,
        more: (obj.ip.off & 0x2000) !== 0,
        payload: buffer.slice(obj.ip.hl * 4, obj.ip.len)
      };
      obj.ip.p = 0;
    }

    this.ip4payload(buffer, obj, pos);
  }

  // --------------------------------------------------------------------------
  ip4payload (buffer, obj, pos) {
    // A header length shorter than the header, or longer than the packet, has no payload
    if (obj.ip.hl < 5 || obj.ip.len < obj.ip.hl * 4) {
      obj.ip.data = EMPTY_BUFFER;
      obj.ip.dataPos = pos + 20;
      return;
    }

    // Where the ip payload starts, scrubbing keeps up to here when there is nothing else to keep
    obj.ip.dataPos = pos + obj.ip.hl * 4;
    switch (obj.ip.p) {
    case 1:
      this.icmp(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 6:
      this.tcp(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 17:
      this.udp(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 4: // IPPROTO_IPV4
      this.ip4(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 41: // IPPROTO_IPV6
      this.ip6(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 50: // IPPROTO_ESP
      this.esp(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 47:
      this.gre(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    case 132:
      this.sctp(buffer.slice(obj.ip.hl * 4, obj.ip.len), obj, pos + obj.ip.hl * 4);
      break;
    default:
      obj.ip.data = buffer.slice(obj.ip.hl * 4, obj.ip.len);
  // console.log("v4 Unknown ip.p", obj, 'Please open a new protocol issue with sample pcap - https://github.com/arkime/arkime/issues/new/choose');
    }
  }

  // --------------------------------------------------------------------------
  ip6 (buffer, obj, pos) {
    obj.ipDepth = (obj.ipDepth ?? 0) + 1; // see ip4
    if (buffer.length < 40) {
      this.#undecoded(buffer, obj);
      return;
    }

    obj.ip = {
      length: buffer.length,
      v: ((buffer[0] >> 4) & 0xf),
      tc: ((buffer[0] & 0xf) << 4) | ((buffer[1] >> 4) & 0xf),
      flow: ((buffer[1] & 0xf) << 16) | (buffer[2] << 8) | buffer[3],
      len: buffer.readUInt16BE(4) || (buffer[6] === 59 ? 0 : buffer.length - 40), // see ip4
      p: buffer[6],
      hopLimit: buffer[7],
      addr1: ipaddr.fromByteArray(buffer.slice(8, 24)).toString(),
      addr2: ipaddr.fromByteArray(buffer.slice(24, 40)).toString()
    };

    // The payload length counts from the end of the fixed header, extension headers included
    const end = 40 + obj.ip.len;
    obj.ip.dataPos = pos + 40; // when there is nothing after the header
    let offset = 40;
    let nxtPos = 6; // where the next header byte for the header at offset is
    while (offset < buffer.length) {
      obj.ip.dataPos = pos + offset;
      switch (obj.ip.p) {
      case 0: // IPPROTO_HOPOPTS:
      case 60: // IPPROTO_DSTOPTS:
      case 43: // IPPROTO_ROUTING:
        // Cut off before the length byte, the undefined length would add 0 and loop forever
        if (offset + 1 >= buffer.length) {
          obj.ip.data = buffer.slice(offset, end);
          return;
        }
        obj.ip.p = buffer[offset];
        nxtPos = offset;
        offset += ((buffer[offset + 1] + 1) << 3);
        break;
      case 44: // IPPROTO_FRAGMENT, see ip4 above
        if (offset + 8 <= buffer.length) {
          const offFlags = buffer.readUInt16BE(offset + 2);
          obj.ip.frag = {
            pcap: this,
            v: 6,
            depth: obj.ipDepth,
            buffer,
            pos,
            hdrLen: offset,
            nxtPos,
            id: buffer.readUInt32BE(offset + 4),
            p: buffer[offset],
            off: offFlags & 0xfff8,
            more: (offFlags & 1) !== 0,
            payload: buffer.slice(offset + 8, end)
          };
        }
        obj.ip.data = buffer.slice(offset, end);
        return;
      case 1:
      case 58:
        this.icmp(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 4: // IPPROTO_IPV4
        this.ip4(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 6:
        this.tcp(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 17:
        this.udp(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 41: // IPPROTO_IPV6
        this.ip6(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 47:
        this.gre(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 50: // IPPROTO_ESP
        this.esp(buffer.slice(offset, end), obj, pos + offset);
        return;
      case 132:
        this.sctp(buffer.slice(offset, end), obj, pos + offset);
        return;
      default:
        obj.ip.data = buffer.slice(offset, end);
        // console.log("v6 Unknown ip.p", obj, 'Please open a new protocol issue with sample pcap - https://github.com/arkime/arkime/issues/new/choose');
        return;
      }
    }
  }

  // --------------------------------------------------------------------------
  pppoe (buffer, obj, pos) {
    // Same checks as capture, a session packet with a length that fits
    const plen = buffer.length >= 8 ? buffer.readUInt16BE(4) : 0;
    if (buffer[0] !== 0x11 || buffer[1] !== 0 || plen < 2 || plen > buffer.length - 6) {
      this.#undecoded(buffer, obj);
      return;
    }

    obj.pppoe = {
      len: plen - 2, // the length includes the protocol
      type: buffer.readUInt16BE(6)
    };

    switch (obj.pppoe.type) {
    case 0x21:
      this.ip4(buffer.slice(8, 8 + obj.pppoe.len), obj, pos + 8);
      return;
    case 0x57:
      this.ip6(buffer.slice(8, 8 + obj.pppoe.len), obj, pos + 8);
      return;
    default:
      this.#undecoded(buffer.slice(8, 8 + obj.pppoe.len), obj);
      Pcap.#logUnknown('pppoe.type', obj.pppoe.type);
    }
  }

  // --------------------------------------------------------------------------
  ppp (buffer, obj, pos) {
    // Like capture the address and control bytes (0xff 0x03) can be left out (ACFC), and the
    // protocol can be one byte when it is odd (PFC)
    let offset = 0;
    if (buffer[0] === 0xff) {
      offset = 2;
    }
    let type;
    if (offset < buffer.length && (buffer[offset] & 0x01)) {
      type = buffer[offset];
      offset += 1;
    } else if (offset + 2 <= buffer.length) {
      type = buffer.readUInt16BE(offset);
      offset += 2;
    } else {
      this.#undecoded(buffer, obj);
      return;
    }

    obj.ppp = { type };

    switch (obj.ppp.type) {
    case 0x21:
      this.ip4(buffer.slice(offset), obj, pos + offset);
      return;
    case 0x57:
      this.ip6(buffer.slice(offset), obj, pos + offset);
      return;
    default:
      this.#undecoded(buffer.slice(offset), obj);
      Pcap.#logUnknown('ppp.type', obj.ppp.type);
    }
  }

  // --------------------------------------------------------------------------
  // Network Service Header (RFC 8300), what it carries is in its next protocol byte
  nsh (buffer, obj, pos) {
    let offset = 0;
    while (true) {
      // Same checks as capture, the length is in 4 byte words and is at least the 8 byte base
      const hlen = (buffer.length >= offset + 4) ? (buffer[offset + 1] & 0x3f) * 4 : 0;
      if (hlen < 8 || offset + hlen > buffer.length) {
        this.#undecoded(buffer.slice(offset), obj);
        return;
      }
      const next = buffer[offset + 3];
      offset += hlen;
      switch (next) {
      case 1:
        this.ip4(buffer.slice(offset), obj, pos + offset);
        return;
      case 2:
        this.ip6(buffer.slice(offset), obj, pos + offset);
        return;
      case 3:
        this.ether(buffer.slice(offset), obj, pos + offset);
        return;
      case 4: // another NSH
        break;
      case 5:
        this.mpls(buffer.slice(offset), obj, pos + offset);
        return;
      default:
        this.#undecoded(buffer.slice(offset), obj);
        return;
      }
    }
  }

  // --------------------------------------------------------------------------
  mpls (buffer, obj, pos) {
    let offset = 0;
    while (offset + 5 < buffer.length) {
      const S = buffer[offset + 2] & 0x1;
      offset += 4;
      if (S) {
        switch (buffer[offset] >> 4) {
        case 4:
          this.ip4(buffer.slice(offset), obj, pos + offset);
          return;
        case 6:
          this.ip6(buffer.slice(offset), obj, pos + offset);
          return;
        default:
          this.#undecoded(buffer.slice(offset), obj);
          Pcap.#logUnknown('mpls.type', buffer[offset] >> 4);
          return;
        }
      }
    }
  }

  // --------------------------------------------------------------------------
  static setEtherCB (type, cb) {
    Pcap.#etherCBs.set(type, cb);
  }

  // --------------------------------------------------------------------------
  ethertyperun (type, buffer, obj, pos) {
    if (Pcap.#etherCBs.has(type)) {
      return Pcap.#etherCBs.get(type)(this, buffer, obj, pos);
    }

    switch (type) {
    case 0x88be: // ERSPAN I && II
      this.erspan(buffer, obj, pos);
      break;
    case 0x22eb: // ERSPAN3 III
      this.erspan3(buffer, obj, pos);
      break;
    case 0x0800:
      this.ip4(buffer, obj, pos);
      break;
    case 0x0806: // arp
      obj.ether ??= {}; // SLL2 has no ethernet header
      obj.ether.data ??= buffer;
      break;
    case 0x86dd:
      this.ip6(buffer, obj, pos);
      break;
    case 0x8864:
      this.pppoe(buffer, obj, pos);
      break;
    case 0x8847:
      this.mpls(buffer, obj, pos);
      break;
    case 0:
    case 0x6558:
      this.ether(buffer, obj, pos);
      break;
    case 0x6559:
      this.framerelay(buffer, obj, pos);
      break;
    case 0x880b:
      this.ppp(buffer, obj, pos);
      break;
    case 0x894f:
      this.nsh(buffer, obj, pos);
      break;
    default:
      return false;
    }
    return true;
  }

  // --------------------------------------------------------------------------
  ethertype (buffer, obj, pos) {
    if (buffer.length < 2) {
      obj.ether.data = buffer;
      return;
    }
    obj.ether.type = buffer.readUInt16BE(0);

    if (this.ethertyperun(obj.ether.type, buffer.slice(2), obj, pos + 2)) { return; }

    switch (obj.ether.type) {
    case 0x8100: // VLAN
    case 0x88a8: // Q-in-Q
      this.ethertype(buffer.slice(4), obj, pos + 4);
      break;
    default:
      obj.ether.data = buffer.slice(2);
      // console.trace("Unknown ether.type", obj);
      break;
    }
  }

  // --------------------------------------------------------------------------
  ether (buffer, obj, pos) {
    obj.ether = {
      length: buffer.length,
      addr1: buffer.slice(0, 6).toString('hex', 0, 6),
      addr2: buffer.slice(6, 12).toString('hex', 0, 6)
    };
    this.ethertype(buffer.slice(12), obj, pos + 12);
  }

  // --------------------------------------------------------------------------
  // IEEE 802.3br Frame Preemption mPacket (DLT_ETHERNET_MPACKET / 274)
  // Layout: [optional 0x50 align octet][0x55... preamble][SMD octet][Ethernet mData][4-byte CRC]
  mpacket (buffer, obj, pos) {
    let offset = 0;

    // Optional leading octet carrying preamble alignment bits
    if (buffer[0] === 0x50) { offset = 1; }

    // Skip the 0x55 preamble octets, leaving room for the SMD and a frame
    while (offset + 2 < buffer.length && buffer[offset] === 0x55) { offset++; }

    // SMD (Start mPacket Delimiter); only express / preemptable-start frames
    // carry a full Ethernet frame here (see capture/parsers gre/packet.c)
    switch (buffer[offset]) {
    case 0xd5: // SMD-E  Express frame
    case 0xe6: // SMD-S0 preemptable start / non-fragmented frame
    case 0x4c: // SMD-S1
    case 0x7f: // SMD-S2
    case 0xb3: // SMD-S3
      offset++;
      break;
    default:
      // SMD-V/SMD-R control frames and SMD-Cx continuation fragments have no
      // standalone Ethernet frame to decode here
      return;
    }

    // What remains is the Ethernet mData followed by a trailing 4-byte CRC
    const end = buffer.length - 4;
    if (end - offset < 14) { return; }
    this.ether(buffer.slice(offset, end), obj, pos + offset);
  }

  // --------------------------------------------------------------------------
  // If the radiotap flags field says the 802.11 header is padded to 4 bytes
  radiotapPadded (buffer, rtLen) {
    // The flags are the second field, after an 8 byte aligned time. Bit 31 says another word of present bits follows.
    let offset = 4;
    while (offset + 4 <= rtLen && (buffer[offset + 3] & 0x80)) { offset += 4; }
    offset += 4;

    if (!(buffer[4] & 0x02)) { return false; }
    if (buffer[4] & 0x01) { offset = ((offset + 7) & ~7) + 8; }
    return offset < rtLen && (buffer[offset] & 0x20) !== 0;
  }

  // --------------------------------------------------------------------------
  radiotap (buffer, obj, pos) {
    // it_len is a little-endian uint16 at bytes 2-3
    if (buffer.length < 36 || buffer[0] !== 0) { return; }
    const rtLen = buffer[2] | (buffer[3] << 8);
    if (rtLen < 8 || rtLen + 24 + 8 >= buffer.length) { return; }

    // Data frames that carry data, the subtype's 0x40 is the ones that don't and 0x80 is QoS
    const type = buffer[rtLen];
    const flags = buffer[rtLen + 1];
    if ((type & 0x4f) !== 0x08) { return; }

    let macLen = 24;
    if ((flags & 0x03) === 0x03) { macLen += 6; } // between access points, has a 4th address
    if (type & 0x80) {
      if (buffer[rtLen + macLen] & 0x80) { return; } // A-MSDU, several packets in one frame
      macLen += 2;
      if (flags & 0x80) { macLen += 4; } // HT control
    }
    if (macLen % 4 !== 0 && this.radiotapPadded(buffer, rtLen)) { macLen += 2; }

    // LLC/SNAP header, encrypted frames don't have one
    const llc = rtLen + macLen;
    if (llc + 8 >= buffer.length || buffer.readUIntBE(llc, 6) !== 0xaaaa03000000) { return; }

    const l = llc + 6;
    const ethertype = buffer.readUInt16BE(l);

    if (this.ethertyperun(ethertype, buffer.slice(l + 2), obj, pos + l + 2)) { return; }
  }

  // --------------------------------------------------------------------------
  nflog (buffer, obj, pos) {
    let offset = 4;
    while (offset + 4 < buffer.length) {
      const len = buffer.readUInt16LE(offset);
      if (buffer[offset + 3] === 0 && buffer[offset + 2] === 9) {
        if (buffer[0] === 2) {
          return this.ip4(buffer.slice(offset + 4), obj, pos + offset + 4);
        } else {
          return this.ip6(buffer.slice(offset + 4), obj, pos + offset + 4);
        }
      } else {
        const advance = (len + 3) & 0xfffc;
        if (advance === 0) { break; }
        offset += advance;
      }
    }
    // no payload TLV (type 9) found, nothing to decode
  }

  // --------------------------------------------------------------------------
  framerelay (buffer, obj, pos) {
    if (buffer[2] === 0x03 && buffer[3] === 0xcc) {
      this.ip4(buffer.slice(4), obj, pos + 4);
    } else if (buffer[2] === 0x08 && buffer[3] === 0x00) {
      this.ip4(buffer.slice(4), obj, pos + 4);
    } else if (buffer[2] === 0x86 && buffer[3] === 0xdd) {
      this.ip6(buffer.slice(4), obj, pos + 4);
    }
  }

  // --------------------------------------------------------------------------
  pcap (buffer, obj) {
    if (this.bigEndian) {
      obj.pcap = {
        ts_sec: buffer.readUInt32BE(0),
        ts_usec: buffer.readUInt32BE(4),
        incl_len: buffer.readUInt32BE(8),
        orig_len: buffer.readUInt32BE(12)
      };
    } else {
      obj.pcap = {
        ts_sec: buffer.readUInt32LE(0),
        ts_usec: buffer.readUInt32LE(4),
        incl_len: buffer.readUInt32LE(8),
        orig_len: buffer.readUInt32LE(12)
      };
    }

    if (this.nanosecond) {
      obj.pcap.ts_usec = Math.floor(obj.pcap.ts_usec / 1000);
    }

    const linkType = (buffer.ngLinkType !== undefined) ? buffer.ngLinkType : this.linkType;

    switch (linkType) {
    case 0: // NULL
      if (buffer[16] === 30) {
        this.ip6(buffer.slice(20, obj.pcap.incl_len + 16), obj, 20);
      } else {
        this.ip4(buffer.slice(20, obj.pcap.incl_len + 16), obj, 20);
      }
      break;
    case 1: // Ether
      this.ether(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 12: // LOOP
    case 101: // RAW
      if ((buffer[16] & 0xF0) === 0x60) {
        this.ip6(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      } else {
        this.ip4(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      }
      break;
    case 107: // Frame Relay
      this.framerelay(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 113: // SLL
      obj.ether = {};
      this.ethertype(buffer.slice(30, obj.pcap.incl_len + 16), obj, 30);
      break;
    case 127: // radiotap
      this.radiotap(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 228: // IPV4
      this.ip4(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 229: // IPV6
      this.ip6(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 239: // NFLOG
      this.nflog(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 274: // IEEE 802.3br mPackets
      this.mpacket(buffer.slice(16, obj.pcap.incl_len + 16), obj, 16);
      break;
    case 276: { // SLL2
      // dispatch on the SLL2 protocol field, payload starts 20 bytes into the SLL2 header
      if (buffer.length < 36) { break; }
      const sll2Ethertype = buffer.readUInt16BE(16);
      this.ethertyperun(sll2Ethertype, buffer.slice(36, obj.pcap.incl_len + 16), obj, 36);
      break;
    }
    default:
      Pcap.#logUnknown('link type', linkType, 'in', this.filename);
      break;
    }
  }

  // --------------------------------------------------------------------------
  decode (buffer, obj) {
    this.readHeader();
    this.pcap(buffer, obj);
  }

  // --------------------------------------------------------------------------
  getHeaderNg () {
    const buffer = this.readHeader();
    const b = Buffer.alloc(32 + 24);

    b.writeUInt32LE(0x0A0D0D0A, 0); // Block Type
    b.writeUInt32LE(32, 4); // Block Len 1
    b.writeUInt32LE(0x1A2B3C4D, 8); // Byte Order Magic
    b.writeUInt16LE(1, 12); // Major
    b.writeUInt16LE(0, 14); // Minor
    b.writeUInt32LE(0xffffffff, 16); // Unknown Section Length 1
    b.writeUInt32LE(0xffffffff, 20); // Unknown Section Length 2
    b.writeUInt32LE(0, 24); // Options
    b.writeUInt32LE(32, 28); // Block Len 2

    b.writeUInt32LE(0x00000001, 32); // Block Type
    b.writeUInt32LE(24, 36); // Block Len 1
    b.writeUInt16LE(this.linkType, 40); // Link Type
    b.writeUInt16LE(0, 42); // Reserved
    b.writeUInt32LE(this.isPcapNG ? (this.ngInterfaces?.[0]?.snaplen ?? 0) : buffer.readUInt32LE(16), 44); // SnapLen
    b.writeUInt32LE(0, 48); // Options
    b.writeUInt32LE(24, 52); // Block Len 2

    return b;
  }

  // --------------------------------------------------------------------------
  // Just the pcapng Section Header Block (no interface blocks). Used by the
  // pcapng exporter which emits one Interface Description Block per distinct
  // link type seen across the exported packets (see makeIdbNg).
  static makeShbNg () {
    const b = Buffer.alloc(32);
    b.writeUInt32LE(0x0A0D0D0A, 0); // Block Type
    b.writeUInt32LE(32, 4); // Block Len 1
    b.writeUInt32LE(0x1A2B3C4D, 8); // Byte Order Magic
    b.writeUInt16LE(1, 12); // Major
    b.writeUInt16LE(0, 14); // Minor
    b.writeUInt32LE(0xffffffff, 16); // Unknown Section Length 1
    b.writeUInt32LE(0xffffffff, 20); // Unknown Section Length 2
    b.writeUInt32LE(0, 24); // Options
    b.writeUInt32LE(32, 28); // Block Len 2
    return b;
  }

  // --------------------------------------------------------------------------
  // A single pcapng Interface Description Block for the given link type.
  static makeIdbNg (linkType, snaplen) {
    const b = Buffer.alloc(24);
    b.writeUInt32LE(0x00000001, 0); // Block Type
    b.writeUInt32LE(24, 4); // Block Len 1
    b.writeUInt16LE(linkType, 8); // Link Type
    b.writeUInt16LE(0, 10); // Reserved
    b.writeUInt32LE(snaplen ?? 0, 12); // SnapLen
    b.writeUInt32LE(0, 16); // Options
    b.writeUInt32LE(24, 20); // Block Len 2
    return b;
  }

  // --------------------------------------------------------------------------
  // Classic little-endian microsecond pcap file header used for exports, so
  // the output never depends on the on-disk format of the source files.
  static makeHeaderPcap (linkType) {
    const b = Buffer.alloc(24);
    b.writeUInt32LE(0xa1b2c3d4, 0); // Magic
    b.writeUInt16LE(2, 4); // Major
    b.writeUInt16LE(4, 6); // Minor
    b.writeInt32LE(0, 8); // Thiszone
    b.writeUInt32LE(0, 12); // Sigfigs
    b.writeUInt32LE(65535, 16); // SnapLen
    b.writeUInt32LE(linkType, 20); // LinkType
    return b;
  }

  // --------------------------------------------------------------------------
  // Link type of a record returned by readPacket: per packet for pcapng
  // sources, per file otherwise.
  static packetLinkType (pcap, packet) {
    return (packet.ngLinkType !== undefined) ? packet.ngLinkType : pcap.linkType;
  }

  // --------------------------------------------------------------------------
  // Timestamp of a readPacket record as { sec, usec }, honoring the source
  // file's byte order and nanosecond magic.
  static packetTime (pcap, packet) {
    let sec, usec;
    if (pcap.bigEndian) {
      sec = packet.readUInt32BE(0);
      usec = packet.readUInt32BE(4);
    } else {
      sec = packet.readUInt32LE(0);
      usec = packet.readUInt32LE(4);
    }
    if (pcap.nanosecond) {
      usec = Math.floor(usec / 1000);
    }
    return { sec, usec };
  }

  // --------------------------------------------------------------------------
  // Rewrite a readPacket record so its 16 byte header matches makeHeaderPcap
  // (little-endian, microseconds). Records from little-endian microsecond
  // sources, which includes everything pcapng, are returned as is.
  static exportRecord (pcap, packet) {
    if (!pcap.bigEndian && !pcap.nanosecond) {
      return packet;
    }
    const { sec, usec } = Pcap.packetTime(pcap, packet);
    const out = Buffer.allocUnsafe(packet.length);
    packet.copy(out, 16, 16);
    out.writeUInt32LE(sec, 0);
    out.writeUInt32LE(usec, 4);
    out.writeUInt32LE(pcap.bigEndian ? packet.readUInt32BE(8) : packet.readUInt32LE(8), 8);
    out.writeUInt32LE(pcap.bigEndian ? packet.readUInt32BE(12) : packet.readUInt32LE(12), 12);
    out.ngLinkType = packet.ngLinkType;
    return out;
  }

  // --------------------------------------------------------------------------
  static #linkTypeNames = {
    0: 'NULL',
    1: 'EN10MB',
    12: 'LOOP',
    101: 'RAW',
    107: 'FRELAY',
    113: 'LINUX_SLL',
    127: 'IEEE802_11_RADIO',
    228: 'IPV4',
    229: 'IPV6',
    239: 'NFLOG',
    274: 'MPACKET',
    276: 'LINUX_SLL2'
  };

  static linkTypeName (linkType) {
    const ltName = Pcap.#linkTypeNames[linkType];
    return ltName ? `${ltName} (${linkType})` : `${linkType}`;
  }

  // --------------------------------------------------------------------------
  // Parse a single pcapng Interface Description Block at pos in buf, returning
  // { linkType, snaplen, tsresol } or undefined if pos isn't a valid IDB. This
  // is the static twin of the instance #parseNgIdb, for callers (the scheme
  // block reader) that build a Pcap without an open fd.
  static parseNgIdbAt (buf, pos) {
    if (pos < 0 || pos + 12 > buf.length) { return undefined; }
    const blockType = buf.readUInt32LE(pos);
    const blockLen = buf.readUInt32LE(pos + 4);
    if (blockType !== 0x00000001 || blockLen < 20 || pos + blockLen > buf.length) {
      return undefined;
    }
    const linkType = buf.readUInt16LE(pos + 8);
    const snaplen = buf.readUInt32LE(pos + 12);
    let tsresol = 1000000;
    let o = pos + 16;
    const optsEnd = pos + blockLen - 4;
    while (o + 4 <= optsEnd) {
      const otype = buf.readUInt16LE(o);
      const olen = buf.readUInt16LE(o + 2);
      o += 4;
      if (otype === 0) { break; }
      if (otype === 9 && olen >= 1) {
        const v = buf.readUInt8(o);
        tsresol = (v & 0x80) ? Math.pow(2, v & 0x7f) : Math.pow(10, v);
      }
      o += olen + ((4 - (olen & 3)) & 3);
    }
    return { linkType, snaplen, tsresol };
  }

  // --------------------------------------------------------------------------
  // Build the interface table (indexed by pcapng interface_id) from a buffer
  // holding the Section Header Block and its Interface Description Blocks. Uses
  // the cached IDB offsets when present, else scans until the first packet.
  static parseNgInterfaces (buf, interfaceOffsets) {
    const ngInterfaces = [];
    if (Array.isArray(interfaceOffsets) && interfaceOffsets.length > 0) {
      for (const off of interfaceOffsets) {
        ngInterfaces.push(Pcap.parseNgIdbAt(buf, off) ?? { linkType: 0, snaplen: 0, tsresol: 1000000 });
      }
      return ngInterfaces;
    }
    let pos = 0;
    while (pos + 12 <= buf.length) {
      const blockType = buf.readUInt32LE(pos);
      const blockLen = buf.readUInt32LE(pos + 4);
      if (blockLen < 12 || pos + blockLen > buf.length) { break; }
      if (blockType === 0x00000001) { // Interface Description Block
        ngInterfaces.push(Pcap.parseNgIdbAt(buf, pos) ?? { linkType: 0, snaplen: 0, tsresol: 1000000 });
      } else if (blockType === 0x00000006 || blockType === 0x00000003) {
        break; // reached the first packet block
      }
      pos += blockLen;
    }
    return ngInterfaces;
  }

  // --------------------------------------------------------------------------
  // Decode one pcapng Enhanced/Simple Packet Block at the start of readBuffer
  // into the classic "[16-byte pcap record header][frame]" shape (little-endian
  // microseconds, ngLinkType attached), the same output as readPacketNg. When
  // readBuffer is too short it returns { need } so a block reader can fetch more
  // and call again; null for an unknown block; undefined for a bad length.
  static decodeNgBlock (readBuffer, ngInterfaces, defaultLinkType) {
    if (readBuffer.length < 32) { return { need: 32 }; }

    const blockType = readBuffer.readUInt32LE(0);
    const blockLen = readBuffer.readUInt32LE(4);

    let interfaceId, tsHigh, tsLow, caplen, dataOffset;
    if (blockType === 0x00000006) { // Enhanced Packet Block
      interfaceId = readBuffer.readUInt32LE(8);
      tsHigh = readBuffer.readUInt32LE(12);
      tsLow = readBuffer.readUInt32LE(16);
      caplen = readBuffer.readUInt32LE(20);
      dataOffset = 28;
    } else if (blockType === 0x00000003) { // Simple Packet Block
      interfaceId = 0;
      tsHigh = 0;
      tsLow = 0;
      caplen = blockLen - 16;
      dataOffset = 12;
    } else {
      return null;
    }

    if (caplen < 0 || caplen > 0xffff) { return undefined; }
    if (readBuffer.length < dataOffset + caplen) { return { need: dataOffset + caplen }; }

    const iface = ngInterfaces?.[interfaceId];
    const tsresol = iface?.tsresol ?? 1000000;
    const ts = tsHigh * 0x100000000 + tsLow;
    const sec = Math.floor(ts / tsresol);
    const usec = Math.floor((ts % tsresol) * 1000000 / tsresol);

    const newBuffer = Buffer.allocUnsafe(16 + caplen);
    newBuffer.writeUInt32LE(sec >>> 0, 0);
    newBuffer.writeUInt32LE(usec >>> 0, 4);
    newBuffer.writeUInt32LE(caplen, 8);
    newBuffer.writeUInt32LE(caplen, 12);
    readBuffer.copy(newBuffer, 16, dataOffset, dataOffset + caplen);
    newBuffer.ngLinkType = iface ? iface.linkType : defaultLinkType;
    return newBuffer;
  }

  /// ///////////////////////////////////////////////////////////////////////////////
  /// / Reassembly array of packets
  /// ///////////////////////////////////////////////////////////////////////////////

  // --------------------------------------------------------------------------
  // Build the datagram from the decoded fragments of it that have been seen so far, which
  // are in the order they were saved. Returns undefined when there are still holes.
  // Same choices as capture (arkime_packet_frags_process): the first last fragment says
  // where the datagram ends, and where fragments overlap the one with the lowest offset
  // wins, the first one saved when they start at the same place.
  static #defragStitch (fragPackets, last) {
    const seen = fragPackets.map(p => p.ip.frag);
    const lastFrag = seen.find(f => !f.more);
    if (!lastFrag) { return undefined; }
    const total = lastFrag.off + lastFrag.payload.length;

    const frags = seen.toSorted((a, b) => a.off - b.off); // stable, so ties stay in saved order
    let covered = 0;
    for (const frag of frags) {
      if (frag.off > covered) { return undefined; } // a hole
      covered = Math.max(covered, frag.off + frag.payload.length);
      if (covered >= total) { break; }
    }
    if (covered < total) { return undefined; }

    const first = frags[0];
    const buffer = Buffer.alloc(first.hdrLen + total);
    first.buffer.copy(buffer, 0, 0, first.hdrLen);
    covered = 0;
    for (const frag of frags) {
      const end = Math.min(frag.off + frag.payload.length, total);
      if (end <= covered) { continue; }
      const from = Math.max(frag.off, covered);
      frag.payload.copy(buffer, first.hdrLen + from, from - frag.off, end - frag.off);
      covered = end;
    }

    // Everything below ip is from the fragment that completed the datagram, same as capture
    // The datagram's header is decoded again, at the same ip layer as the fragments
    const obj = { ...last, ipDepth: last.ip.frag.depth - 1 };
    if (first.v === 4) {
      if (buffer.length > 0xffff) { return undefined; }
      buffer.writeUInt16BE(buffer.length, 2);
      buffer.writeUInt16BE(0, 6);
      first.pcap.ip4(buffer, obj, last.ip.frag.pos);
    } else {
      if (buffer.length - 40 > 0xffff) { return undefined; }
      buffer.writeUInt16BE(buffer.length - 40, 4);
      buffer[first.nxtPos] = first.p;
      first.pcap.ip6(buffer, obj, last.ip.frag.pos);
    }
    return obj;
  }

  // --------------------------------------------------------------------------
  /**
   * Capture parses the reassembled datagram but saves the ip fragments that were on the
   * wire, so before anything looks at the transport layer the fragments need to be put
   * back together. The datagram replaces the fragment that completed it and the other
   * fragments are removed. Fragments that can't be completed are left alone.
   * cutOff is when packets isn't all of the session's packets, then the fragments at the
   * end are a datagram whose other fragments weren't read, so they are removed too.
   * Changes packets in place and returns it.
   */
  static defrag (packets, cutOff) {
    if (!packets.some(p => p?.ip?.frag)) { return packets; }

    // Capture keeps every fragment with the same key together until they make a datagram,
    // whatever they overlap or say about where it ends, and saves them all with it. So
    // all the fragments of a key seen so far are tried as one datagram, the same way.
    // Saved order is the order capture saw them in unless time went backwards, then a
    // choice between two fragments can come out the other way round here.
    const groups = new Map();
    const givenUp = [];
    const remove = new Set();
    let warned = false;
    for (let i = 0; i < packets.length; i++) {
      // A stitched datagram can be a fragment of a tunneled datagram, so keep going
      while (packets[i]?.ip?.frag) {
        const packet = packets[i];
        // Same key as capture, but for the vlan, which isn't decoded here and doesn't
        // need to be: arkime_session_id() takes the vlan, so fragments on different
        // vlans are in different sessions and defrag only ever sees one of them. The
        // vxlan/geneve id is only in the session id when sessionIdTracking says so.
        // An ip4 id is per protocol.
        const key = `${packet.ip.frag.v}-${packet.ip.frag.depth}-${packet.vni ?? ''}-${packet.ip.addr1}-${packet.ip.addr2}-${packet.ip.frag.id}-${packet.ip.frag.v === 4 ? packet.ip.frag.p : ''}`;
        let group = groups.get(key);
        if (!group) {
          group = [];
          group.fragments = 0;
          groups.set(key, group);
        }

        // Like capture an exact duplicate, a retransmit, doesn't count against the datagram
        const frag = packet.ip.frag;
        const duplicate = group.some(j => {
          const other = packets[j].ip.frag;
          return other.off === frag.off && other.more === frag.more && other.payload.equals(frag.payload);
        });
        group.push(i);
        if (!duplicate) { group.fragments++; }

        // Capture gives up on a datagram once it has more than 128 fragments, even when that
        // fragment would complete it, and keeps at most 128 duplicates. So a bigger group was
        // never put together, the next fragment starts again like it did in capture. This also
        // keeps a crafted session from making every later fragment try the whole group again.
        if (group.fragments > 128 || group.length > 256) {
          groups.delete(key);
          givenUp.push(group);
          break;
        }

        let stitched;
        try {
          stitched = Pcap.#defragStitch(group.map(j => packets[j]), packet);
        } catch (e) {
          // The datagram is all there but doesn't decode, leave its fragments as they are
          if (!warned) {
            console.log("WARNING - Couldn't put ip fragments back together", e.message);
            warned = true;
          }
          groups.delete(key);
          break;
        }
        if (!stitched) { break; }

        groups.delete(key);
        for (const j of group) { remove.add(j); }
        remove.delete(i);
        packets[i] = stitched;
      }
    }

    // Capture saves a datagram's fragments together, so when packets isn't all of the session's
    // packets the fragments at the end are for a datagram whose other fragments weren't read,
    // they are removed. If they are all there is, showing part of it is better than nothing.
    let end = packets.length;
    if (cutOff) {
      while (end > 0 && (remove.has(end - 1) || packets[end - 1]?.ip?.frag)) { end--; }
      if (end === 0) { end = packets.length; }
    }

    // What is left wasn't completed. Inside a tunnel capture put the packet in the tunnel's own
    // session, as if the tunnel couldn't be decapsulated. Otherwise a first ip4 fragment still
    // starts with the transport header.
    for (const group of [...groups.values(), ...givenUp]) {
      for (const i of group) {
        if (i >= end) { continue; }
        const frag = packets[i].ip.frag;
        const before = packets[i].beforeTunnel?.[frag.depth - 1];
        if (before) {
          packets[i] = before;
        } else if (frag.v === 4 && frag.off === 0) {
          try {
            delete packets[i].ip.data;
            packets[i].ip.p = frag.p;
            frag.pcap.ip4payload(frag.buffer, packets[i], frag.pos);
          } catch (e) {
            packets[i].ip.p = 0;
            packets[i].ip.data = frag.payload;
          }
        }
      }
    }

    if (remove.size > 0 || end < packets.length) {
      let n = 0;
      for (let i = 0; i < end; i++) {
        if (!remove.has(i)) { packets[n++] = packets[i]; }
      }
      packets.length = n;
    }
    return packets;
  }

  // --------------------------------------------------------------------------
  // Consecutive packets from the same side are joined into one result. layer is where the
  // data is, withPort adds its sport to the key.
  static #reassembleSimple (packets, numPackets, layer, withPort) {
    const results = [];
    try {
      packets.length = Math.min(packets.length, numPackets);

      // An ip fragment left over from a datagram that wasn't all saved has no transport
      // layer, it goes with the other packets from its ip and shows its ip payload
      const keyOf = (packet) => withPort ? `${packet.ip.addr1}:${packet[layer].sport}` : packet.ip.addr1;
      const ipKeys = new Map();
      for (const packet of packets) {
        if (packet[layer] && !ipKeys.has(packet.ip.addr1)) {
          ipKeys.set(packet.ip.addr1, keyOf(packet));
        }
      }

      for (const packet of packets) {
        const key = packet[layer] ? keyOf(packet) : (ipKeys.get(packet.ip?.addr1) ?? packet.ip?.addr1);
        const data = packet[layer] ? packet[layer].data : (packet.ip?.data ?? EMPTY_BUFFER);
        if (results.length === 0 || key !== results[results.length - 1].key) {
          results.push({
            key,
            buffers: [data],
            ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000)
          });
        } else {
          results[results.length - 1].buffers.push(data);
        }
      }
      for (const result of results) {
        result.data = Buffer.concat(result.buffers);
        delete result.buffers;
      }
      return { results };
    } catch (err) {
      return { err, results };
    }
  }

  // --------------------------------------------------------------------------
  static reassemble_icmp (packets, numPackets) {
    return Pcap.#reassembleSimple(packets, numPackets, 'icmp', false);
  }

  // --------------------------------------------------------------------------
  static reassemble_udp (packets, numPackets) {
    return Pcap.#reassembleSimple(packets, numPackets, 'udp', true);
  }

  // --------------------------------------------------------------------------
  static reassemble_sctp (packets, numPackets) {
    return Pcap.#reassembleSimple(packets, numPackets, 'sctp', true);
  }

  // --------------------------------------------------------------------------
  static reassemble_esp (packets, numPackets) {
    return Pcap.#reassembleSimple(packets, numPackets, 'esp', false);
  }

  // --------------------------------------------------------------------------
  static reassemble_generic_ip (packets, numPackets) {
    const results = [];
    packets.length = Math.min(packets.length, numPackets);
    for (const packet of packets) {
      const key = packet.ip?.addr1;
      const data = packet.tcp?.data ?? packet.udp?.data ?? packet.ip?.data ?? EMPTY_BUFFER;
      if (results.length === 0 || key !== results[results.length - 1].key) {
        results.push({
          key,
          buffers: [data],
          ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000)
        });
      } else {
        results[results.length - 1].buffers.push(data);
      }
    }
    for (const result of results) {
      result.data = Buffer.concat(result.buffers);
      delete result.buffers;
    }
    return { results };
  }

  // --------------------------------------------------------------------------
  static reassemble_generic_ether (packets, numPackets) {
    const results = [];
    packets.length = Math.min(packets.length, numPackets);
    for (const packet of packets) {
      const key = packet.ether?.addr1;
      const data = packet.ether?.data ?? EMPTY_BUFFER;
      if (results.length === 0 || key !== results[results.length - 1].key) {
        results.push({
          key,
          buffers: [data],
          ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000)
        });
      } else {
        results[results.length - 1].buffers.push(data);
      }
    }
    for (const result of results) {
      result.data = Buffer.concat(result.buffers);
      delete result.buffers;
    }
    return { results };
  }

  // Needs to be rewritten since it's possible for packets to be
  // dropped by windowing and other things to actually be displayed allowed.
  // If multiple tcp sessions in one arkime session display can be wacky/wrong.

  // --------------------------------------------------------------------------
  // Most zero fill for missing tcp data in one reassembly, a lossy real capture needed under 7MB
  static #maxTcpGapFill = 16 * 1024 * 1024;

  static async reassemble_tcp (packets, numPackets, skey) {
    try {
    // Remove rst and 0 length packets and figure out min/max seq number.
    // Like capture, data on a SYN or SYN-ACK (tcp fast open) is the start of the stream,
    // one past the SYN's seq, and the first copy wins if it is sent again later. A SYN
    // with another ISN isn't this connection's data.
      const packets2 = [];
      const info = {};
      const keys = [];
      const isn = {};
      for (let packet of packets) {
        const key = packet.ip.addr1 + ':' + packet.tcp.sport;
        // The ISN is the first SYN's, which most of the time has no data
        if (packet.tcp.synflag) { isn[key] ??= packet.tcp.seq; }
        if (packet.tcp.data.length === 0 || packet.tcp.rstflag) {
          continue;
        }
        if (packet.tcp.synflag) {
          if (isn[key] !== packet.tcp.seq) { continue; }
          packet = { ...packet, tcp: { ...packet.tcp, seq: (packet.tcp.seq + 1) % 0x100000000 } };
        }
        if (!info[key]) {
          info[key] = { min: packet.tcp.seq, max: packet.tcp.seq, wrapseq: false, wrapack: false };
          keys.push(key);
        } else if (info[key].min > packet.tcp.seq) {
          info[key].min = packet.tcp.seq;
        } else if (info[key].max < packet.tcp.seq) {
          info[key].max = packet.tcp.seq;
        }

        packets2.push(packet);
      }

      if (keys.length === 1) {
        const key = packets[0].ip.addr2 + ':' + packets[0].tcp.dport;
        info[key] = { min: packets[0].tcp.ack, max: packets[0].tcp.ack, wrapseq: false, wrapack: false };
        keys.push(key);
      }

      packets = packets2;

      if (packets.length === 0) {
        return { results: packets };
      }

      // Do we need to wrap the packets
      let needwrap = false;
      if (info[keys[0]] && info[keys[0]].max - info[keys[0]].min > 0x7fffffff) {
        info[keys[0]].wrapseq = true;
        info[keys[1]].wrapack = true;
        needwrap = true;
      }

      if (info[keys[1]] && info[keys[1]].max - info[keys[1]].min > 0x7fffffff) {
        info[keys[1]].wrapseq = true;
        info[keys[0]].wrapack = true;
        needwrap = true;
      }

      // Wrap the packets
      if (needwrap) {
        for (const packet of packets) {
          const key = packet.ip.addr1 + ':' + packet.tcp.sport;
          if (info[key].wrapseq && packet.tcp.seq < 0x7fffffff) {
            packet.tcp.seq += 0xffffffff;
          }

          if (info[key].wrapack && packet.tcp.ack < 0x7fffffff) {
            packet.tcp.ack += 0xffffffff;
          }
        }
      }

      // Sort Packets
      const clientKey = packets[0].ip.addr1 + ':' + packets[0].tcp.sport;
      packets.sort((a, b) => {
        if ((a.ip.addr1 === b.ip.addr1) && (a.tcp.sport === b.tcp.sport)) {
          return (a.tcp.seq - b.tcp.seq);
        }

        if (clientKey === a.ip.addr1 + ':' + a.tcp.sport) {
          return ((a.tcp.seq + a.tcp.data.length - 1) - b.tcp.ack);
        }

        return (a.tcp.ack - (b.tcp.seq + b.tcp.data.length - 1));
      });

      // Truncate
      packets.length = Math.min(packets.length, numPackets);

      // Now divide up conversation
      let clientSeq = 0;
      let serverSeq = 0;
      let start = 0;
      let previous = 0;
      let gapFill = 0;

      // Organize packets, yielding every 50 packets to avoid blocking
      const results = [];
      for (let i = 0; i < packets.length; i++) {
        const packet = packets[i];
        if (i % 50 === 0) {
          await ArkimeUtil.yield();
        }
        const pkey = packet.ip.addr1 + ':' + packet.tcp.sport;
        if (pkey === clientKey) {
          if (clientSeq >= (packet.tcp.seq + packet.tcp.data.length)) {
            continue;
          }
          clientSeq = (packet.tcp.seq + packet.tcp.data.length);
        } else {
          if (serverSeq >= (packet.tcp.seq + packet.tcp.data.length)) {
            continue;
          }
          serverSeq = (packet.tcp.seq + packet.tcp.data.length);
        }

        if (results.length === 0 || pkey !== results[results.length - 1].key) {
          previous = start = packet.tcp.seq;
          results.push({
            key: pkey,
            buffers: [packet.tcp.data],
            length: packet.tcp.data.length,
            ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000)
          });
        } else if (packet.tcp.seq - previous > 0xffff ||
                   gapFill + (packet.tcp.seq - start - results[results.length - 1].length) > Pcap.#maxTcpGapFill) {
          results.push({ key: '', buffers: [], length: 0, ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000) });
          // Larger than max window size packets missing, or so many missing that zero filling
          // them all would use too much memory
          previous = start = packet.tcp.seq;
          results.push({
            key: pkey,
            buffers: [packet.tcp.data],
            length: packet.tcp.data.length,
            ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000)
          });
        } else {
          previous = packet.tcp.seq;
          const lastResult = results[results.length - 1];
          const gapSize = packet.tcp.seq - start - lastResult.length;
          if (gapSize > 0) {
            // Missing data, zero fill
            lastResult.buffers.push(Buffer.alloc(gapSize));
            lastResult.length += gapSize;
            gapFill += gapSize;
          } else if (gapSize < 0) {
            // Retransmitted data, trim off front
            if (-gapSize >= packet.tcp.data.length) {
              packet.tcp.data = EMPTY_BUFFER;
            } else {
              packet.tcp.data = packet.tcp.data.slice(-gapSize);
            }
          }
          lastResult.buffers.push(packet.tcp.data);
          lastResult.length += packet.tcp.data.length;
        }
      }

      // Yield before final assembly
      await ArkimeUtil.yield();

      // Combine buffers
      for (const result of results) {
        result.data = Buffer.concat(result.buffers);
        delete result.buffers;
      }
      if (skey !== results[0].key) {
        results.unshift({ data: EMPTY_BUFFER, key: skey });
      }

      return { results };
    } catch (err) {
      return { err };
    }
  }

  // --------------------------------------------------------------------------
  static packetFlow (session, packets, numPackets) {
    packets = packets.slice(0, numPackets);

    let sKey = Pcap.keyFromSession(session);
    if (!packets[0].ip || packets[0].ip.p !== 6) {
      sKey = Pcap.key(packets[0]);
    }
    let dKey;

    const results = packets.map((packet) => {
      const result = {
        key: Pcap.key(packet),
        ts: packet.pcap.ts_sec * 1000 + Math.round(packet.pcap.ts_usec / 1000)
      };

      const match = result.key === sKey;
      if (!dKey && !match) { dKey = result.key; }
      result.src = match;

      if (!packet.ip) {
        result.data = packet.ether?.data ?? EMPTY_BUFFER;
      } else {
        // A fragment, or a packet too short for its transport header, only has ip data
        const layer = { 1: 'icmp', 58: 'icmp', 6: 'tcp', 17: 'udp', 132: 'sctp', 50: 'esp' }[packet.ip.p];
        switch (layer && packet[layer] ? packet.ip.p : -1) {
        case 1:
        case 58:
          result.data = packet.icmp.data;
          break;
        case 6:
          result.data = packet.tcp.data;
          result.tcpflags = {
            syn: packet.tcp.synflag,
            ack: packet.tcp.ackflag,
            psh: packet.tcp.pshflag,
            rst: packet.tcp.rstflag,
            fin: packet.tcp.finflag,
            urg: packet.tcp.urgflag
          };
          break;
        case 17:
          result.data = packet.udp.data;
          break;
        case 132:
          result.data = packet.sctp.data;
          break;
        case 50:
          result.data = packet.esp.data;
          break;
        default:
          result.data = packet.ip.data ?? EMPTY_BUFFER;
          break;
        }
      }

      return result;
    });

    return { sKey, dKey, results };
  }

  // --------------------------------------------------------------------------
  static key (packet) {
    if (!packet.ip) { return packet.ether?.addr1; }
    const sep = packet.ip.addr1.includes(':') ? '.' : ':';
    const addr1 = ipaddr.parse(packet.ip.addr1).toString();
    // A fragment, or a packet too short for its transport header, has no port
    const transport = { 6: packet.tcp, 17: packet.udp, 132: packet.sctp }[packet.ip.p];
    return transport ? `${addr1}${sep}${transport.sport}` : addr1;
  }

  // --------------------------------------------------------------------------
  // undefined if the session has no source to make a key from
  static keyFromSession (session) {
    if (!ArkimeUtil.isString(session.source?.ip)) { return undefined; }
    switch (session.ipProtocol) {
    case 6: // tcp
    case 'tcp':
    case 17: // udp
    case 'udp':
    case 132: // sctp
    case 'sctp':
      const sep = session.source.ip.includes(':') ? '.' : ':';
      if (!ipaddr.isValid(session.source.ip)) { return undefined; }
      return `${ipaddr.parse(session.source.ip).toString()}${sep}${session.source.port}`;
    default:
      return session.source.ip;
    }
  }
}

module.exports = Pcap;
