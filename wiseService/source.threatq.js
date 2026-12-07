/******************************************************************************/
/*
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const fs = require('fs');
const unzipper = require('unzipper');
const WISESource = require('./wiseSource.js');
const ArkimeUtil = require('../common/arkimeUtil');

class ThreatQSource extends WISESource {
  // ----------------------------------------------------------------------------
  constructor (api, section) {
    super(api, section, { dontCache: true });
    this.key = api.getConfig('threatq', 'key');
    this.host = api.getConfig('threatq', 'host');

    if (this.key === undefined) {
      console.log(this.section, '- No export key defined');
      return;
    }

    if (this.host === undefined) {
      console.log(this.section, '- No server host defined');
      return;
    }

    this.ips = new Map();
    this.domains = new Map();
    this.emails = new Map();
    this.md5s = new Map();

    this.idField = this.api.addField('field:threatq.id;db:threatq.id;kind:integer;friendly:Id;help:ThreatQ Reference ID;shortcut:0;count:true');
    this.typeField = this.api.addField('field:threatq.type;db:threatq.type;kind:lotermfield;friendly:Type;help:Indicator Type;shortcut:1;count:true');
    this.sourceField = this.api.addField('field:threatq.source;db:threatq.source;kind:lotermfield;friendly:Source;help:Indicator Release Source;shortcut:2;count:true');
    this.campaignField = this.api.addField('field:threatq.campaign;db:threatq.campaign;kind:lotermfield;friendly:Campaign;help:Campaign Attribution;shortcut:3;count:true');

    this.api.addView('threatq',
      'if (session.threatq)\n' +
      '  div.sessionDetailMeta.bold ThreatQ\n' +
      '  dl.sessionDetailMeta\n' +
      "    +arrayList(session.threatq, 'id', 'Id', 'threatq.id')\n" +
      "    +arrayList(session.threatq, 'type', 'Type', 'threatq.type')\n" +
      "    +arrayList(session.threatq, 'source', 'Source', 'threatq.source')\n" +
      "    +arrayList(session.threatq, 'campaign', 'Campaign', 'threatq.campaign')\n"
    );

    this.api.addValueAction('threatqip', { name: 'ThreatQ', url: `https://${this.host}/search.php?search=%TEXT%`, category: 'ip' });
    this.api.addValueAction('threatqhost', { name: 'ThreatQ', url: `https://${this.host}/search.php?search=%HOST%`, category: 'host' });
    this.api.addValueAction('threatqmd5', { name: 'ThreatQ', url: `https://${this.host}/search.php?search=%TEXT%`, category: 'md5' });
    this.api.addValueAction('threatqid', { name: 'ThreatQ', url: `https://${this.host}/network/%TEXT%`, fields: 'threatq.id' });

    setImmediate(this.loadFile.bind(this));
    setInterval(this.loadFile.bind(this), 24 * 60 * 60 * 1000); // Reload file every 24 hours

    this.api.addSource('threatq', this, ['domain', 'email', 'ip', 'md5']);
  }

  // ----------------------------------------------------------------------------
  parseFile () {
    if (!WISESource.isSafeFile('/tmp/threatquotient.zip')) {
      console.log(this.section, "- ERROR - /tmp/threatquotient.zip isn't a plain file we own, not loading");
      return;
    }

    // Build into fresh maps and swap at the end so a failed load keeps prior data
    const ips = new Map();
    const domains = new Map();
    const emails = new Map();
    const md5s = new Map();

    let count = 0;
    let bad = false;
    const zip = fs.createReadStream('/tmp/threatquotient.zip')
      .on('error', (err) => {
        console.log(this.section, "- Couldn't read /tmp/threatquotient.zip", err);
      });
    zip.pipe(unzipper.Parse())
      .on('error', (err) => {
        bad = true;
        zip.destroy();
        console.log(this.section, '- Error unzipping', err);
      })
      .on('entry', (entry) => {
        const bufs = [];
        entry.on('data', (buf) => {
          bufs.push(buf);
        }).on('end', () => {
          let json;
          try {
            json = JSON.parse(Buffer.concat(bufs));
          } catch (err) {
            bad = true;
            console.log(this.section, '- Error parsing', err);
            return;
          }
          // An entry with no indicators in it, like a manifest, isn't a failure
          if (!Array.isArray(json)) {
            console.log(this.section, '- Skipping', entry.path, 'no array');
            return;
          }

          json.forEach((item) => {
            if (!ArkimeUtil.isString(item?.type) || !ArkimeUtil.isString(item.indicator)) {
              return;
            }

            const args = [this.idField, '' + item.id, this.typeField, item.type];

            if (Array.isArray(item.source)) {
              item.source.forEach((str) => {
                args.push(this.sourceField, str);
              });
            }

            if (Array.isArray(item.campaign)) {
              item.campaign.forEach((str) => {
                args.push(this.campaignField, str);
              });
            }

            const encoded = WISESource.encodeResult.apply(null, args);

            count++;
            if (item.type === 'IP Address') {
              ips.set(item.indicator, encoded);
            } else if (item.type === 'FQDN') {
              domains.set(item.indicator, encoded);
            } else if (item.type === 'Email Address') {
              emails.set(item.indicator, encoded);
            } else if (item.type === 'MD5') {
              md5s.set(item.indicator, encoded);
            }
          });
        });
      })
      .on('close', () => {
        // Parsing stops before the end of the zip, so the file never closes itself
        zip.destroy();

        // Nothing loaded means every entry was skipped, don't wipe what we have
        if (bad || count === 0) {
          console.log(this.section, '- Load failed, keeping previous data');
          return;
        }
        this.ips = ips;
        this.domains = domains;
        this.emails = emails;
        this.md5s = md5s;
        console.log(this.section, '- Done Loading', count, 'elements');
      });
  }

  // ----------------------------------------------------------------------------
  loadFile () {
    console.log(this.section, '- Downloading files');
    WISESource.request('https://' + this.host + '/export/moloch/?export_key=' + this.key, '/tmp/threatquotient.zip', (statusCode) => {
      if (statusCode === 200 || !this.loaded) {
        this.loaded = true;
        this.parseFile();
      }
    });
  }

  // ----------------------------------------------------------------------------
  getDomain (domain, cb) {
    const domains = this.domains;
    cb(null, domains.get(domain) || domains.get(domain.substring(domain.indexOf('.') + 1)));
  }

  // ----------------------------------------------------------------------------
  getIp (ip, cb) {
    cb(null, this.ips.get(ip));
  }

  // ----------------------------------------------------------------------------
  getMd5 (md5, cb) {
    cb(null, this.md5s.get(md5));
  }

  // ----------------------------------------------------------------------------
  getEmail (email, cb) {
    cb(null, this.emails.get(email));
  }

  // ----------------------------------------------------------------------------
  itemCount () {
    return this.ips.size + this.domains.size + this.md5s.size + this.emails.size;
  }

  // ----------------------------------------------------------------------------
  dump (res) {
    ['ips', 'domains', 'emails', 'md5s'].forEach((ckey) => {
      res.write(`${ckey}:\n`);
      this[ckey].forEach((value, key) => {
        const str = `{"key": ${JSON.stringify(key)}, "ops":\n` +
          WISESource.result2JSON(value) + '},\n';
        res.write(str);
      });
    });
    res.end();
  }
}

// ----------------------------------------------------------------------------
exports.initSource = function (api) {
  api.addSourceConfigDef('threatq', {
    singleton: true,
    name: 'threatq',
    description: 'ThreatQ source',
    link: 'https://arkime.com/wise#threatq',
    types: ['ip', 'domain', 'md5', 'email'],
    cacheable: false,
    displayable: true,
    fields: [
      { name: 'key', password: true, required: true, help: 'The API key' },
      { name: 'host', required: true, help: 'Server hostname location' }
    ]
  });

  return new ThreatQSource(api, 'threatq');
};
