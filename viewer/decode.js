/******************************************************************************/
/* decode.js  -- The pcap decoding code.
 *
 * To fix bugs you can just do `node decode.js [OPTIONS] [FILE]`
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const Stream = require('stream');
const Readable = Stream.Readable;
const Transform = Stream.Transform;
const Writable = Stream.Writable;
const zlib = require('zlib');
const through = require('through2');
const peek = require('peek-stream');
const async = require('async');
const cryptoLib = require('crypto');
const ArkimeUtil = require('../common/arkimeUtil');

const MAX_BODY_SIZE = 32 * 1024 * 1024;
// Most uncompressed body bytes one decode keeps across all its bodies, a few KB of gzip can
// inflate to gigabytes. Hex output is many times larger than its input, so it gets less.
const MAX_UNCOMPRESSED_TOTAL = 64 * 1024 * 1024;
const MAX_UNCOMPRESSED_TOTAL_HEX = 8 * 1024 * 1024;
const uncompressedLeft = Symbol('uncompressedLeft');
// Most bytes one decode turns into html across all its items. Hex makes about 6 characters for
// each byte, up to 11 with escaping, and node can't make a string over 512M characters.
const MAX_RENDERED_TOTAL = 32 * 1024 * 1024;
const renderedLeft = Symbol('renderedLeft');
// The most of a header in a message part that is looked at
const MAX_MIME_LINE = 64 * 1024;
// Most bodies one decode has decoders running for at once, each needs about 50KB
const MAX_RUNNING_BODIES = 10;
// Most bytes one decode highlights for a find, each can turn into 80 characters of html
const MAX_FIND_BYTES = 1024 * 1024;
const findLeft = Symbol('findLeft');

const internals = {
  registry: {},
  settings: {},
  debug: 0
};

/// /////////////////////////////////////////////////////////////////////////////
function mkname (stream, streamName) {
  if (!mkname.cnt) { mkname.cnt = {}; }
  if (!mkname.cnt[streamName]) { mkname.cnt[streamName] = 0; }
  mkname.cnt[streamName]++;
  stream.arkimeName = streamName + '-' + mkname.cnt[streamName];
}
/// /////////////////////////////////////////////////////////////////////////////
// The part of the item's data there is still room to turn into html
function renderData (options, item) {
  options[renderedLeft] ??= MAX_RENDERED_TOTAL;
  let data = item.data;
  if (data.length > options[renderedLeft]) {
    data = data.subarray(0, options[renderedLeft]);
    item.truncated = true;
  }
  options[renderedLeft] -= data.length;
  return data;
}
/// /////////////////////////////////////////////////////////////////////////////
class ItemTransform extends Transform {
  constructor (options) {
    super({ objectMode: true });
    this._itemTransform = {
      state: 0,
      max: options.maxPeekItems || 1,
      items: []
    };
  }

  _transform (item, encoding, callback) {
    if (!item) {
      return callback();
    }

    const self = this;
    switch (self._itemTransform.state) {
    case 0:
      self._itemTransform.items.push(item);
      if (self._shouldProcess(item)) {
        self._itemTransform.state = 1;
        async.each(self._itemTransform.items, function (eachItem, cb) {
          try {
            self._process(eachItem, function (err, data) {
              if (data) {
                self.push(data);
              }
              return cb();
            });
          } catch (err) {
            cb(err);
            console.log("Couldn't decode", err);
          }
        }, function (err) {
          self._itemTransform.items = [];
          return callback();
        });
        return;
      }
      if (self._itemTransform.items.length === self._itemTransform.max) {
        self._itemTransform.state = 2;
        while ((item = self._itemTransform.items.shift())) {
          self.push(item);
        }
        self._itemTransform.items = [];
      }
      return callback();
    case 1:
      try {
        return self._process(item, callback);
      } catch (err) {
        return callback(err);
      }
    case 2:
      return callback(null, item);
    }
  }

  _flush (callback) {
    if (this._itemTransform.state === 1) {
      return this._finish(callback);
    }

    let item;
    while ((item = this._itemTransform.items.shift())) {
      this.push(item);
    }

    callback();
  }
}

/// /////////////////////////////////////////////////////////////////////////////
class Pcap2ItemStream extends Readable {
  constructor (options, pcap) {
    super({ objectMode: true });
    mkname(this, 'Pcap2ItemStream');
    this.data = pcap || [];
  }

  _read (size) {
    const data = this.data;
    for (let i = 0; i < data.length; i++) {
      data[i].client = (i % 2);
      this.push(data[i]);
    }
    this.push(null);
  }
}

/// /////////////////////////////////////////////////////////////////////////////
// The decoder for a body whose Content-Encoding is deflate, supposed to have the zlib header
// but some servers send raw deflate. Undefined if it isn't really deflate.
function createDeflateStream (data) {
  const header = data[0] % 16 === 8 && data[0] < 0x80 && data.readUInt16BE(0) % 31 === 0;
  try {
    (header ? zlib.inflateSync : zlib.inflateRawSync)(data, { finishFlush: zlib.constants.Z_SYNC_FLUSH, maxOutputLength: 0x10000 });
  } catch (err) {
    // A start that inflates to more than the limit is fine
    if (err.code !== 'ERR_BUFFER_TOO_LARGE') { return undefined; }
  }
  return header ? zlib.createInflate() : zlib.createInflateRaw();
}

/// /////////////////////////////////////////////////////////////////////////////
function createUncompressStream (options, context) {
  // deflate has no magic number, so it needs enough data to try
  return peek({ newline: false, maxBuffer: context.contentEncoding === 'deflate' ? 4096 : 4 }, function (data, swap) {
    if (data.length < 3) {
      return swap(null, through());
    }

    // Only the first uncompress of a body removes its Content-Encoding
    const encoding = context.contentEncoding;
    context.contentEncoding = undefined;

    let s;
    if (data[0] === 0x1f && data[1] === 0x8b && data[2] === 8) {
      s = zlib.createGunzip();
    } else if (encoding === 'deflate') {
      s = createDeflateStream(data);
    } else if (encoding === 'zstd' && data.length >= 4 && data.readUInt32LE(0) === 0xfd2fb528) {
      // RFC 9659 says 8MB is the biggest window for HTTP
      s = zlib.createZstdDecompress({ params: { [zlib.constants.ZSTD_d_windowLogMax]: 23 } });
    }

    if (!s) {
      return swap(null, through());
    }

    // The collector counts what an inflated body adds against the decode's total
    context.uncompressed = true;
    return swap(null, s);
  });
}

/// /////////////////////////////////////////////////////////////////////////////
function createUnbase64Stream (options, context) {
  return through(function (data, encoding, callback) {
    callback(null, Buffer.from(data.toString('binary'), 'base64'));
  });
}

/// /////////////////////////////////////////////////////////////////////////////
function createKeyUnxorStream (options, context) {
  return through(function (data, encoding, callback) {
    if (this.state === undefined) {
      if (!options['BODY-UNXOR']) {
        this.state = 2;
        return callback(null, data);
      }

      this.pos = 0;
      this.state = 1;

      if (+options['BODY-UNXOR'].skip) {
        data = data.slice(+options['BODY-UNXOR'].skip);
      }
      if (options['BODY-UNXOR'].key !== undefined) {
        this.key = Buffer.from(options['BODY-UNXOR'].key, 'hex');
      } else if (+options['BODY-UNXOR'].keyLength) {
        this.key = data.slice(0, +options['BODY-UNXOR'].keyLength);
        data = data.slice(+options['BODY-UNXOR'].keyLength);
      } else {
        this.state = 2;
      }
    }

    if (this.state === 1) {
      let pos = this.pos;
      const key = this.key;
      for (let i = 0; i < data.length; i++) {
        data[i] ^= key[pos];
        pos = (pos + 1) % key.length;
      }
      this.pos = pos;
    }

    callback(null, data);
  });
}
/// /////////////////////////////////////////////////////////////////////////////
function createUnxorBruteGzip (options, context) {
  return through(function (data, encoding, callback) {
    if (this.state === undefined) {
      if (!options['BODY-UNXORBRUTEGZ']) {
        this.state = 2;
        return callback(null, data);
      }

      const gzip = Buffer.from('1f8b08000000000002', 'hex');
      const tmp = Buffer.alloc(gzip.length * 2);
      this.state = 2;

      done:
      for (let klen = 1; klen <= 4; klen++) {
        const key = Buffer.alloc(klen);
        for (let d = 0; d < data.length - gzip.length; d++) {
          for (let k = 0; k < klen; k++) {
            key[k] = data[d + k] ^ gzip[k];
          }
          for (let g = 0; g < gzip.length; g++) {
            tmp[g] = data[d + g] ^ key[g % key.length];
          }
          let j;
          for (j = 0; j < gzip.length; j++) {
            if (tmp[j] !== gzip[j]) {
              break;
            }
          }
          if (j === gzip.length) {
            data = data.slice(d);
            this.key = key;
            this.pos = 0;
            this.state = 1;
            break done;
          }
        }
      }
    }

    if (this.state === 1) {
      let pos = this.pos;
      const key2 = this.key;
      for (let l = 0; l < data.length; l++) {
        data[l] ^= key2[pos];
        pos = (pos + 1) % key2.length;
      }
      this.pos = pos;
    }

    callback(null, data);
  });
}

/// /////////////////////////////////////////////////////////////////////////////
class CollectBodyStream extends Writable {
  // pipes are the body's decoders, pipes[0] is the stream the body is written to
  constructor (collector, item, headerInfo, pipes) {
    super();
    mkname(this, 'CollectBodyStream');

    this.collector = collector;
    this.item = item;
    this.headerInfo = headerInfo;
    this.pipes = pipes;

    this.buffers = [];
    this.length = 0;

    this.on('finish', function (err) {
      this.collector.bodyDone(item, Buffer.concat(this.buffers, this.length), this.headerInfo);
      this.collector.bodies.done();
    });

    // A decoder error, like a gzip body cut short by missing packets, never ends this stream,
    // so the body ends with what was decoded, else the decode would never finish
    for (let i = 1; i < pipes.length; i++) {
      pipes[i].on('error', () => this.#stop());
    }
  }

  // The uncompressed bytes the whole decode can still keep, shared by all its bodies
  static #left (options) {
    options[uncompressedLeft] ??= options.order?.includes('ITEM-HEX') ? MAX_UNCOMPRESSED_TOTAL_HEX : MAX_UNCOMPRESSED_TOTAL;
    return options[uncompressedLeft];
  }

  // Stop the decoders, so a gunzip doesn't keep inflating, and end the body with what it has
  #stop () {
    if (this.stopped) { return; }
    this.stopped = true;
    this.pipes[this.pipes.length - 1].unpipe(this);
    // pipes[0] is still written to by the item stream, the ones after it are only ours
    for (let i = 1; i < this.pipes.length; i++) {
      this.pipes[i].destroy();
    }
    if (!this.writableEnded) {
      this.end();
    }
  }

  _write (chunk, encoding, callback) {
    if (this.stopped) {
      return callback(null);
    }

    let max = MAX_BODY_SIZE - this.length;
    const options = this.collector.options;
    if (this.headerInfo.uncompressed && options) {
      max = Math.min(max, CollectBodyStream.#left(options));
    }

    const cut = chunk.length > max;
    if (cut) {
      chunk = chunk.subarray(0, max);
    }
    this.buffers.push(chunk);
    this.length += chunk.length;
    if (this.headerInfo.uncompressed && options) {
      options[uncompressedLeft] -= chunk.length;
    }

    if (cut) {
      console.log('WARNING - body truncated at', this.length, 'bytes', ArkimeUtil.sanitizeStr(this.headerInfo.bodyName ?? ''));
      this.headerInfo.truncated = true;
      this.#stop();
    }
    callback(null);
  }
}

/// /////////////////////////////////////////////////////////////////////////////
// The bodies an item stream finds. Only a few are decoded at once, the others wait as the captured bytes they are.
class BodyQueue {
  #collector;
  #running = 0;
  #waiting = [];

  constructor (collector) {
    this.#collector = collector;
  }

  // Returns the body to write to and end, collector.bodyDone is called once it is decoded
  add (item, info, order) {
    const body = { item, info, order, chunks: [], ended: false };
    body.write = (chunk) => { if (body.stream) { body.stream.write(chunk); } else { body.chunks.push(chunk); } };
    body.end = () => { body.ended = true; body.stream?.end(); };
    if (this.#running < MAX_RUNNING_BODIES) {
      this.#start(body);
    } else {
      this.#waiting.push(body);
    }
    return body;
  }

  #start (body) {
    this.#running++;
    body.stream = new Stream.PassThrough();
    mkname(body.stream, 'bufferStream');
    const pipes = exports.createPipeline(this.#collector.options, body.order, body.stream, body.info);
    pipes[pipes.length - 1].pipe(new CollectBodyStream(this.#collector, body.item, body.info, pipes));
    for (const chunk of body.chunks) { body.stream.write(chunk); }
    body.chunks = [];
    if (body.ended) { body.stream.end(); }
  }

  #next = 0;
  done () {
    this.#running--;
    if (this.#next === this.#waiting.length) { return; }
    const body = this.#waiting[this.#next];
    this.#waiting[this.#next++] = undefined;
    this.#start(body);
  }
}

/// /////////////////////////////////////////////////////////////////////////////
class ItemSMTPStream extends ItemTransform {
  static STATES = {
    cmd: 1,
    header: 2,
    data: 3,
    mime: 4,
    mimedata: 5,
    starttls: 6,
    ignore: 7
  };

  constructor (options) {
    super({ maxPeekItems: 3 });
    mkname(this, 'ItemSMTPStream');
    this.states = [ItemSMTPStream.STATES.cmd, ItemSMTPStream.STATES.cmd];
    this.buffers = [];
    this.options = options;
    this.bodyNum = 0;
    this.runningStreams = 0;
    this.bodies = new BodyQueue(this);
    this.itemPos = 0;
    this.bdat = []; // The message each side is sending in BDAT chunks, line is the start of the next line
  }

  _shouldProcess (item) {
    return (item.data.length >= 4 && item.data.slice(0, 4).toString().match(/(HELO|EHLO)/));
  }

  _process (item, callback) {
    if (internals.debug > 0) {
      console.log('ItemSMTPStream._process', item);
    }

    const mail = ItemSMTPStream.#newMail(this.states[item.client]);
    this.#lines(item, item.data.toString('binary'), mail, false);
    this.states[item.client] = mail.state;

    if (this.buffers.length > 0) {
      this.#addBuffer(item, mail, mail.state, false);
    }
    callback();
  }

  // What the line machine has to remember, a message sent in BDAT chunks keeps it between them
  static #newMail (state) {
    return { state, header: '', mime: undefined, boundaries: Object.create(null), bodyType: 'file', bodyName: 'unknown' };
  }

  // Take what data has of the current BDAT chunk, returns the position after it
  #bdatChunk (item, data, pos) {
    const bdat = this.bdat[item.client];
    const part = data.substring(pos, pos + bdat.remaining);
    bdat.remaining -= part.length;
    if (bdat.remaining === 0 && bdat.last) {
      bdat.line += part;
      this.#bdatEnd(item);
      return pos + part.length;
    }

    // A chunk can end anywhere, decode the whole lines. A CR at the end can still get its LF.
    const end = Math.max(part.lastIndexOf('\n'), part.slice(0, -1).lastIndexOf('\r')) + 1;
    if (end > 0) {
      const lines = bdat.line + part.substring(0, end);
      bdat.line = part.substring(end);
      this.#bdatLines(item, bdat, lines, false);
    } else {
      bdat.line += part;
    }
    return pos + part.length;
  }

  // Decode the rest of a BDAT message
  #bdatEnd (item) {
    const bdat = this.bdat[item.client];
    this.bdat[item.client] = undefined;
    this.#bdatLines(item, bdat, bdat.line, true);
  }

  // The text of a message is shown where it was sent, only an attachment waits for the next chunk
  #bdatLines (item, bdat, lines, end) {
    const { mail } = bdat;
    if (bdat.attachment) {
      if (this.buffers.length > 0) {
        this.#addBuffer(item, mail, mail.state, false);
      }
      this.buffers = bdat.attachment;
      bdat.attachment = undefined;
    }
    this.#lines(item, lines, mail, true);

    if (mail.state === ItemSMTPStream.STATES.mimedata && mail.mime?.doit === 1) {
      if (end) {
        this.#addBuffer(item, mail, mail.state, true);
      } else {
        bdat.attachment = this.buffers;
        this.buffers = [];
      }
    }
  }

  #addBuffer (item, mail, newState, mimeData) {
    if (mimeData) {
      const headerInfo = { bodyType: mail.bodyType, bodyName: mail.bodyName, bodyNum: ++this.bodyNum, itemPos: ++this.itemPos };
      const order = this.options['ITEM-SMTP'] ? this.options['ITEM-SMTP'].order || [] : [];
      this.runningStreams++;
      const body = this.bodies.add(item, headerInfo, order);
      body.write(Buffer.from(this.buffers.join('\n') + '\n'));
      body.end();
    } else {
      const buf = {
        client: item.client,
        ts: item.ts,
        data: Buffer.from(this.buffers.join('\n') + '\n'),
        itemPos: ++this.itemPos
      };

      this.push(buf);
    }
    mail.state = newState;
    this.buffers = [];
  }

  // Run the lines of data through the machine. chunk is true for the inside of a BDAT message,
  // which has no . at the end
  #lines (item, data, mail, chunk) {
    let matches;
    let boundary;
    const eol = /\r?\n|\r/g;
    let pos = 0;
    if (!chunk && this.bdat[item.client]?.remaining > 0) {
      pos = this.#bdatChunk(item, data, pos);
    }

    linesloop:
    while (pos < data.length) {
      const start = pos;
      eol.lastIndex = pos;
      const end = eol.exec(data);
      const line = data.substring(pos, end ? end.index : data.length);
      pos = end ? eol.lastIndex : data.length;

      switch (mail.state) {
      case ItemSMTPStream.STATES.cmd: {
        const upper = line.toUpperCase();
        // A new message or login drops one whose last chunk never came, show what there is of it
        if (this.bdat[item.client] && upper.match(/^(MAIL|RSET|HELO|EHLO|DATA|STARTTLS|QUIT)\b/)) {
          if (this.buffers.length > 0) {
            this.#addBuffer(item, mail, ItemSMTPStream.STATES.cmd, false);
          }
          this.#bdatEnd(item);
        }
        this.buffers.push(line);

        if ((matches = upper.match(/^BDAT +(\d{1,10})( +LAST)? *$/))) {
          this.bdat[item.client] ??= { mail: ItemSMTPStream.#newMail(ItemSMTPStream.STATES.header), line: '' };
          this.bdat[item.client].remaining = +matches[1];
          this.bdat[item.client].ts = item.ts;
          this.bdat[item.client].last = matches[2] !== undefined;
          pos = this.#bdatChunk(item, data, pos);
        } else if (upper === 'DATA') {
          mail.state = ItemSMTPStream.STATES.header;
          mail.header = '';
          mail.boundaries = Object.create(null);
        } else if (upper === 'STARTTLS') {
          mail.state = ItemSMTPStream.STATES.starttls;
        }
        break;
      }
      case ItemSMTPStream.STATES.header:
        this.buffers.push(line);
        if (line[0] === ' ' || line[0] === '\t') {
          mail.header += line;
          continue;
        }
        if (mail.header.substr(0, 13).toLowerCase() === 'content-type:') {
          if ((matches = mail.header.match(/boundary\s*=\s*("?)([^"]*)\1/))) {
            mail.boundaries[matches[2]] = 1;
          }
        }
        if (line === '') {
          mail.state = ItemSMTPStream.STATES.data;
          continue;
        }
        mail.header = line;
        break;
      case ItemSMTPStream.STATES.data:
        this.buffers.push(line);
        if (!chunk && line === '.') {
          mail.state = ItemSMTPStream.STATES.cmd;
          continue;
        }

        if (line[0] === '-') {
          boundary = line.substr(2);
          if (boundary.substr(-2) === '--' && mail.boundaries[boundary.slice(0, -2)]) {
            this.#addBuffer(item, mail, ItemSMTPStream.STATES.data, false);
            this.buffers.push(line);
            mail.mime = { line: '', base64: 0, doit: 0 };
            continue linesloop;
          } else if (mail.boundaries[boundary]) {
            this.#addBuffer(item, mail, ItemSMTPStream.STATES.mime, false);
            this.buffers.push(line);
            mail.mime = { line: '', base64: 0, doit: 0 };
            continue linesloop;
          }
        }
        break;
      case ItemSMTPStream.STATES.mime:
        if (!chunk && line === '.') {
          mail.state = ItemSMTPStream.STATES.cmd;
          this.buffers.push(line);
          continue;
        }

        this.buffers.push(line);

        if (!mail.mime) {
          mail.mime = { line: '', base64: 0, doit: 0 };
        }
        if (line[0] === ' ' || line[0] === '\t') {
          if (mail.mime.line.length < MAX_MIME_LINE) { mail.mime.line += line.slice(0, MAX_MIME_LINE); }
          continue;
        }

        if (mail.mime.line.substr(0, 13).toLowerCase() === 'content-type:') {
          if ((matches = mail.mime.line.match(/boundary\s*=\s*("?)([^"]*)\1/))) {
            mail.boundaries[matches[2]] = 1;
          }
          if ((matches = mail.mime.line.match(/name\s*=\s*("?)([^"]*)\1/))) {
            mail.bodyName = matches[2];
          }

          if (mail.mime.line.match(/content-type: image/i)) {
            mail.bodyType = 'image';
          } else if (mail.mime.line.match(/content-type: text/i)) {
            mail.bodyType = 'text';
          } else {
            mail.bodyType = 'file';
          }
        } else if (mail.mime.line.match(/content-disposition:/i)) {
          if ((matches = mail.mime.line.match(/filename\s*=\s*("?)([^"]*)\1/))) {
            mail.bodyName = matches[2];
          }
        } else if (mail.mime.line.match(/^content-transfer-encoding:/i) && mail.mime.line.toLowerCase().includes('base64')) {
          mail.mime.base64 = 1;
          mail.mime.doit = 1;
        }
        if (line === '') {
          this.#addBuffer(item, mail, ItemSMTPStream.STATES.mimedata, false);
          continue;
        }
        mail.mime.line = line.slice(0, MAX_MIME_LINE);
        break;
      case ItemSMTPStream.STATES.mimedata:
        if (!chunk && line === '.') {
          this.#addBuffer(item, mail, ItemSMTPStream.STATES.cmd, true);
          this.buffers.push(line);
          continue;
        }

        if (line[0] === '-') {
          boundary = line.substr(2);
          if (boundary.substr(-2) === '--' && mail.boundaries[boundary.slice(0, -2)]) {
            this.#addBuffer(item, mail, ItemSMTPStream.STATES.data, mail.mime.doit === 1);
            this.buffers.push(line);
            mail.mime = { line: '', base64: 0, doit: 0 };
            continue linesloop;
          } else if (mail.boundaries[boundary]) {
            this.#addBuffer(item, mail, ItemSMTPStream.STATES.mime, mail.mime.doit === 1);
            this.buffers.push(line);
            mail.mime = { line: '', base64: 0, doit: 0 };
            continue linesloop;
          }
        }

        this.buffers.push(line);
        break;
      case ItemSMTPStream.STATES.starttls:
        if (line.startsWith('EHLO ')) {
          mail.state = ItemSMTPStream.STATES.cmd;
          pos = start;
        } else {
          mail.state = ItemSMTPStream.STATES.ignore;
        }
        break;
      }
    }
  }

  bodyDone (item, data, headerInfo) {
    this.push({ client: item.client, ts: item.ts, data, bodyNum: headerInfo.bodyNum, bodyType: headerInfo.bodyType, bodyName: headerInfo.bodyName, itemPos: headerInfo.itemPos, truncated: headerInfo.truncated });
    this.runningStreams--;
    if (this.runningStreams === 0 && this.endCb) {
      this.endCb();
    }
  }

  _finish (callback) {
    // Messages still missing their last chunk
    for (const client of [0, 1]) {
      if (this.bdat[client]) {
        const { ts, mail } = this.bdat[client];
        this.#bdatEnd({ client, ts });
        if (this.buffers.length > 0) {
          this.#addBuffer({ client, ts }, mail, mail.state, false);
        }
      }
    }

    if (this.runningStreams > 0) {
      this.endCb = callback;
    } else {
      setImmediate(callback);
    }
  }
}
/// /////////////////////////////////////////////////////////////////////////////
class ItemHTTPStream extends ItemTransform {
  static STATES = {
    start: 1,
    req: 2,
    req_body: 3,
    req_body_chunk: 4,

    res: 5,
    res_body: 6,
    res_body_chunk: 7,

    pass: 8
  };

  options;
  states;
  method;
  code;
  buffers = [];
  contentLength = [];
  transferEncoding = [];
  contentType = ['', ''];
  contentEncoding = [];
  filename = [];
  startPos = [0, 0];
  bodyNum = 0;
  runningStreams = 0;
  bodies = new BodyQueue(this);
  itemPos = 0;

  constructor (options) {
    super({ maxPeekItems: 3 });
    mkname(this, 'ItemHTTPStream');
    this.options = options;
    this.states = [ItemHTTPStream.STATES.start, ItemHTTPStream.STATES.start];
  }

  _shouldProcess (item) {
    return (item.data.length >= 4 && item.data.slice(0, 4).toString() === 'HTTP');
  }

  // Captured traffic is untrusted, a bad length is treated as no body
  static parseContentLength (str) {
    const len = /^\s*\d+\s*$/.test(str) ? parseInt(str, 10) : 0;
    return Number.isSafeInteger(len) ? len : 0;
  }

  // The file name in a Content-Disposition header, filename*=charset'language'percent-encoded is
  // preferred over filename=, RFC 6266. Without any directory, like a browser saves it.
  static parseFilename (str) {
    let filename, extended;
    for (const [, param, value] of str.matchAll(/;\s*([^=;\s]+)\s*=\s*("(?:\\.|[^"\\])*"|[^;]*)/g)) {
      const key = param.toLowerCase();
      const plain = value.trim().replace(/^"|"$/g, '');
      if (key === 'filename') {
        filename ??= plain.replace(/\\"/g, '"');
      } else if (key === 'filename*') {
        const parts = plain.match(/^([^']*)'[^']*'(.*)$/);
        if (!parts) { continue; }
        const bytes = Buffer.from(parts[2]).toString('latin1').replace(/%([0-9a-f]{2})/gi, (_, hex) => String.fromCharCode(parseInt(hex, 16)));
        extended ??= Buffer.from(bytes, 'latin1').toString(parts[1].toLowerCase() === 'iso-8859-1' ? 'latin1' : 'utf8');
      }
    }
    return (extended || filename)?.split(/[/\\]/).pop().replace(/[\x00-\x1f\x7f]/g, '').substring(0, 1024).toWellFormed();
  }

  // The headers that matter for the body, the same for requests and responses
  processHeader (item, line) {
    const upper = line.toUpperCase();
    if (upper.startsWith('CONTENT-LENGTH')) {
      this.contentLength[item.client] = ItemHTTPStream.parseContentLength(upper.substring(15));
    } else if (upper.startsWith('CONTENT-TYPE')) {
      this.contentType[item.client] = upper.substring(14);
    } else if (upper.startsWith('CONTENT-ENCODING:')) {
      this.contentEncoding[item.client] = line.substring(17).trim().toLowerCase();
    } else if (upper.startsWith('CONTENT-DISPOSITION:')) {
      this.filename[item.client] = ItemHTTPStream.parseFilename(line.substring(20));
    } else if (upper.startsWith('TRANSFER-ENCODING')) {
      this.transferEncoding[item.client] = upper.substring(19);
    }
  }

  add (item, endPos) {
    this.itemPos++;
    const buf = {
      client: item.client,
      ts: item.ts,
      data: item.data.slice(this.startPos[item.client], endPos),
      itemPos: this.itemPos
    };

    this.startPos[item.client] = endPos;
    this.push(buf);
  }

  processText (item, pos) {
    let endPos = pos;
    while (endPos <= item.data.length && item.data[endPos] !== 0x0a) {
      endPos++;
    }
    let line, upper;
    if (endPos > pos && item.data[endPos - 1] === 0x0d) {
      line = item.data.slice(pos, endPos - 1).toString();
    } else {
      line = item.data.slice(pos, endPos).toString();
    }

    switch (this.states[item.client]) {
    case ItemHTTPStream.STATES.start:
      upper = line;
      this.contentLength[item.client] = 0;
      this.transferEncoding[item.client] = '';
      this.contentEncoding[item.client] = undefined;
      this.filename[item.client] = undefined;
      if (upper.startsWith('CONNECT')) {
        this.states[item.client] = ItemHTTPStream.STATES.req;
        this.method = 'CONNECT';
      } else if (upper.startsWith('HTTP')) {
        this.states[item.client] = ItemHTTPStream.STATES.res;
        const parts = upper.split(/ +/);
        this.code = +parts[1];
      } else if (upper.length > 0) {
        this.states[item.client] = ItemHTTPStream.STATES.req;
        this.method = upper.split(' ')[0];
        const parts = upper.split(/ +/);
        this.url = parts[1];
      }
      break;

    case ItemHTTPStream.STATES.req:
      if (line.length === 0) {
        if (this.method.match(/^(GET|HEAD|DELETE|TRACE)$/)) {
          this.states[item.client] = ItemHTTPStream.STATES.start;
        } else if (this.method.match(/^(CONNECT)$/)) {
          this.states[item.client] = ItemHTTPStream.STATES.pass;
        } else if (this.transferEncoding[item.client] === 'CHUNKED') {
          this.states[item.client] = ItemHTTPStream.STATES.req_body_chunk;
        } else {
          this.states[item.client] = ItemHTTPStream.STATES.req_body;
        }
        this.add(item, endPos + 1);
        break;
      }
      this.processHeader(item, line);
      break;

    case ItemHTTPStream.STATES.req_body_chunk:
      if (line.length === 0) { break; }
      this.contentLength[item.client] = Number.parseInt(line, 16);
      // A negative size would move the read position backwards
      if (!Number.isSafeInteger(this.contentLength[item.client]) || this.contentLength[item.client] < 0) { throw new Error('Missing Chunk Length'); }
      if (this.contentLength[item.client] === 0) {
        this.msgEnd(item);
      } else {
        this.states[item.client] = ItemHTTPStream.STATES.req_body;
      }
      break;

    case ItemHTTPStream.STATES.res:
      if (line.length === 0) {
        if (Math.floor(this.code / 100) === 1 || this.code === 204 || this.code === 304) {
          this.states[item.client] = ItemHTTPStream.STATES.start;
        } else if (this.method === undefined) {
          if (this.contentLength[item.client] > 0) {
            this.states[item.client] = ItemHTTPStream.STATES.res_body;
          }
        } else if (this.method.match(/^(CONNECT)$/)) {
          this.states[item.client] = ItemHTTPStream.STATES.pass;
        } else if (this.transferEncoding[item.client] === 'CHUNKED') {
          this.states[item.client] = ItemHTTPStream.STATES.res_body_chunk;
        } else {
          this.states[item.client] = ItemHTTPStream.STATES.res_body;
        }
        this.add(item, endPos + 1);
        break;
      }
      this.processHeader(item, line);
      break;

    case ItemHTTPStream.STATES.res_body_chunk:
      if (line.length === 0) { break; }

      this.contentLength[item.client] = Number.parseInt(line, 16);
      // A negative size would move the read position backwards
      if (!Number.isSafeInteger(this.contentLength[item.client]) || this.contentLength[item.client] < 0) { throw new Error('Missing Chunk Length'); }
      if (this.contentLength[item.client] === 0) {
        this.msgEnd(item);
      } else {
        this.states[item.client] = ItemHTTPStream.STATES.res_body;
      }
      break;
    } /* switch */

    return endPos + 1;
  }

  msgEnd (item) {
    this.states[item.client] = ItemHTTPStream.STATES.start;
    if (this.bufferStream) {
      this.bufferStream.end();
      delete this.bufferStream;
    }
  }

  processBody (item, pos) {
    if (this.contentLength[item.client]) {
      const avail = item.data.length - pos;
      const used = Math.min(avail, this.contentLength[item.client]);

      if (!this.bufferStream) {
        this.runningStreams++;

        const info = {
          bodyNum: ++this.bodyNum,
          bodyName: this.filename[item.client] || this.url?.split(/[/?=]/).pop(),
          bodyType: 'file',
          contentEncoding: this.contentEncoding[item.client],
          itemPos: ++this.itemPos
        };

        if (!info.bodyName || info.bodyName.length === 0) {
          info.bodyName = info.bodyType + info.bodyNum;
        }

        if (this.contentType[item.client].match(/^image/i)) {
          info.bodyType = 'image';
        } else if (this.contentType[item.client].match(/^text/i)) {
          info.bodyType = 'text';
        }

        const order = this.options['ITEM-HTTP'] ? this.options['ITEM-HTTP'].order || [] : [];
        item.bodyNum = info.bodyNum;
        item.bodyName = info.bodyName;
        this.bufferStream = this.bodies.add(item, info, order);
      }

      this.bufferStream.write(item.data.slice(pos, pos + used));

      pos += used;
      this.contentLength[item.client] -= used;
    }
    if (this.contentLength[item.client] === 0) {
      if (this.transferEncoding[item.client] === 'CHUNKED') {
        this.states[item.client] = ItemHTTPStream.STATES.res_body_chunk;
      } else {
        this.msgEnd(item);
      }
    }
    return pos;
  }

  _process (item, callback) {
    this.startPos[item.client] = 0;
    let pos = 0;
    while (pos < item.data.length) {
      const state = this.states[item.client];
      const prevPos = pos;
      if (state === ItemHTTPStream.STATES.pass) {
        this.push({ client: item.client, ts: item.ts, data: item.data.slice(0, item.data.length), itemPos: ++this.itemPos });
        break;
      } else if (state === ItemHTTPStream.STATES.req_body || state === ItemHTTPStream.STATES.res_body) {
        pos = this.processBody(item, pos);
      } else {
        pos = this.processText(item, pos);
      }
      // Never spin when nothing was consumed and the state didn't change
      if (pos <= prevPos && this.states[item.client] === state) { break; }
    }

    callback();
  }

  bodyDone (item, data, headerInfo) {
    this.push({ client: item.client, ts: item.ts, data, bodyNum: headerInfo.bodyNum, bodyType: headerInfo.bodyType, bodyName: headerInfo.bodyName, itemPos: headerInfo.itemPos, truncated: headerInfo.truncated });
    this.runningStreams--;
    if (this.runningStreams === 0 && this.endCb) {
      this.endCb();
    }
  }

  _finish (callback) {
    if (this.runningStreams > 0) {
      // Since we might not get all the packets, end any current buffer stream
      if (this.bufferStream) {
        this.bufferStream.end();
        delete this.bufferStream;
      }
      this.endCb = callback;
    } else {
      setImmediate(callback);
    }
  }
}

/// /////////////////////////////////////////////////////////////////////////////
class ItemHexFormatterStream extends Transform {
  constructor (options) {
    super({ objectMode: true });
    mkname(this, 'ItemHexFormatterStream');
    this.showOffsets = options['ITEM-HEX'] ? options['ITEM-HEX'].showOffsets || false : false;
    this.options = options;
  }

  _transform (item, encoding, callback) {
    if (item.html !== undefined) {
      return callback(null, item);
    }

    let i, ilen;

    const input = renderData(this.options, item);

    // find-in-packets: per-byte hit mask + per-match start byte (for anchoring)
    let hit = null;
    let starts = null;
    if (this.options.find) {
      const ranges = findMatchRanges(input, this.options);
      if (ranges.length) {
        hit = new Uint8Array(input.length);
        starts = new Uint8Array(input.length);
        for (const [s, e] of ranges) {
          if (s < input.length) { starts[s] = 1; }
          for (let b = s; b < e && b < input.length; b++) { hit[b] = 1; }
        }
      }
    }

    let out = '<pre>';
    for (let pos = 0, poslen = input.length; pos < poslen; pos += 16) {
      const line = input.slice(pos, Math.min(pos + 16, input.length));
      if (this.showOffsets) {
        const paddedPos = pos.toString().padStart(8, '0');
        out += '<span class="sessionln">' + paddedPos + ':</span> ';
      }

      for (i = 0; i < 16; i++) {
        if (i % 2 === 0 && i > 0) {
          out += ' ';
        }
        if (i < line.length) {
          const b = pos + i;
          const paddedLine = line[i].toString(16).padStart(2, '0');
          if (hit && hit[b]) {
            out += '<span class="find-hit' + (starts[b] ? ' find-hit-start' : '') + '">' + paddedLine + '</span>';
          } else {
            out += paddedLine;
          }
        } else {
          out += '  ';
        }
      }

      out += ' ';

      for (i = 0, ilen = line.length; i < ilen; i++) {
        const ch = (line[i] <= 32 || line[i] > 128) ? '.' : ArkimeUtil.safeStr(line.toString('ascii', i, i + 1));
        if (hit && hit[pos + i]) {
          out += '<span class="find-hit">' + ch + '</span>';
        } else {
          out += ch;
        }
      }
      out += '\n';
    }
    item.html = out + '</pre>';
    callback(null, item);
  }
}
/// /////////////////////////////////////////////////////////////////////////////
function createItemSorterStream (options) {
  const stream = through.obj(function (item, encoding, callback) {
    if (item.itemPos === undefined) {
      item.itemPos = this.items.length;
    }
    this.items.push(item);
    callback();
  }, function (callback) {
    this.items.sort(function (a, b) {
      if (a.ts === b.ts) {
        return a.itemPos - b.itemPos;
      }
      return a.ts - b.ts;
    });

    for (let i = 0; i < this.items.length; i++) {
      this.push(this.items[i]);
    }

    callback();
  });
  stream.items = [];
  return stream;
}
/// /////////////////////////////////////////////////////////////////////////////
// find-in-packets: match on the raw item bytes so a hit highlights in every render
// mode. find = { search, searchType, regex }.

// Merge sorted [start,end) ranges, collapsing overlaps/adjacency.
function mergeRanges (ranges) {
  if (ranges.length < 2) { return ranges; }
  ranges.sort((a, b) => a[0] - b[0]);
  const out = [ranges[0]];
  for (let i = 1; i < ranges.length; i++) {
    const last = out[out.length - 1];
    if (ranges[i][0] <= last[1]) {
      last[1] = Math.max(last[1], ranges[i][1]);
    } else {
      out.push(ranges[i]);
    }
  }
  return out;
}

function findMatchRanges (buf, options) {
  const spec = options?.find;
  if (!spec || !spec.search) { return []; }
  options[findLeft] ??= MAX_FIND_BYTES;
  const ranges = [];
  // false once the decode has highlighted as much as it can
  const add = (start, end) => {
    end = Math.min(end, start + options[findLeft]);
    if (end > start) { ranges.push([start, end]); }
    options[findLeft] -= end - start;
    return options[findLeft] > 0;
  };
  if (options[findLeft] <= 0) { return ranges; }
  try {
    switch (spec.searchType) {
    case 'asciicase':
    case 'ascii': {
      const ci = spec.searchType === 'ascii';
      const hay = ci ? buf.toString('latin1').toLowerCase() : buf.toString('latin1');
      const needle = ci ? spec.search.toLowerCase() : spec.search;
      if (!needle) { break; }
      let i = 0;
      while ((i = hay.indexOf(needle, i)) !== -1) {
        if (!add(i, i + needle.length)) { break; }
        i += needle.length;
      }
      break;
    }
    case 'hex': {
      const hay = buf.toString('hex');
      const needle = spec.search.toLowerCase().replace(/[^0-9a-f]/g, '');
      if (!needle) { break; }
      let i = 0;
      while ((i = hay.indexOf(needle, i)) !== -1) {
        if (i % 2 === 0 && !add(i / 2, Math.ceil((i + needle.length) / 2))) { break; } // byte-aligned only
        i += 1;
      }
      break;
    }
    case 'regex':
    case 'hexregex': {
      if (!spec.regex) { break; }
      const hex = spec.searchType === 'hexregex';
      const hay = hex ? buf.toString('hex') : buf.toString('latin1');
      spec.regex.lastIndex = 0;
      let m;
      while ((m = spec.regex.exec(hay)) !== null) {
        if (m[0].length === 0) { spec.regex.lastIndex++; continue; }
        const more = hex
          ? add(Math.floor(m.index / 2), Math.ceil((m.index + m[0].length) / 2))
          : add(m.index, m.index + m[0].length);
        if (!more) { break; }
      }
      break;
    }
    }
  } catch (e) { /* bad search -> no highlights */ }
  return mergeRanges(ranges);
}

// The item's escaped text with find matches wrapped in find-hit spans (ascii/utf8/natural).
function findWrapDecoded (item, options, encoding, naturalBr) {
  const buf = renderData(options, item);
  const ranges = findMatchRanges(buf, options);
  const esc = (a, b) => {
    const s = ArkimeUtil.safeStr(buf.toString(encoding, a, b));
    return naturalBr ? s.replace(/\r?\n/g, '<br>') : s;
  };
  if (!ranges.length) { return esc(0, buf.length); }
  let out = '';
  let pos = 0;
  for (const [s, e] of ranges) {
    if (s > pos) { out += esc(pos, s); }
    out += '<span class="find-hit find-hit-start">' + esc(s, e) + '</span>';
    pos = e;
  }
  out += esc(pos, buf.length);
  return out;
}

/// /////////////////////////////////////////////////////////////////////////////

module.exports = exports = {};

exports.register = function (regName, ClassOrCreate, settings) {
  internals.registry[regName] = ClassOrCreate;
  if (settings) {
    internals.settings[regName] = settings;
  }
};
exports.settings = function () {
  return internals.settings;
};
exports.isRegistered = function (regName) {
  return Object.hasOwn(internals.registry, regName);
};

// Returns sanitized options for a user selectable decoder, or undefined if not allowed
exports.userOptions = function (regName, value) {
  if (!Object.hasOwn(internals.settings, regName)) { return undefined; }
  if (typeof value !== 'object' || value === null || Array.isArray(value)) { return undefined; }

  const options = {};
  for (const field of internals.settings[regName].fields ?? []) {
    const v = value[field.key];
    if (typeof v === 'string' || typeof v === 'number') {
      options[field.key] = String(v);
    }
  }
  return options;
};

exports.register('BODY-UNXORBRUTEGZ', createUnxorBruteGzip, { name: 'UnXOR Brute GZip Header' });
exports.register('BODY-UNXOR', createKeyUnxorStream,
  {
    name: 'UnXOR',
    title: 'Only set keyLength or key',
    fields: [{ key: 'skip', name: 'Skip Bytes', type: 'text' },
      { key: 'keyLength', name: 'Key is in data length', type: 'text' },
      { key: 'key', name: 'Fixed key in hex', type: 'text' }
    ]
  });

exports.register('BODY-UNCOMPRESS', createUncompressStream);
exports.register('BODY-UNBASE64', createUnbase64Stream, { name: 'Unbase64' });

exports.register('ITEM-HTTP', ItemHTTPStream);
exports.register('ITEM-SMTP', ItemSMTPStream);
exports.register('ITEM-SORTER', createItemSorterStream);
exports.register('ITEM-PRINTER', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  const data = item.html || item.data.toString();
  console.log(item.ts, item.client, item.itemPos, item.bodyNum, item.bodyType, item.bodyName, data.length, data);
  console.log();
  callback(null, item);
}));
exports.register('ITEM-HEX', ItemHexFormatterStream);
exports.register('ITEM-UTF8', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if (item.html === undefined) {
    item.html = '<pre>' + findWrapDecoded(item, this.options, 'utf8', false) + '</pre>';
  }
  callback(null, item);
}));
exports.register('ITEM-ASCII', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if (item.html === undefined) {
    item.html = '<pre>' + findWrapDecoded(item, this.options, 'latin1', false) + '</pre>';
  }
  callback(null, item);
}));
exports.register('ITEM-NATURAL', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if (item.html === undefined) {
    item.html = findWrapDecoded(item, this.options, 'utf8', true);
  }
  callback(null, item);
}));
exports.register('ITEM-BYTES', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  item.bytes = item.data.length;
  callback(null, item);
}));
exports.register('ITEM-HASH', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if (item.data !== undefined) {
    const md5 = cryptoLib.createHash('md5').update(item.data).digest('hex');
    const sha256 = cryptoLib.createHash('sha256').update(item.data).digest('hex');
    if (this.options['ITEM-HASH'].hash === md5 || this.options['ITEM-HASH'].hash === sha256) { return callback(null, item); }
  }
  return callback();
}));
exports.register('ITEM-RAWBODY', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if ((item.bodyNum !== undefined) && (item.bodyNum === this.options['ITEM-RAWBODY'].bodyNumber)) {
    return callback(null, item);
  }
  return callback();
}));
exports.register('ITEM-LINKBODY', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if (item.bodyType === undefined || item.bodyType === 'text') {
    return callback(null, item);
  }

  const url = `api/session/${encodeURIComponent(this.options.nodeName)}/${encodeURIComponent(this.options.id)}/body/${encodeURIComponent(item.bodyType)}/${encodeURIComponent(item.bodyNum)}/${encodeURIComponent(item.bodyName)}.pellet`;

  if (item.bodyType === 'image') {
    item.html = '<img src="' + url + '">';
  } else {
    item.html = "<a target='_blank' class='imagetag file' href=\"" + url + '">' + ArkimeUtil.safeStr(item.bodyName) + '</a>';
  }
  callback(null, item);
}));
exports.register('ITEM-CB', through.ctor({ objectMode: true }, function (item, encoding, callback) {
  if (this.items === undefined) {
    this.items = [];
  }
  this.items.push(item);
  callback();
}, function (callback) {
  this.options['ITEM-CB'].cb(null, this.items);
  callback();
}));

exports.Pcap2ItemStream = Pcap2ItemStream;
exports.createPipeline = function (options, order, stream, context) {
  const pipes = [stream];

  function link (p) {
    pipes[p].pipe(pipes[p + 1]).on('error', function (err) {
      console.trace('ERROR', order[p], err);
    });
  }

  for (let i = 0; i < order.length; i++) {
    const ClassOrCreate = internals.registry[order[i]];
    if (!ClassOrCreate) {
      console.trace("ERROR - Couldn't find", order[i], 'in decode registry');
      return;
    }

    // If through2 or a real class
    if (ClassOrCreate.super_ || Object.getOwnPropertyDescriptor(ClassOrCreate, 'prototype')?.writable === false) {
      pipes.push(new ClassOrCreate(options, context));
    } else {
      pipes.push(ClassOrCreate(options, context));
    }

    // We are really i+1 in pipes when we push above
    link(i);
  }
  return pipes;
};

// Run directly, testing code
if (require.main === module) {
  const options = {
    nodeName: 'nodeName',
    id: 'id',
    order: [],
    'ITEM-HTTP': {
      order: []
    },
    'ITEM-SMTP': {
      order: []
    }
  };

  let base = 'ITEM-NATURAL';
  let filename;
  const ending = ['ITEM-PRINTER'];
  for (let aa = 2; aa < process.argv.length; aa++) {
    if (process.argv[aa] === '--hex') {
      base = 'ITEM-HEX';
    } else if (process.argv[aa] === '--ascii') {
      base = 'ITEM-ASCII';
    } else if (process.argv[aa] === '--natural') {
      base = 'ITEM-NATURAL';
    } else if (process.argv[aa] === '--utf8') {
      base = 'ITEM-UTF8';
    } else if (process.argv[aa] === '--debug') {
      internals.debug++;
    } else if (process.argv[aa] === '--line') {
      options['ITEM-HEX'] = { showOffsets: true };
    } else if (process.argv[aa] === '--uncompress') {
      options['ITEM-HTTP'].order.push('BODY-UNCOMPRESS');
      options['ITEM-SMTP'].order.push('BODY-UNCOMPRESS');
    } else if (process.argv[aa] === '--unbase64') {
      options['ITEM-SMTP'].order.push('BODY-UNBASE64');
    } else if (process.argv[aa] === '--unxorbrutegz') {
      options['ITEM-HTTP'].order.push('BODY-UNXORBRUTEGZ');
      options['BODY-UNXORBRUTEGZ'] = {};
    } else if (process.argv[aa] === '--unxor') {
      options['ITEM-HTTP'].order.push('BODY-UNXOR');
      options['BODY-UNXOR'] = { skip: +process.argv[aa + 1], keyLength: process.argv[aa + 2] };
      aa += 2;
    } else if (process.argv[aa] === '--links') {
      base = 'ITEM-LINKBODY';
    } else if (process.argv[aa] === '--bodynum') {
      aa++;
      options['ITEM-RAWBODY'] = { bodyNumber: +process.argv[aa] };
      base = 'ITEM-RAWBODY';
    } else {
      filename = process.argv[aa];
    }
  }

  options.order.push('ITEM-HTTP');
  options.order.push('ITEM-SMTP');
  options.order.push('ITEM-BYTES');
  options.order.push('ITEM-SORTER');

  options.order = options.order.concat(base, ending);
  console.log(options);

  if (!filename) {
    console.log('ERROR, must provide a file');
  } else if (filename.match(/\.pcap$/)) {
    const Pcap = require('./pcap.js');
    const fs = require('fs');
    const pcap = new Pcap(filename);
    pcap.open({ name: filename });
    const stat = fs.statSync(filename);
    let pos = 24;
    const packets = [];

    async.whilst(
      function (cb) { return cb(null, pos < stat.size); },
      async function (callback) {
        const packet = await pcap.readPacket(pos);
        const obj = {};
        pcap.decode(packet, obj);
        packets.push(obj);
        pos += packet.length;
        callback();
      },
      async function (err, n) {
        const { results } = await Pcap.reassemble_tcp(packets, packets.length, packets[0].ip.addr1 + ':' + packets[0].tcp.sport);
        exports.createPipeline(options, options.order, new Pcap2ItemStream(options, results));
      }
    );

    console.log('process', filename);
  } else {
    const data = require('./' + filename);
    exports.createPipeline(options, options.order, new Pcap2ItemStream(options, data));
  }
}
