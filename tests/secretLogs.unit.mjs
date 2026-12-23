/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests that a failed lookup or a bad url doesn't log api keys or passwords.
An axios error has the whole request in it. Run with `npm run test:unit`.
*/
import { test, describe, before, after } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import { spawn } from 'node:child_process';
import fs from 'node:fs';
import http from 'node:http';
import os from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { inspect, format } from 'node:util';

const cjsRequire = createRequire(import.meta.url);
const WISE = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'wiseService');
const ArkimeConfig = cjsRequire('../common/arkimeConfig.js');
const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'secretlogs-unit-'));

before(async () => {
  const file = path.join(tmp, 'config.ini');
  fs.writeFileSync(file, '[default]\n[cont3xt]\n[elasticsearch:bad]\nurl=http://bob:SECRETMARK@h:99999\nindex=x\nqueryField=x\nitypes=ip\n[clickhouse:bad]\nurl=http://bob:SECRETMARK@h:99999\nitypes=ip\nstatement=x\n');
  await ArkimeConfig.initialize({ defaultConfigFile: file, defaultSections: ['cont3xt', 'default'] });
});

after(() => {
  fs.rmSync(tmp, { recursive: true, force: true });
  setImmediate(() => process.exit()); // the sources have timers
});

// What console.log prints while fn runs, fn can wait for something to be printed
async function logged (fn) {
  const { log } = console;
  let out = '';
  console.log = (...args) => { out += `${format(...args)}\n`; };
  const printed = async (re) => {
    const from = performance.now();
    while (!re.test(out)) {
      assert.ok(performance.now() - from < 30000, `no ${re} in\n${out}`);
      await new Promise(resolve => setImmediate(resolve));
    }
  };
  try { await fn(printed); } finally { console.log = log; }
  return out;
}

describe('WISE sources', { timeout: 60000 }, () => {
  const axios = createRequire(path.join(WISE, 'wiseService.js'))('axios');
  const { adapter } = axios.defaults;
  let answer; // the status the next requests get

  before(() => {
    axios.defaults.adapter = async (config) => {
      const response = { status: answer, statusText: '', headers: {}, config, data: '' };
      if (answer >= 300) { throw new axios.AxiosError(`Request failed with status code ${answer}`, 'ERR_BAD_REQUEST', config, {}, response); }
      return response;
    };
  });
  after(() => { axios.defaults.adapter = adapter; });

  // The source a source.<name>.js makes with these settings
  function load (type, settings) {
    let source;
    const real = {
      app: { get () {} },
      debug: 0,
      getConfig: (section, key, d) => settings[key] ?? d,
      addSource: (section, s) => { source = s; }
    };
    const api = new Proxy(real, { get: (o, key) => key in o ? o[key] : () => 0 });
    return cjsRequire(path.join(WISE, `source.${type}.js`)).initSource(api) ?? source;
  }

  test('an axios error does have the key, so these would fail if it was logged', async () => {
    answer = 403;
    await assert.rejects(axios({ url: 'http://h/', params: { apikey: 'SECRETMARK' } }), (err) => /SECRETMARK/.test(inspect(err)));
  });

  for (const code of [204, 403]) {
    test(`virustotal answering ${code}`, async () => {
      const source = load('virustotal', { key: 'SECRETMARK' });
      answer = code;
      const answered = new Promise(resolve => { source.processing.set('abc', resolve); });
      source.waiting.push('abc');
      const out = await logged(async (printed) => {
        source.performQuery();
        await answered;
        await printed(new RegExp(code));
      });
      assert.match(out, new RegExp(code));
      assert.doesNotMatch(out, /SECRETMARK/);
    });
  }

  test('threatstream failing to load its types and to look up', async () => {
    answer = 403;
    const out = await logged(async (printed) => {
      const source = load('threatstream', { user: 'bob', key: 'SECRETMARK', mode: 'api' });
      await printed(/failed to load types/);
      source.types.ip = 'c2_ip';
      await new Promise(resolve => source.getIp('10.0.0.1', resolve));
    });
    assert.match(out, /failed to load types Request failed with status code 403/);
    assert.match(out, /problem fetching https:\/\/api.threatstream.com\/\S+ ip Request failed with status code 403/);
    assert.doesNotMatch(out, /SECRETMARK/);
  });
});

describe('wiseService', () => {
  let server, wise, port;
  let out = '';
  const until = async (re) => {
    const start = Date.now();
    while (!re.test(out)) {
      assert.ok(Date.now() - start < 60000 && wise.exitCode === null, `no ${re} in\n${out}`);
      await new Promise(resolve => setTimeout(resolve, 50));
    }
  };

  before(async () => {
    server = http.createServer((req, res) => {
      res.statusCode = req.url.startsWith('/ok') ? 200 : 500;
      res.end('10.0.0.9,x\n');
    });
    await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
    const answers = `127.0.0.1:${server.address().port}`;
    const free = http.createServer();
    await new Promise(resolve => free.listen(0, '127.0.0.1', resolve));
    port = free.address().port;
    await new Promise(resolve => free.close(resolve));

    const ini = path.join(tmp, 'wise.ini');
    fs.writeFileSync(ini, `[wiseService]
port=${port}
wiseHost=127.0.0.1
[urlapi:x]
type=ip
url=http://${answers}/{value}
headers=x-api-key:SECRETMARK
[url:down]
type=ip
format=csv
column=0
url=http://bob:SECRETMARK@${answers}/down
headers=x-api-key:SECRETMARK
[url:up]
type=ip
format=csv
column=0
url=http://bob:SECRETMARK@${answers}/ok?apikey=SECRETMARK
[valueactions:es]
url=elasticsearch://bob:SECRETMARK@${answers}/i/_doc/v
[fieldactions:es]
url=elasticsearch://bob:SECRETMARK@${answers}/i/_doc/f
[valueactions:unknown]
url=other://bob:SECRETMARK@h/x
[elasticsearch:bad]
type=ip
elasticsearch=http://bob:SECRETMARK@h:99999
esIndex=x
esTimestampField=x
esQueryField=x
esResultField=x
`);
    wise = spawn(process.execPath, ['wiseService.js', '-c', ini], { cwd: WISE, stdio: ['ignore', 'pipe', 'pipe'] });
    wise.stdout.on('data', (d) => { out += d; });
    wise.stderr.on('data', (d) => { out += d; });
  });

  after(async () => {
    if (wise?.exitCode === null) { await new Promise((resolve) => { wise.once('exit', resolve); wise.kill('SIGKILL'); }); }
    server?.close();
  });

  test('sources that fail to load or look up', async () => {
    await until(/listening/i);
    await until(/ERROR loading url:down Request failed with status code 500/);
    await until(/\/ok\?\[redacted\] 200/);
    await until(/valueactions:es - ERROR Request failed with status code 500/);
    await until(/fieldactions:es - ERROR Request failed with status code 500/);
    await until(/don't know how to open other:\/\/bob:\[redacted\]@h\/x/);
    await until(/creating Elasticsearch client for new Elasticsearch source Invalid URL/);

    const ip = Buffer.from('10.0.0.1');
    const body = Buffer.concat([Buffer.from([0, 0, ip.length]), ip]);
    await new Promise((resolve, reject) => {
      http.request({ host: '127.0.0.1', port, path: '/get?ver=2', method: 'POST' }, (res) => { res.resume().on('end', resolve); }).on('error', reject).end(body);
    });
    await until(/Error Request failed with status code 500/);
    assert.doesNotMatch(out, /SECRETMARK/);
  });
});

describe('Cont3xt', () => {
  const Integration = cjsRequire('../cont3xt/integration.js');
  const Audit = cjsRequire('../cont3xt/audit.js');
  const user = { userId: 'bob', getCont3xtKeys: () => ({}), hasRole: () => true };
  const { debug } = ArkimeConfig;
  const { create, finish } = Audit;

  class Failing extends Integration {
    name = 'Failing';
    itypes = { ip: 'fetchIp' };
    card = { title: 'x', fields: [] };
    async fetchIp () {
      throw Object.assign(new Error('Request failed with status code 403'), { config: { headers: { 'x-api-key': 'SECRETMARK' } } });
    }
  }

  const failing = new Failing();

  before(() => {
    Integration.initialize({ integrationsPath: `${tmp}/none/` });
    Integration.register(failing);
    Audit.create = async () => 'id';
    Audit.finish = async () => {};
  });
  after(() => {
    ArkimeConfig.debug = debug;
    Object.assign(Audit, { create, finish });
  });

  test('a failed single search', async () => {
    let sent = 200;
    const out = await logged(() => new Promise((resolve) => {
      const res = { headersSent: false, status: (code) => { sent = code; return res; }, send: resolve };
      Integration.apiSingleSearch({ body: { query: '10.0.0.1' }, params: { itype: 'ip', integration: 'Failing' }, user }, res);
    }));
    assert.equal(sent, 500);
    assert.match(out, /Failing 10.0.0.1 Request failed with status code 403/);
    assert.doesNotMatch(out, /SECRETMARK/);
  });

  for (const level of [0, 1]) {
    test(`a failed search with debug ${level}`, async () => {
      ArkimeConfig.debug = level;
      const out = await logged(() => new Promise((resolve) => {
        const shared = { user, sent: 0, total: 0, resultCount: 0, queriedSet: new Set(), write () {}, finishWrite: resolve };
        Integration.runIntegrationsList(shared, { itype: 'ip', query: '10.0.0.1' }, null, [failing]);
      }));
      assert.match(out, /failure in Failing - itype: ip .*Request failed with status code 403/);
      assert.doesNotMatch(out, /SECRETMARK/);
    });
  }

  for (const type of ['elasticsearch', 'clickhouse']) {
    test(`a bad ${type} url`, async () => {
      ArkimeConfig.debug = 1;
      const out = await logged(() => { cjsRequire(`../cont3xt/integrations/${type}/index.js`); });
      assert.match(out, new RegExp(`${type}:bad ERROR - creating \\w+ client`));
      assert.doesNotMatch(out, /SECRETMARK/);
    });
  }
});
