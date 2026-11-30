/*
Copyright Andy Wick
SPDX-License-Identifier: Apache-2.0

Unit tests for viewer/internalNetworks.js, the $internal shortcut the viewer
creates and what searches fall back to without it. Run with `npm run test:unit`.
*/
import { test, describe } from 'node:test';
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';

const cjsRequire = createRequire(import.meta.url);
const { DEFAULT_INTERNAL_NETWORKS, INTERNAL_SHORTCUT_ID, internalShortcutDoc, defaultShortcuts } = cjsRequire('../viewer/internalNetworks.js');

describe('DEFAULT_INTERNAL_NETWORKS', () => {
  test('private address space, IPv4 and IPv6', () => {
    for (const network of ['10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '100.64.0.0/10', 'fc00::/7', 'fe80::/10']) {
      assert.ok(DEFAULT_INTERNAL_NETWORKS.includes(network), network);
    }
  });
});

describe('internalShortcutDoc', () => {
  test('a saved ip shortcut named internal, shared with everyone and owned by no one', () => {
    const doc = internalShortcutDoc();
    assert.equal(INTERNAL_SHORTCUT_ID, 'internal');
    assert.equal(doc.name, 'internal');
    assert.deepEqual(doc.ip, DEFAULT_INTERNAL_NETWORKS);
    assert.deepEqual(doc.roles, ['arkimeUser']);
    assert.deepEqual(doc.users, []);
    assert.equal(doc.userId, undefined);
    assert.equal(doc.locked, undefined);
    assert.equal(doc.type, undefined, 'saved shortcuts keep their values under their type, not a type field');
  });

  test('each is its own copy', () => {
    internalShortcutDoc().ip.push('1.2.3.4');
    assert.deepEqual(internalShortcutDoc().ip, DEFAULT_INTERNAL_NETWORKS);
  });
});

describe('defaultShortcuts', () => {
  test('internal falls back to private address space, as ips', () => {
    const shortcuts = defaultShortcuts();
    assert.deepEqual(Object.keys(shortcuts), ['internal']);
    assert.deepEqual(shortcuts.internal.ip, DEFAULT_INTERNAL_NETWORKS);
    assert.equal(shortcuts.internal.string, undefined);
  });
});
