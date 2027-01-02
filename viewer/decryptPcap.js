/******************************************************************************/
/* decryptPcap.js -- decrypt an entire pcap file to stdout
 *
 * decryptPcap.js [options like -c/-n] <full path filename>
 *
 * Copyright 2020 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';
// stdout is the pcap, so every log line goes to stderr
console.log = console.error;
const Config = require('./config.js');
const Db = require('./db.js');
require('./portalUsers.js'); // usersDbUrl=portal://
const cryptoLib = require('crypto');
const fs = require('fs');
const ArkimeConfig = require('../common/arkimeConfig');
const ArkimeUtil = require('../common/arkimeUtil');

async function main () {
  try {
    const { data } = await Db.searchFiles({ where: { name: process.argv[2] }, sort: { num: 'desc' }, size: 100 });
    if (data.length === 0) {
      console.error('No matches');
      process.exit(1);
    }
    const info = data[0].doc;
    if (!info.encoding || info.encoding === 'normal') {
      console.error('Not encrypted');
      process.exit(1);
    }

    // Get the kek
    const kek = Config.sectionGet('keks', info.kekId, undefined);
    if (kek === undefined) {
      console.error("ERROR - Couldn't find kek", info.kekId, 'in keks section');
      process.exit(1);
    }

    // Decrypt the dek
    let encKey;
    if (info.dekEncoding === 'aes-256-gcm') {
      encKey = ArkimeUtil.decryptDEKWithGCM(kek, Buffer.from(info.dek, 'hex'),
        Buffer.from(info.dekSalt, 'hex'), Buffer.from(info.dekIv, 'hex'), Buffer.from(info.dekTag, 'hex'));
    } else {
      const kdecipher = ArkimeUtil.createDecipherAES192NoIV(kek);
      encKey = Buffer.concat([kdecipher.update(Buffer.from(info.dek, 'hex')), kdecipher.final()]);
    }

    const r = fs.createReadStream(process.argv[2]);

    if (info.encoding === 'aes-256-ctr') {
      // Setup IV
      const iv = Buffer.alloc(16);
      Buffer.from(info.iv, 'hex').copy(iv);

      // Setup streams
      const d = cryptoLib.createDecipheriv(info.encoding, encKey, iv);
      d.on('end', () => {
        process.exit();
      });

      // Do it
      r.pipe(d).pipe(process.stdout);
    } else if (info.encoding === 'xor-2048') {
      let pos = 0;
      r.on('data', (chunk) => {
        for (let i = 0; i < chunk.length; i++, pos++) {
          chunk[i] ^= encKey[pos % 256];
        }
        process.stdout.write(chunk);
      });
      r.on('end', () => {
        process.exit();
      });
    } else {
      console.log('Unknown encoding', info.encoding);
      process.exit(1);
    }
  } catch (err) {
    console.error('ES Error', err);
    process.exit(1);
  }
}

if (process.argv.length < 3) {
  console.log('Missing full path filename');
  process.exit(1);
}

async function premain () {
  await Config.initialize();

  const escInfo = ArkimeConfig.sessionsEsUrls();
  await Db.initialize({
    host: escInfo,
    prefix: ArkimeConfig.sessionsDbPrefix(),
    clusterPrefix: ArkimeConfig.dbPrefix(),
    queryExtraIndices: Config.getArray('queryExtraIndices', ''),
    esClientKey: Config.get('esClientKey', null),
    esClientCert: Config.get('esClientCert', null),
    esClientKeyPass: Config.get('esClientKeyPass', null),
    insecure: ArkimeConfig.insecure,
    usersHost: ArkimeConfig.usersDbUrls(),
    usersFallbackHost: ArkimeConfig.dbUrls(),
    usersPrefix: ArkimeConfig.usersPrefix(),
    esApiKey: Config.get('elasticsearchAPIKey', null),
    usersEsApiKey: Config.get('usersElasticsearchAPIKey', null),
    esBasicAuth: Config.get('elasticsearchBasicAuth', null),
    usersEsBasicAuth: Config.get('usersElasticsearchBasicAuth', null),
    noUsersCheck: true
  });
  main();
}

premain();
