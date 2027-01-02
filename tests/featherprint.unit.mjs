/******************************************************************************/
/* featherprint.unit.mjs -- which device the featherprint classifier credits
 *                          mDNS and NetBIOS answers to
 *
 * SPDX-License-Identifier: Apache-2.0
 */
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const Classify = cjsRequire('../viewer/apiFeatherprint.js').Classify;

const MAC = '10.0.0.2';
const PRINTER = '10.0.0.3';
const PC = '10.0.0.6';
const ts = 1700000000000;

function session (fields) {
  return { firstPacket: ts, lastPacket: ts, ...fields };
}

// A printer's answer to the Mac's unicast question, one session from the Mac
const unicastAnswer = session({
  protocol: ['mdns', 'udp'],
  source: { ip: MAC },
  destination: { ip: PRINTER },
  dns: [{
    headerFlags: ['AA'],
    answers: [
      { type: 'PTR', name: '_ipp._tcp.local', ptr: 'Brother._ipp._tcp.local' },
      { type: 'SRV', name: 'Brother._ipp._tcp.local', srv: 'brw1.local', port: 631, ttl: 120 },
      { type: 'A', name: 'brw1.local', ip: PRINTER, ttl: 120 }
    ]
  }]
});

const names = (r) => r.names.map(n => `${n.name}|${n.source}`).sort();
const services = (r) => r.services.map(s => s.type).sort();

describe('featherprint mDNS', () => {
  test('an answer in a unicast session is credited to the IP its host resolves to', () => {
    const mac = Classify.classifyIp(MAC, [unicastAnswer], null, {});
    assert.deepEqual(names(mac), []);
    assert.deepEqual(services(mac), []);
    const printer = Classify.classifyIp(PRINTER, [unicastAnswer], null, {});
    assert.deepEqual(names(printer), ['brw1.local|dns', 'brw1.local|mdns']);
    assert.deepEqual(services(printer), ['_ipp._tcp']);
  });

  test('an answer naming no address is the sender\'s only when it was multicast', () => {
    const answers = [{ headerFlags: ['AA'], answers: [{ type: 'SRV', name: 'Living Room._sonos._tcp.local', srv: 'sonos-1.local', port: 1443 }] }];
    const multicast = session({ protocol: ['mdns'], source: { ip: PRINTER }, destination: { ip: '224.0.0.251' }, dns: answers });
    assert.deepEqual(services(Classify.classifyIp(PRINTER, [multicast], null, {})), ['_sonos._tcp']);
    const v6 = session({ protocol: ['mdns'], source: { ip: 'fe80::1' }, destination: { ip: 'FF02::FB' }, dns: answers });
    assert.deepEqual(services(Classify.classifyIp('fe80::1', [v6], null, {})), ['_sonos._tcp']);
    const unicast = session({ protocol: ['mdns'], source: { ip: MAC }, destination: { ip: PRINTER }, dns: answers });
    assert.deepEqual(services(Classify.classifyIp(MAC, [unicast], null, {})), []);
    assert.deepEqual(services(Classify.classifyIp(PRINTER, [unicast], null, {})), []);
  });

  test('a host given only an address of the other family falls back to who multicast it', () => {
    const answers = [{ answers: [
      { type: 'SRV', name: 'Andy._companion-link._tcp.local', srv: 'andys-iphone.local', port: 49152 },
      { type: 'AAAA', name: 'andys-iphone.local', ip: 'fe80::1' }
    ] }];
    const multicast = session({ protocol: ['mdns'], source: { ip: MAC }, destination: { ip: '224.0.0.251' }, dns: answers });
    assert.deepEqual(names(Classify.classifyIp(MAC, [multicast], null, {})), ['andys-iphone.local|mdns']);
    const unicast = session({ protocol: ['mdns'], source: { ip: MAC }, destination: { ip: PRINTER }, dns: answers });
    assert.deepEqual(names(Classify.classifyIp(MAC, [unicast], null, {})), []);
  });

  test('a multicast answer for another host, a sleep proxy\'s, is that host\'s', () => {
    const proxied = session({
      protocol: ['mdns'],
      source: { ip: PRINTER },
      destination: { ip: '224.0.0.251' },
      dns: [{ answers: [
        { type: 'SRV', name: 'Andy._airplay._tcp.local', srv: 'andys-mac.local', port: 7000 },
        { type: 'A', name: 'andys-mac.local', ip: MAC }
      ] }]
    });
    assert.deepEqual(services(Classify.classifyIp(PRINTER, [proxied], null, {})), []);
    assert.deepEqual(services(Classify.classifyIp(MAC, [proxied], null, {})), ['_airplay._tcp']);
  });
});

describe('featherprint NetBIOS', () => {
  test('names are credited to the address the answer gives, not the session source', () => {
    const response = session({ source: { ip: MAC }, destination: { ip: PC }, nbns: { host: ['MONSTER'], ip: [PC] } });
    assert.deepEqual(names(Classify.classifyIp(MAC, [response], null, {})), []);
    assert.deepEqual(names(Classify.classifyIp(PC, [response], null, {})), ['MONSTER|nbns']);
  });

  test('a node status answer, which has no address, is credited to no one', () => {
    const nbstat = session({ source: { ip: MAC }, destination: { ip: PC }, nbns: { host: ['MONSTER'], queryHost: ['MONSTER'] } });
    assert.deepEqual(names(Classify.classifyIp(MAC, [nbstat], null, {})), []);
    assert.deepEqual(names(Classify.classifyIp(PC, [nbstat], null, {})), []);
  });
});

describe('featherprint records', () => {
  const old = {
    ip: MAC,
    classification: 'unknown',
    names: [
      { name: 'andys-mac.local', source: 'mdns', firstSeen: ts, lastSeen: ts },
      { name: 'andys-mac.local', source: 'dns', firstSeen: ts, lastSeen: ts },
      { name: 'brw1.local', source: 'mdns', firstSeen: ts, lastSeen: ts },
      { name: 'mac', source: 'dhcp', firstSeen: ts, lastSeen: ts },
      { name: 'MAC', source: 'nbns', firstSeen: ts, lastSeen: ts },
      { name: 'MONSTER', source: 'nbns', firstSeen: ts, lastSeen: ts }
    ],
    services: [
      { type: '_ipp._tcp', proto: 'tcp', port: 631, firstSeen: ts, lastSeen: ts },
      { type: 'urn:schemas-upnp-org:device:MediaRenderer:1', proto: 'ssdp', firstSeen: ts, lastSeen: ts }
    ]
  };

  test('an older record drops the answers it may have credited to the wrong device', () => {
    const upgraded = Classify.upgradeRecord(old);
    assert.equal(upgraded.signalsVersion, 2);
    assert.deepEqual(names(upgraded), ['MAC|nbns', 'andys-mac.local|dns', 'andys-mac.local|mdns', 'mac|dhcp']);
    assert.deepEqual(services(upgraded), ['urn:schemas-upnp-org:device:MediaRenderer:1']);
    assert.deepEqual(upgraded.retired, { names: ['brw1.local', 'MONSTER'], services: ['_ipp._tcp|tcp'], classification: 'unknown' });
    assert.equal(Classify.upgradeRecord(upgraded), upgraded);
    assert.equal(Classify.upgradeRecord(null), null);
  });

  test('retired keeps only what hasn\'t been learned again', () => {
    const upgraded = Classify.upgradeRecord(old);
    const printerAnswer = session({
      protocol: ['mdns'],
      source: { ip: MAC },
      destination: { ip: '224.0.0.251' },
      dns: [{ answers: [{ type: 'SRV', name: 'Mac._ipp._tcp.local', srv: 'andys-mac.local', port: 631 }, { type: 'A', name: 'andys-mac.local', ip: MAC }] }]
    });
    const record = Classify.classifyIp(MAC, [printerAnswer], upgraded, {});
    assert.equal(record.signalsVersion, 2);
    assert.deepEqual(record.retired, { names: ['brw1.local', 'MONSTER'], services: [], classification: 'unknown' });
    assert.equal(Classify.classifyIp(MAC, [], null, {}).retired, undefined);
  });

  test('too many names drops generated ones before older chosen ones', () => {
    const uuid = (i) => `${String(i).padStart(8, '0')}-1111-2222-3333-444455556666.local`;
    const uuids = Array.from({ length: 120 }, (v, i) => ({ name: uuid(i), source: 'mdns', firstSeen: ts + i + 1, lastSeen: ts + i + 1 }));
    const record = Classify.classifyIp(MAC, [], { ip: MAC, signalsVersion: 2, names: [{ name: 'mac', source: 'dhcp', firstSeen: ts, lastSeen: ts }, ...uuids] }, {});
    assert.equal(record.names.length, 100);
    assert.equal(record.names[0].name, 'mac');
  });
});

describe('featherprint bad values', () => {
  test('values of the wrong type are left out', () => {
    const r = Classify.classifyIp(PC, [session({
      source: { ip: PC, mac: [7] },
      destination: { ip: PRINTER },
      arp: { ip: [PC], mac: [5, 'AA:BB:CC:00:00:05'] },
      nbns: { ip: [PC], host: [6, { a: 1 }, 'PC6'] },
      ssdp: { nt: [8], server: [9], usn: [10] }
    })], null, {});
    assert.equal(r.mac.value, 'aa:bb:cc:00:00:05');
    assert.deepEqual(names(r), ['PC6|nbns']);
  });
});
