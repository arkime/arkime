/******************************************************************************/
/* webconfigTrust.js  -- where the WISE config page may point sources
 *
 * With --webconfig a wiseAdmin can change the config from the web page. A
 * url, host or path that a change brings in must be one the operator listed
 * in the trust file, which can only be picked on the command line. Values
 * the config file already has keep working, since someone with access to the
 * server wrote them.
 *
 * Paths are checked as written, so files and directories linked into a
 * trusted directory work, but never with a .. part. The Arkime code
 * directories, the sourcePath directory, the config file and the trust file
 * are refused wherever a path really leads.
 *
 * Copyright Andy Wick
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';

const fs = require('fs');
const path = require('path');
const net = require('net');
const yaml = require('js-yaml');

// The top level directories of an Arkime install or checkout that hold code
const CODE_DIRS = ['bin', 'capture', 'common', 'cont3xt', 'db', 'include', 'lib', 'node_modules', 'parliament', 'share', 'viewer', 'wiseService'];

// Db urls that name a local file or directory
const LOCAL_SCHEMES = ['sqlite', 'arkstore'];

const MESSAGES = {
  notAbsolute: 'Section {section} {key}: {value} must be an absolute path',
  dotDot: 'Section {section} {key}: {value} may not have a .. in it',
  untrustedDir: 'Section {section} {key}: {value} is not in a directory listed in the WISE trust file',
  deniedPath: 'Section {section} {key}: {value} is an Arkime code directory, config file or trust file',
  noHost: 'Section {section} {key}: {value} has no host',
  untrustedHost: 'Section {section} {key}: {value} is not a host listed in the WISE trust file',
  badValue: 'Section {section} {key}: {value} is not a valid value'
};

// memjs and the redis-sentinel and redis-cluster clients take these urls apart
// with their own unanchored splits and regexes, so only these exact forms are
// allowed, no @ , / \\ ? or # in a password
const SERVER = String.raw`(?:\[[0-9a-fA-F:.]+\]|[a-zA-Z0-9_.-]+)(?::[0-9]{1,5})?`;
const USERINFO = String.raw`[^@,/\\?#]`;
const STRICT_URLS = {
  memcached: new RegExp(String.raw`^memcached://(?:${USERINFO}*@)?${SERVER}(?:,(?:${USERINFO}*@)?${SERVER})*$`),
  'redis-sentinel': new RegExp(String.raw`^redis-sentinel://(?:[^:@,/\\?#]*:${USERINFO}*@)?${SERVER}(?:,${SERVER})*/[^/@:]+/[0-9]+(?:/[^/@:]+)?$`),
  'redis-cluster': new RegExp(String.raw`^redis-cluster://(?::${USERINFO}+@)?${SERVER}(?:,${SERVER})*/[0-9]+(?:/[^/@:]+)?$`)
};

class WebConfigTrust {
  static #hosts = new Set(); // exact names, lowercase
  static #domains = []; // '.example.com' from *.example.com
  static #ips = new net.BlockList();
  static #ipEntries = []; // the IPs and CIDRs as written, for describe
  static #anyHost = false;
  static #dirs = []; // normalized absolute directories, without a trailing /
  static #anyDir = false;
  static #denyDirs = []; // real paths
  static #denyFiles = []; // real paths
  static #file;
  static #fromFile = false;

  // ----------------------------------------------------------------------------
  /**
   * Load the trust file, throws if it is bad
   * @param {object} options
   * @param {string} [options.file] - the --webconfig-trust file, it must exist when given
   * @param {string} options.installDir - the install prefix, like /opt/arkime
   * @param {string} [options.sourcePath] - the sourcePath setting
   * @param {string} [options.configFile] - the config file when it is a local file
   * @param {string[]} [options.otherConfigFiles] - the includes files and the file naming the config
   */
  static initialize (options) {
    WebConfigTrust.#hosts = new Set();
    WebConfigTrust.#domains = [];
    WebConfigTrust.#ips = new net.BlockList();
    WebConfigTrust.#ipEntries = [];
    WebConfigTrust.#anyHost = false;
    WebConfigTrust.#dirs = [];
    WebConfigTrust.#anyDir = false;

    const installDir = path.resolve(options.installDir);
    WebConfigTrust.#file = path.resolve(options.file ?? path.join(installDir, 'etc', 'wise.webconfig.yml'));

    let trust = {};
    WebConfigTrust.#fromFile = fs.existsSync(WebConfigTrust.#file);
    if (WebConfigTrust.#fromFile) {
      trust = yaml.load(fs.readFileSync(WebConfigTrust.#file, 'utf8')) ?? {};
      if (typeof trust !== 'object' || Array.isArray(trust)) {
        throw new Error(`${WebConfigTrust.#file} must have hosts and dirs lists`);
      }
      for (const key of Object.keys(trust)) {
        if (key !== 'hosts' && key !== 'dirs') {
          throw new Error(`${WebConfigTrust.#file} has unknown setting ${key}, only hosts and dirs are allowed`);
        }
      }
    } else if (options.file !== undefined) {
      throw new Error(`${WebConfigTrust.#file} doesn't exist`);
    }

    const hosts = trust.hosts ?? ['localhost', '127.0.0.1', '::1'];
    const dirs = trust.dirs ?? [path.join(installDir, 'etc', 'wise')];
    if (!Array.isArray(hosts) || !Array.isArray(dirs)) {
      throw new Error(`${WebConfigTrust.#file} hosts and dirs must be lists`);
    }

    for (let host of hosts) {
      host = String(host).trim().toLowerCase().replace(/\.$/, '');
      if (host === '*') {
        WebConfigTrust.#anyHost = true;
      } else if (host.startsWith('*.') && host.length > 2) {
        WebConfigTrust.#domains.push(host.slice(1));
      } else if (host.includes('/')) {
        const [addr, bits] = host.split('/');
        const type = net.isIP(addr);
        if (type === 0 || !/^\d+$/.test(bits) || +bits > (type === 4 ? 32 : 128)) {
          throw new Error(`${WebConfigTrust.#file} has a bad CIDR ${host}`);
        }
        WebConfigTrust.#ips.addSubnet(addr, +bits, type === 4 ? 'ipv4' : 'ipv6');
        WebConfigTrust.#ipEntries.push(host);
      } else if (net.isIP(host.replace(/^\[(.*)\]$/, '$1'))) {
        const addr = host.replace(/^\[(.*)\]$/, '$1');
        WebConfigTrust.#ips.addAddress(addr, net.isIP(addr) === 4 ? 'ipv4' : 'ipv6');
        WebConfigTrust.#ipEntries.push(addr);
      } else if (/^[a-z0-9_]([a-z0-9_.-]*[a-z0-9_])?$/.test(host)) {
        WebConfigTrust.#hosts.add(host);
      } else {
        throw new Error(`${WebConfigTrust.#file} has a bad host ${host}`);
      }
    }

    for (const dir of dirs) {
      if (typeof dir !== 'string' || !path.isAbsolute(dir) || WebConfigTrust.#hasDotDot(dir)) {
        throw new Error(`${WebConfigTrust.#file} dirs must be absolute paths without .., not ${dir}`);
      }
      const normalized = path.normalize(dir).replace(/(.)\/+$/, '$1');
      if (normalized === '/') {
        WebConfigTrust.#anyDir = true;
      } else {
        WebConfigTrust.#dirs.push(normalized);
      }
    }

    // What a path must never lead to, the code of the install running and of the configured prefix
    const codeRoot = path.resolve(__dirname, '..');
    const denyDirs = new Set();
    for (const root of new Set([codeRoot, installDir])) {
      for (const dir of CODE_DIRS) {
        denyDirs.add(WebConfigTrust.#realPath(path.join(root, dir)));
      }
    }
    denyDirs.add(WebConfigTrust.#realPath(__dirname));
    // WISE loads sourcePath + 'source.*.js' from the current directory, so
    // sourcePath can end in part of a file name, like /opt/arkime/etc/wise/my
    if (options.sourcePath) {
      denyDirs.add(WebConfigTrust.#realPath(path.dirname(path.resolve(process.cwd(), options.sourcePath + 'source.x.js'))));
    }
    denyDirs.delete(undefined);
    WebConfigTrust.#denyDirs = [...denyDirs];

    // The includes files and the file naming the config are config too, a source must not read or write them
    WebConfigTrust.#denyFiles = [WebConfigTrust.#file, options.configFile, ...(options.otherConfigFiles ?? [])]
      .filter(f => f !== undefined)
      .map(f => WebConfigTrust.#realPath(path.resolve(f)))
      .filter(f => f !== undefined);
  }

  // ----------------------------------------------------------------------------
  /**
   * What the web config trusts, for the startup message
   */
  static describe () {
    const hosts = WebConfigTrust.#anyHost
      ? ['*']
      : [...WebConfigTrust.#hosts, ...WebConfigTrust.#domains.map(d => `*${d}`), ...WebConfigTrust.#ipEntries];
    const dirs = WebConfigTrust.#anyDir ? ['/'] : WebConfigTrust.#dirs;
    return {
      file: WebConfigTrust.#file,
      fromFile: WebConfigTrust.#fromFile,
      hosts,
      dirs,
      anything: WebConfigTrust.#anyHost || WebConfigTrust.#anyDir
    };
  }

  // ----------------------------------------------------------------------------
  /**
   * Check a value the web page set for a field
   * @param {string} kind - url, host, port or path
   * @param {*} value - the new value
   * @returns {object|undefined} undefined when allowed, else {code, value}
   */
  static check (kind, value) {
    if (value === undefined || value === null) { return; }
    if (typeof value !== 'string' && typeof value !== 'number') {
      return { code: 'badValue', value: String(value) };
    }
    value = String(value);
    if (value.trim() === '') { return; }
    // What is checked must be what is used, so no spaces around it
    if (value !== value.trim() || value.includes('\0')) {
      return { code: 'badValue', value };
    }

    switch (kind) {
    case 'url':
      return WebConfigTrust.#checkUrl(value);
    case 'host':
      return WebConfigTrust.#checkHosts(value, value.split(/[,;\s]+/).filter(h => h !== ''));
    case 'port':
      // Clients build host + ':' + port, so anything but digits could change the host
      return /^[0-9]{1,5}$/.test(value) ? undefined : { code: 'badValue', value };
    case 'path':
      return WebConfigTrust.#checkPath(value);
    default:
      return { code: 'badValue', value };
    }
  }

  // ----------------------------------------------------------------------------
  /**
   * Where a value sends requests, to tell if a change is a new host or just a new
   * path on the same one: the scheme and host:port of each, or the file path
   * @param {string} kind - url, host, port or path
   * @param {*} value - the value
   * @returns {string} the same string for two values that go to the same places
   */
  static endpoints (kind, value) {
    if (value === undefined || value === null) { return ''; }
    value = String(value).trim();
    if (kind === 'host') { return value.split(/[,;\s]+/).filter(h => h !== '').map(h => h.toLowerCase()).sort().join(','); }
    if (kind !== 'url') { return value; }

    const urls = value.split(/,(?=\s*[a-z][a-z0-9+.-]*:\/\/)/i);
    return urls.map((url) => {
      const match = url.trim().match(/^([a-z][a-z0-9+.-]*):\/\/(.*)$/is);
      if (!match || match[1].toLowerCase() === 'file' || LOCAL_SCHEMES.includes(match[1].toLowerCase())) { return url.trim(); }
      // The same servers check() looks at, a url it refuses keeps its whole text so any change is a new host
      const hosts = WebConfigTrust.#authorityHosts(match[2]);
      if (hosts === undefined) { return url.trim(); }
      return `${match[1].toLowerCase()}://${hosts.map(hp => hp.toLowerCase()).sort().join(',')}`;
    }).sort().join(' ');
  }

  // ----------------------------------------------------------------------------
  /**
   * The error to send for a check failure
   */
  static message (err, section, key) {
    const params = { section, key, value: err.value };
    return {
      success: false,
      text: MESSAGES[err.code].replace(/\{(\w+)\}/g, (m, p) => params[p]),
      i18n: `wise.config.trust.${err.code}`,
      i18nParams: params
    };
  }

  // ----------------------------------------------------------------------------
  /**
   * Is a path, maybe relative to the current directory, one the web page must
   * never read or write: an Arkime code directory, the sourcePath directory,
   * the config file or the trust file, wherever links lead
   */
  static isDenied (file) {
    if (typeof file !== 'string' || file.includes('\0')) { return true; }
    const real = WebConfigTrust.#realPath(path.resolve(file));
    if (real === undefined) { return true; }
    if (WebConfigTrust.#denyFiles.includes(real)) { return true; }
    return WebConfigTrust.#denyDirs.some(dir => WebConfigTrust.#within(real, dir));
  }

  // ----------------------------------------------------------------------------
  static #hasDotDot (p) {
    return p.split(/[\\/]/).includes('..');
  }

  // ----------------------------------------------------------------------------
  static #within (p, dir) {
    return p === dir || p.startsWith(dir === '/' ? '/' : dir + '/');
  }

  // ----------------------------------------------------------------------------
  // The real path, for a file that doesn't exist yet the real path of the
  // closest directory that does plus the rest. undefined for a dangling link,
  // since writing to it would create the file wherever it points.
  static #realPath (p) {
    const rest = [];
    let dir = p;
    for (;;) {
      try {
        return path.join(fs.realpathSync(dir), ...rest);
      } catch (e) {
        try {
          if (fs.lstatSync(dir).isSymbolicLink()) { return undefined; }
        } catch (e2) {}
      }
      const up = path.dirname(dir);
      if (up === dir) { return p; }
      rest.unshift(path.basename(dir));
      dir = up;
    }
  }

  // ----------------------------------------------------------------------------
  static #checkPath (value) {
    if (!path.isAbsolute(value)) {
      return { code: 'notAbsolute', value };
    }
    if (WebConfigTrust.#hasDotDot(value)) {
      return { code: 'dotDot', value };
    }
    const normalized = path.normalize(value);
    if (!WebConfigTrust.#anyDir && !WebConfigTrust.#dirs.some(dir => WebConfigTrust.#within(normalized, dir))) {
      return { code: 'untrustedDir', value };
    }
    if (WebConfigTrust.isDenied(normalized)) {
      return { code: 'deniedPath', value };
    }
  }

  // ----------------------------------------------------------------------------
  // A url, a list of urls, a //host url, a file path or a bare host[:port]
  static #checkUrl (value) {
    // WHATWG urls drop tabs and newlines anywhere, so refuse any space or control character
    if (/[\x00-\x20\x7f]/.test(value)) {
      return { code: 'badValue', value };
    }
    // An elasticsearch url with ://usersElasticsearch reads the users db with its password
    if (/:\/\/userselasticsearch/i.test(value)) {
      return { code: 'badValue', value };
    }
    if (value.toLowerCase().startsWith('file://')) {
      return WebConfigTrust.#checkPath(value.slice(7));
    }

    const match = value.match(/^([a-z][a-z0-9+.-]*):\/\/(.*)$/is);
    if (!match) {
      if (!value.startsWith('//') && (value.startsWith('/') || value.startsWith('.'))) {
        return WebConfigTrust.#checkPath(value);
      }
      const servers = WebConfigTrust.#authorityHosts(value.startsWith('//') ? value.slice(2) : value);
      return servers === undefined ? { code: 'badValue', value } : WebConfigTrust.#checkHosts(value, servers);
    }

    if (LOCAL_SCHEMES.includes(match[1].toLowerCase())) {
      return WebConfigTrust.#checkPath(match[2]);
    }

    // Before the comma list split, memjs splits the whole url on , itself
    const strict = STRICT_URLS[match[1].toLowerCase()];
    if (strict) {
      if (!strict.test(value)) {
        return { code: 'badValue', value };
      }
      const servers = match[2].split('/')[0].split(',').map(server => server.slice(server.lastIndexOf('@') + 1));
      return WebConfigTrust.#checkHosts(value, servers);
    }

    // A comma separated list of urls, like http://es1:9200,http://es2:9200
    const urls = value.split(/,(?=\s*[a-z][a-z0-9+.-]*:\/\/)/i);
    if (urls.length > 1) {
      for (const url of urls) {
        const err = WebConfigTrust.#checkUrl(url.trim());
        if (err) { return err; }
      }
      return;
    }

    const hosts = WebConfigTrust.#authorityHosts(match[2]);
    if (hosts === undefined) {
      return { code: 'badValue', value };
    }
    return WebConfigTrust.#checkHosts(value, hosts);
  }

  // ----------------------------------------------------------------------------
  // The host[:port] of each server of a url after the scheme://, without the
  // user:password@, these clients parse urls the normal way so / ? or # ends
  // the servers. A \\ in them or two @ in one is refused, undefined.
  static #authorityHosts (rest) {
    let end = rest.search(/[/?#]/);
    if (end === -1) { end = rest.length; }
    const authority = rest.slice(0, end);
    if (authority.includes('\\')) { return undefined; }

    const hosts = [];
    for (const server of authority.split(',')) {
      const parts = server.split('@');
      if (parts.length > 2) { return undefined; }
      hosts.push(parts[parts.length - 1]);
    }
    return hosts;
  }

  // ----------------------------------------------------------------------------
  // host, host:port, [ipv6], [ipv6]:port or a bare ipv6, the host or undefined
  static #hostOf (hostPort) {
    let match = hostPort.match(/^\[([0-9a-f:.]+)\](?::[0-9]{1,5})?$/i);
    if (match) { return net.isIPv6(match[1]) ? match[1] : undefined; }
    if (net.isIPv6(hostPort)) { return hostPort; }
    match = hostPort.match(/^([a-z0-9_]([a-z0-9_.-]*[a-z0-9_])?\.?)(?::[0-9]{1,5})?$/i);
    return match ? match[1] : undefined;
  }

  // ----------------------------------------------------------------------------
  static #checkHosts (value, hosts) {
    if (hosts.length === 0) {
      return { code: 'noHost', value };
    }
    for (const hostPort of hosts) {
      if (hostPort === '' || (hostPort.startsWith(':') && !net.isIPv6(hostPort))) {
        return { code: 'noHost', value };
      }
      // Only plain names and IPs with a numeric port, anything else may not be
      // the host a client ends up using
      let host = WebConfigTrust.#hostOf(hostPort);
      if (host === undefined) {
        return { code: 'badValue', value };
      }
      host = host.toLowerCase().replace(/\.$/, '');
      if (!WebConfigTrust.#hostTrusted(host)) {
        return { code: 'untrustedHost', value: host };
      }
    }
  }

  // ----------------------------------------------------------------------------
  static #hostTrusted (host) {
    if (WebConfigTrust.#anyHost) { return true; }
    const type = net.isIP(host);
    if (type !== 0) {
      return WebConfigTrust.#ips.check(host, type === 4 ? 'ipv4' : 'ipv6');
    }
    if (WebConfigTrust.#hosts.has(host)) { return true; }
    return WebConfigTrust.#domains.some(d => host.endsWith(d));
  }
}

module.exports = WebConfigTrust;
