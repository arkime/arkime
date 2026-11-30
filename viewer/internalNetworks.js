/******************************************************************************/
/* internalNetworks.js -- the $internal shortcut, a site's own networks
 *
 * $internal is a saved shortcut like any other: the viewer creates it once,
 * shared with everyone and owned by no one, so an admin can set it to the
 * site's networks on the shortcuts settings page. The shipped dashboards use
 * it for "internal hosts". When a search can't see a saved ip shortcut by
 * that name (never created, deleted, not shared, or of another type) it is
 * private address space.
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

// RFC 1918, carrier grade NAT (also Tailscale), link local and their IPv6 kin
const DEFAULT_INTERNAL_NETWORKS = [
  '10.0.0.0/8', '172.16.0.0/12', '192.168.0.0/16', '100.64.0.0/10', '169.254.0.0/16', 'fc00::/7', 'fe80::/10'
];

// The id it is created with, the same on every viewer so only one is made
const INTERNAL_SHORTCUT_ID = 'internal';

/**
 * The shortcut the viewer creates: the saved shape (values under the type),
 * shared with every user, no owner, so only an admin edits it
 * @returns {object}
 * @ignore
 */
function internalShortcutDoc () {
  return {
    name: 'internal',
    description: 'Your networks (private ranges by default): add public ranges you own. Used by the dashboards for internal hosts',
    ip: [...DEFAULT_INTERNAL_NETWORKS],
    roles: ['arkimeUser'],
    users: []
  };
}

/**
 * The shortcuts a search falls back to when it can't see a saved one of that
 * name and type, shaped like a saved one's source
 * @returns {object} { internal: { name, ip } }
 * @ignore
 */
function defaultShortcuts () {
  return {
    internal: { name: 'internal', ip: [...DEFAULT_INTERNAL_NETWORKS] }
  };
}

module.exports = { DEFAULT_INTERNAL_NETWORKS, INTERNAL_SHORTCUT_ID, internalShortcutDoc, defaultShortcuts };
