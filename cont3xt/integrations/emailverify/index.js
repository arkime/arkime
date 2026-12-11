/******************************************************************************/
/* Copyright Yahoo Inc.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
const dns = require('dns');
const net = require('net');
const ipaddr = require('ipaddr.js');
const Integration = require('../../integration.js');

// Only connect to public addresses, so an MX record can't point the probe at internal hosts
function isPublic (address) {
  try {
    return ipaddr.process(address).range() === 'unicast';
  } catch (err) {
    return false;
  }
}

function publicLookup (hostname, options, cb) {
  dns.lookup(hostname, options, (err, address, family) => {
    if (err) { return cb(err); }
    if (Array.isArray(address)) {
      address = address.filter(a => isPublic(a.address));
      if (address.length === 0) { return cb(new Error(`${hostname} has no public address`)); }
      return cb(null, address);
    }
    if (!isPublic(address)) { return cb(new Error(`${hostname} is not a public address`)); }
    cb(null, address, family);
  });
}

// Ask the mail server if it would accept mail for the address, true, false or null when it can't tell
function verifyMailbox (local, domain, mx, timeout) {
  // yahoo accepts every RCPT TO
  if (!mx || /yahoo/.test(mx) || (net.isIP(mx) && !isPublic(mx))) { return Promise.resolve(null); }

  return new Promise(resolve => {
    const socket = net.connect({ port: 25, host: mx, lookup: publicLookup });
    const messages = [`HELO ${domain}`, `MAIL FROM: <${local}@${domain}>`, `RCPT TO: <${local}@${domain}>`];
    let done = false;
    let timer;

    // always destroy the socket, a server that never answers would otherwise hold it open
    const ret = (result) => {
      if (done) { return; }
      done = true;
      clearTimeout(timer);
      if (!socket.destroyed) { socket.end('QUIT\r\n'); }
      setTimeout(() => socket.destroy(), 1000).unref();
      resolve(result);
    };

    timer = setTimeout(() => ret(null), timeout);

    let reply = '';
    socket.on('data', (data) => {
      reply += data.toString();
      if (reply.length > 65536) { return ret(null); }
      // a reply can be several lines, it ends with a "250 " style line
      const last = reply.match(/^(\d{3}) [^\n]*\n/m);
      if (!last) { return; }
      const text = reply;
      reply = '';
      if (/^(510|511|513|550|551|553)$/.test(last[1]) && !/(junk|spam|openspf|spoofing|host|rbl.+blocked)/i.test(text)) { return ret(false); }
      if (last[1] !== '220' && last[1] !== '250') { return ret(null); }
      if (messages.length > 0) { return socket.write(messages.shift() + '\r\n'); }
      ret(true);
    });
    socket.on('error', () => ret(null));
    socket.on('close', () => ret(null));
  });
}

class EmailVerifyIntegration extends Integration {
  name = 'EmailVerify';
  icon = 'integrations/emailverify/icon.png';
  itypes = {
    email: 'fetchEmail'
  };

  settings = {
    disabled: {
      help: 'Disable integration for all queries',
      type: 'boolean'
    }
  };

  constructor () {
    super();

    Integration.register(this);
  }

  async fetchEmail (user, email) {
    try {
      const at = email.lastIndexOf('@');
      const local = email.slice(0, at);
      const domain = email.slice(at + 1);
      const result = { wellFormed: at > 0 && at < email.length - 1, validDomain: null, validMailbox: null };
      if (!result.wellFormed) { return result; }

      let mx = [];
      try {
        mx = (await dns.promises.resolveMx(domain)).sort((a, b) => a.priority - b.priority);
      } catch (err) {}

      result.validDomain = mx.length > 0;
      result.validMailbox = await verifyMailbox(local, domain, mx[0]?.exchange, 10000);
      return result;
    } catch (err) {
      this.logError(email, err);
      return undefined;
    }
  }
}

new EmailVerifyIntegration();
