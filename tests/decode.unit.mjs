/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for viewer/decode.js body decoding. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import zlib from 'node:zlib';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const decode = cjsRequire('../viewer/decode.js');

const MB = 1024 * 1024;

// One http request, then the responses with the given bodies, each gzipped unless plain
function httpItems (bodies, { plain = false, cutLast = 0 } = {}) {
  const responses = bodies.map((body, i) => {
    let data = plain ? body : zlib.gzipSync(body, { level: 9 });
    const len = data.length;
    if (i === bodies.length - 1 && cutLast) {
      data = data.subarray(0, data.length - cutLast);
    }
    const encoding = plain ? '' : 'Content-Encoding: gzip\r\n';
    return Buffer.concat([Buffer.from(`HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n${encoding}Content-Length: ${len}\r\n\r\n`), data]);
  });
  // Pcap2ItemStream makes the even items the client's
  return [
    { data: Buffer.from('GET /z HTTP/1.1\r\nHost: example.com\r\n\r\n'), ts: 1 },
    { data: Buffer.concat(responses), ts: 2 }
  ];
}

// Decode the way the session packets page does, resolves with the bodies and whether the
// decode called back at all
function run (items, { hex = false, gzipTwice = false, unbase64 = false } = {}) {
  return new Promise((resolve) => {
    const order = ['BODY-UNCOMPRESS'];
    if (gzipTwice) { order.push('BODY-UNCOMPRESS'); }
    const options = {
      order: ['ITEM-HTTP', 'ITEM-SMTP', 'ITEM-BYTES', 'ITEM-SORTER', 'ITEM-CB'],
      'ITEM-HTTP': { order },
      'ITEM-SMTP': { order: unbase64 ? ['BODY-UNBASE64'] : [] },
      'ITEM-CB': { cb: (err, out) => { clearTimeout(timer); resolve({ called: true, items: out, bodies: out.filter(i => i.bodyNum !== undefined) }); } }
    };
    // The hex page has ITEM-HEX in the order, after ITEM-CB it gets no items so the test doesn't
    // spend time formatting
    if (hex) { options.order.push('ITEM-HEX'); }
    const timer = setTimeout(() => resolve({ called: false }), 10000);
    decode.createPipeline(options, options.order, new decode.Pcap2ItemStream(options, items));
  });
}

const total = (bodies) => bodies.reduce((sum, b) => sum + b.data.length, 0);

describe('decode uncompressed body limits', () => {
  test('a small gzip body is uncompressed whole', async () => {
    const body = Buffer.from('hello world '.repeat(1000));
    const { called, bodies } = await run(httpItems([body]));
    assert.ok(called);
    assert.equal(bodies.length, 1);
    assert.deepEqual(bodies[0].data, body);
    assert.ok(!bodies[0].truncated);
  });

  test('many bodies only have a few decoders at once and all come out in order', async (t) => {
    const createGunzip = zlib.createGunzip;
    let now = 0;
    let most = 0;
    t.mock.method(cjsRequire('zlib'), 'createGunzip', () => {
      most = Math.max(most, ++now);
      const gunzip = createGunzip();
      gunzip.on('close', () => { now--; });
      return gunzip;
    });
    const wanted = Array.from({ length: 500 }, (_, i) => Buffer.from(`body ${i}`));
    const { called, bodies } = await run(httpItems(wanted, { cutLast: 1 }));
    assert.ok(called);
    assert.deepEqual(bodies.map(b => b.data.toString()), wanted.map(String));
    assert.ok(most > 1 && most <= 20, `${most} at once`);
  });

  test('gzip bodies stop at 64MB in all, each still ends', async () => {
    const { called, bodies } = await run(httpItems(Array(4).fill(Buffer.alloc(30 * MB))));
    assert.ok(called, 'the decode called back');
    assert.equal(bodies.length, 4, 'every body ended');
    assert.ok(total(bodies) <= 64 * MB, `kept ${total(bodies)}`);
    assert.ok(bodies.some(b => b.truncated));
  });

  test('hex pages stop at 8MB in all', async () => {
    const { called, bodies } = await run(httpItems(Array(2).fill(Buffer.alloc(30 * MB))), { hex: true });
    assert.ok(called);
    assert.equal(bodies.length, 2);
    assert.ok(total(bodies) <= 8 * MB, `kept ${total(bodies)}`);
    assert.ok(bodies.some(b => b.truncated));
  });

  test('a gzip inside a gzip is limited too', async () => {
    const inner = zlib.gzipSync(Buffer.alloc(100 * MB), { level: 9 });
    const { called, bodies } = await run(httpItems([inner]), { gzipTwice: true });
    assert.ok(called);
    assert.equal(bodies.length, 1);
    assert.ok(total(bodies) <= 32 * MB, `kept ${total(bodies)}`);
    assert.ok(bodies[0].truncated);
  });

  test('plain bodies are not counted against the uncompressed limit', async () => {
    const body = Buffer.alloc(20 * MB, 0x41);
    const { called, bodies } = await run(httpItems([body], { plain: true }), { hex: true });
    assert.ok(called);
    assert.equal(bodies[0].data.length, 20 * MB);
    assert.ok(!bodies[0].truncated);
  });

  test('a gzip body cut short still ends with what was uncompressed', async () => {
    const body = Buffer.from('hello world '.repeat(100000));
    const { called, bodies } = await run(httpItems([body], { cutLast: 200 }));
    assert.ok(called, 'the decode called back, before it waited forever');
    assert.equal(bodies.length, 1);
    assert.ok(bodies[0].data.length > 0 && bodies[0].data.length < body.length);
    assert.deepEqual(bodies[0].data, body.subarray(0, bodies[0].data.length));
  });
});

describe('decode http content encodings and names', () => {
  const body = Buffer.from('<html>' + 'hello world '.repeat(1000) + '</html>');
  const response = (headers, data) => [
    { data: Buffer.from('GET /dir/dl?id=1 HTTP/1.1\r\nHost: example.com\r\n\r\n'), ts: 1 },
    { data: Buffer.concat([Buffer.from(`HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n${headers}`), data]), ts: 2 }
  ];
  const whole = (encoding, data) => response(`Content-Encoding: ${encoding}\r\nContent-Length: ${data.length}\r\n\r\n`, data);

  const encodings = {
    'deflate with a zlib header': ['deflate', zlib.deflateSync(body)],
    'raw deflate': ['Deflate', zlib.deflateRawSync(body)],
    zstd: ['zstd', zlib.zstdCompressSync(body)],
    'gzip called deflate': ['deflate', zlib.gzipSync(body)]
  };

  for (const [title, [encoding, data]] of Object.entries(encodings)) {
    test(`${title} is uncompressed`, async () => {
      const { called, bodies } = await run(whole(encoding, data));
      assert.ok(called);
      assert.equal(bodies.length, 1);
      assert.deepEqual(bodies[0].data, body);
    });

    test(`${title} is only uncompressed once`, async () => {
      const { bodies } = await run(whole(encoding, data), { gzipTwice: true });
      assert.deepEqual(bodies[0].data, body);
    });

    test(`${title} cut short still ends`, async () => {
      const { called, bodies } = await run(response(`Content-Encoding: ${encoding}\r\nContent-Length: ${data.length}\r\n\r\n`, data.subarray(0, data.length - 5)));
      assert.ok(called);
      assert.equal(bodies.length, 1);
      assert.deepEqual(bodies[0].data, body.subarray(0, bodies[0].data.length));
    });
  }

  test('a chunked deflate body is uncompressed', async () => {
    const data = zlib.deflateSync(body);
    const chunks = [data.subarray(0, 1), data.subarray(1, 20), data.subarray(20)].map(c => Buffer.concat([Buffer.from(c.length.toString(16) + '\r\n'), c, Buffer.from('\r\n')]));
    const { bodies } = await run(response('Content-Encoding: deflate\r\nTransfer-Encoding: chunked\r\n\r\n', Buffer.concat([...chunks, Buffer.from('0\r\n\r\n')])));
    assert.equal(bodies.length, 1);
    assert.deepEqual(bodies[0].data, body);
  });

  test('a body that is not what its encoding says is left alone', async () => {
    for (const encoding of ['deflate', 'zstd', 'gzip', 'br']) {
      const { bodies } = await run(whole(encoding, body));
      assert.deepEqual(bodies[0].data, body, encoding);
    }
  });

  test('the encoding of a response is not used for the next one', async () => {
    const data = zlib.deflateRawSync(body);
    const one = whole('deflate', data);
    one[1].data = Buffer.concat([one[1].data, Buffer.from(`HTTP/1.1 200 OK\r\nContent-Length: ${data.length}\r\n\r\n`), data]);
    const { bodies } = await run(one);
    assert.deepEqual(bodies.map(b => b.data), [body, data]);
  });

  test('deflate and zstd bodies stop at 64MB in all', async () => {
    const zeros = Buffer.alloc(30 * MB);
    for (const [encoding, data] of [['deflate', zlib.deflateSync(zeros)], ['zstd', zlib.zstdCompressSync(zeros)]]) {
      const items = whole(encoding, data);
      items[1].data = Buffer.concat(Array(4).fill(items[1].data));
      const { called, bodies } = await run(items);
      assert.ok(called);
      assert.equal(bodies.length, 4);
      assert.ok(total(bodies) <= 64 * MB, `${encoding} ${total(bodies)}`);
    }
  });

  test('a body is named by its Content-Disposition', async () => {
    const names = {
      'attachment; filename="report.csv"': 'report.csv',
      'attachment; filename=report.csv; size=3': 'report.csv',
      'inline; FileName = "a \\"b\\"; c.txt"': 'a "b"; c.txt',
      'attachment; filename="naive.txt"; filename*=UTF-8\'\'na%C3%AFve.txt': 'naïve.txt',
      'attachment; filename*=iso-8859-1\'en\'na%EFve.txt': 'naïve.txt',
      'attachment; filename="../../etc/passwd"': 'passwd',
      'attachment; filename="C:\\dir\\file.exe"': 'file.exe',
      'attachment; filename*=UTF-8\'\'a%0d%0ab.txt': 'ab.txt',
      'attachment; filename=""': '1',
      attachment: '1'
    };
    for (const [value, expected] of Object.entries(names)) {
      const { bodies } = await run(response(`Content-Disposition: ${value}\r\nContent-Length: 3\r\n\r\n`, Buffer.from('abc')));
      assert.equal(bodies[0].bodyName, expected, value);
    }
  });

  test('a hostile Content-Disposition is quick', async () => {
    for (const part of [';', '; ', ';a="', ';a=\\"', ';filename*=\'', '"\\']) {
      const start = Date.now();
      const { called, bodies } = await run(response(`Content-Disposition: ${part.repeat(200000)}\r\nContent-Length: 3\r\n\r\n`, Buffer.from('abc')));
      assert.ok(called && bodies.length === 1, part);
      assert.ok(Date.now() - start < 2000, `${part} took ${Date.now() - start}ms`);
    }
  });
});

describe('decode smtp BDAT', () => {
  const mail = 'From: a@example.com\r\nSubject: s\r\nContent-Type: multipart/mixed;\r\n boundary="B"\r\n\r\n' +
    '--B\r\nContent-Type: text/plain\r\n\r\nBDAT 5\r\n.\r\nstill the text\r\n' +
    '--B\r\nContent-Type: application/x; name="x.bin"\r\nContent-Transfer-Encoding: base64\r\n\r\naGVsbG8g\r\nd29ybGQ=\r\n--B--\r\n';
  const ok = { data: Buffer.from('250 ok\r\n') };
  const hello = 'EHLO c\r\nMAIL FROM:<a>\r\nRCPT TO:<b>\r\n';
  const smtp = (parts) => run(parts.flatMap(p => [{ data: Buffer.from(p, 'latin1'), ts: 1 }, { ...ok, ts: 1 }]), { unbase64: true });
  const text = (items) => items.filter(i => i.client === 0 && i.bodyNum === undefined).map(i => i.data.toString('latin1')).join('');
  const check = ({ called, bodies, items }, title) => {
    assert.ok(called, title);
    assert.deepEqual(bodies.map(b => [b.bodyName, b.data.toString()]), [['x.bin', 'hello world']], title);
    // What isn't the attachment is all still there, with the command of the second chunk where it was sent
    assert.ok(text(items).replace(/^bdat \d+ last\n/m, '').includes('BDAT 5\n.\nstill the text\n'), title);
    // and what follows is commands again
    assert.ok(text(items).endsWith('QUIT\n'), title);
  };

  test('a message in one chunk', async () => {
    check(await smtp([`${hello}BDAT ${mail.length} LAST\r\n${mail}QUIT\r\n`]), 'one');
  });

  test('the text of each chunk is shown with its command', async () => {
    const cut = mail.indexOf('still');
    const { items } = await smtp([`${hello}BDAT ${cut}\r\n${mail.substring(0, cut)}`, `BDAT ${mail.length - cut} LAST\r\n${mail.substring(cut)}`]);
    const all = items.map(i => i.data.toString());
    assert.ok(all[0].includes(`BDAT ${cut}\nFrom: a@example.com\n`));
    assert.ok(all.some(t => t.startsWith(`BDAT ${mail.length - cut} LAST\nstill the text\n`)));
  });

  test('a boundary named like an Object property', async () => {
    const { called } = await smtp([`${hello}DATA\r\n`, 'Subject: s\r\n\r\n--constructor\r\n--toString\r\n\r\n', '--constructor\r\n--constructor--\r\n.\r\n']);
    assert.ok(called);
  });

  test('a message split at every byte, answered in between or not', async () => {
    for (let i = 0; i <= mail.length; i++) {
      const a = `BDAT ${i}\r\n${mail.substring(0, i)}`;
      const b = `bdat ${mail.length - i} last\r\n${mail.substring(i)}`;
      check(await smtp([hello, a, b, 'QUIT\r\n']), `answered ${i}`);
      check(await smtp([hello + a + b + 'QUIT\r\n']), `pipelined ${i}`);
    }
  });

  test('a chunk that comes in pieces', async () => {
    for (let i = 0; i <= mail.length; i += 7) {
      check(await smtp([`${hello}BDAT ${mail.length} LAST\r\n${mail.substring(0, i)}`, mail.substring(i) + 'QUIT\r\n']), `piece ${i}`);
    }
  });

  test('an empty last chunk', async () => {
    check(await smtp([`${hello}BDAT ${mail.length}\r\n${mail}`, 'BDAT 0 LAST\r\n', 'QUIT\r\n']), 'empty');
  });

  test('a message without its last chunk is still shown', async () => {
    const cut = mail.length - 10;
    for (const end of [[], ['RSET\r\n'], ['MAIL FROM:<c>\r\n']]) {
      const { called, items, bodies } = await smtp([`${hello}BDAT ${cut}\r\n${mail.substring(0, cut)}`, ...end]);
      assert.ok(called);
      assert.ok(text(items).includes('Subject: s\n'));
      assert.equal(bodies.length, 1);
      assert.equal(bodies[0].bodyName, 'x.bin');
    }
  });

  test('a dropped message is not part of the next one', async () => {
    const { bodies, items } = await smtp([hello, 'BDAT 4\r\nxxxx', `RSET\r\nMAIL FROM:<a>\r\nBDAT ${mail.length} LAST\r\n${mail}`, 'QUIT\r\n']);
    check({ called: true, bodies, items }, 'reset');
    assert.ok(text(items).includes('xxxx\n'));
  });

  test('a message sent with DATA after one sent with BDAT', async () => {
    const { bodies } = await smtp([`${hello}BDAT ${mail.length} LAST\r\n${mail}`, 'MAIL FROM:<a>\r\nDATA\r\n', `${mail.replace('\r\n.\r\n', '\r\n')}.\r\n`]);
    assert.deepEqual(bodies.map(b => b.data.toString()), ['hello world', 'hello world']);
  });

  test('bad sizes are only a command', async () => {
    for (const size of ['', '-5', 'x', '1e3', '99999999999999999999', '9999999999 LAST']) {
      const { called, items } = await smtp([`${hello}BDAT ${size}\r\nNOOP\r\n`]);
      assert.ok(called, size);
      assert.ok(text(items).includes('NOOP\n'), size);
    }
  });
});

describe('decode html limits', () => {
  // Plain data that isn't http, formatted the way the session packets page does
  function render (format, size, size2 = size, findOptions = undefined) {
    return new Promise((resolve) => {
      const options = {
        order: ['ITEM-BYTES', 'ITEM-SORTER', format, 'ITEM-CB'],
        find: findOptions,
        'ITEM-HEX': { showOffsets: true },
        'ITEM-CB': { cb: (err, out) => resolve(out) }
      };
      const items = [{ data: Buffer.alloc(size, '"'), ts: 1 }, { data: Buffer.alloc(size2, '"'), ts: 2 }];
      decode.createPipeline(options, options.order, new decode.Pcap2ItemStream(options, items));
    });
  }

  for (const format of ['ITEM-HEX', 'ITEM-ASCII', 'ITEM-UTF8', 'ITEM-NATURAL']) {
    test(`${format} shows small items whole`, async () => {
      const out = await render(format, 1000);
      assert.equal(out.length, 2);
      assert.ok(out.every(item => !item.truncated && item.html.length > 1000));
    });

    test(`${format} shows 10000 packets of 1500 bytes whole, but limits all the items together`, async () => {
      const out = await render(format, 10000 * 1500, 20 * MB);
      assert.ok(!out[0].truncated);
      assert.ok(out[0].html.length > 10000 * 1500);
      assert.ok(out[1].truncated);
      assert.ok(out[0].html.length + out[1].html.length < 500 * MB);
    });

    test(`${format} limits how much a find highlights`, async () => {
      const out = await render(format, 2 * MB, 1000, { search: '.', searchType: 'regex', regex: /./g });
      assert.ok(out.every(item => !item.truncated));
      assert.ok(out[0].html.includes('find-hit'));
      assert.ok(!out[1].html.includes('find-hit'));
      assert.ok(out[0].html.length < 120 * MB);
    });
  }
});

describe('decode mail headers', () => {
  const mail = (header) => [
    { data: Buffer.from('EHLO a\r\n'), ts: 1 },
    { data: Buffer.from('250 ok\r\n'), ts: 2 },
    {
      data: Buffer.from('DATA\r\nContent-Type: multipart/mixed; boundary="b"\r\n\r\n--b\r\n' +
        `Content-Type: text/plain; name="a.txt"\r\n${header}\r\n\r\n${Buffer.from('hello').toString('base64')}\r\n--b--\r\n.\r\n`),
      ts: 3
    }
  ];

  for (const header of ['Content-Transfer-Encoding: base64', 'content-transfer-encoding:\r\n BASE64']) {
    test(JSON.stringify(header), async () => {
      const { called, bodies } = await run(mail(header), { unbase64: true });
      assert.ok(called);
      assert.equal(bodies.length, 1);
      assert.equal(bodies[0].data.toString(), 'hello');
    });
  }

  test('a very long one is quick', async () => {
    const start = Date.now();
    const { called } = await run(mail('content-transfer-encoding:'.repeat(200000)), { unbase64: true });
    assert.ok(called);
    assert.ok(Date.now() - start < 3000, `took ${Date.now() - start}ms`);
  });
});
