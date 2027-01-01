/******************************************************************************/
/* addUser.js -- Create a new user in the database
 *
 * addUser.js [<config options>] <user id> <user friendly name> <password|-> [<options>]
 *
 * Copyright 2012-2016 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

'use strict';
const Config = require('./config.js');
const Db = require('./db.js');
require('./portalUsers.js'); // usersDbUrl=portal://
const cryptoLib = require('crypto');
const readline = require('readline');
const Auth = require('../common/auth');
const User = require('../common/user');
const ArkimeConfig = require('../common/arkimeConfig');

function help (msg) {
  if (msg) {
    console.log(`${msg}\n`);
  }
  console.log('addUser.js [<config options>] <user id> <user friendly name> <password|-> [<options>]');
  console.log('');
  console.log('  Use - as password to be prompted (avoids password in process list)');
  console.log('');
  console.log('Options:');
  console.log('  --admin                   Has admin privileges');
  console.log('  --apionly                 Can only use api, not web pages');
  console.log('  --createOnly              Only create the user if it doesn\'t exist');
  console.log('  --disableCron             Cannot use periodic queries, the ones they own do not run');
  console.log('  --no-disableCron          Can use periodic queries');
  console.log('  --disablePcapDownload     The user can see the pcap but not download it');
  console.log('  --no-disablePcapDownload  The user can download the pcap');
  console.log('  --email                   Can do email searches');
  console.log('  --no-email                Cannot do email searches');
  console.log('  --expression <expr>       Forced user expression');
  console.log('  --hideDetections          Hide the detections page from this user');
  console.log('  --no-hideDetections       Show the detections page to this user');
  console.log('  --hideFeatherprint        Hide the featherprint page from this user');
  console.log('  --no-hideFeatherprint     Show the featherprint page to this user');
  console.log('  --hideFiles               Hide the files page from this user');
  console.log('  --no-hideFiles            Show the files page to this user');
  console.log('  --hidePcap                Hide the pcap from this user, only metadata is shown');
  console.log('  --no-hidePcap             Show the pcap to this user');
  console.log('  --hideStats               Hide the stats page from this user');
  console.log('  --no-hideStats            Show the stats page to this user');
  console.log('  --packetSearch            Can create a packet search job (hunt)');
  console.log('  --no-packetSearch         Cannot create a packet search job (hunt)');
  console.log('  --remove                  Can remove data (scrub, delete tags)');
  console.log('  --no-remove               Cannot remove data (scrub, delete tags)');
  console.log('  --roles <roles>           Comma separated list of roles, "" for none');
  console.log('  --timeLimit <hours>       Max time limit for searches in hours');
  console.log('  --webauth                 Can auth using the web auth header or password');
  console.log('  --webauthonly             Can auth using the web auth header only, password ignored');
  console.log();
  console.log('Config Options:');
  console.log('  -c, --config <file|url>   Where to fetch the config file from');
  console.log('  --insecure                Disable certificate verification for https calls');
  console.log('  -n <node name>            Node name section to use in config file');

  process.exit(msg ? 1 : 0);
}

function main () {
  if (process.argv[2].length < 2) {
    help('userId must be set');
  }

  if (process.argv[4] === '-') {
    const rl = readline.createInterface({ input: process.stdin, output: process.stdout });
    rl._writeToOutput = (s) => { if (s === 'Password: ') { process.stdout.write(s); } };
    rl.question('Password: ', (password) => {
      rl.close();
      console.log();
      mainWithPassword(password);
    });
  } else {
    mainWithPassword(process.argv[4]);
  }
}

function mainWithPassword (password) {
  const nuser = {
    userId: process.argv[2],
    userName: process.argv[3],
    passStore: Auth.pass2store(process.argv[2], password),
    enabled: true,
    webEnabled: true,
    headerAuthEnabled: false,
    emailSearch: false,
    removeEnabled: false,
    packetSearch: false,
    welcomeMsgNum: 0,
    settings: {}
  };

  const roles = new Set();
  let rolesSet = false;
  for (let i = 5; i < process.argv.length; i++) {
    switch (process.argv[i]) {
    case '--admin':
      roles.add('superAdmin');
      break;

    case '--removeEnabled':
    case '--remove':
      nuser.removeEnabled = true;
      break;

    case '--no-remove':
      nuser.removeEnabled = false;
      break;

    case '--noweb':
    case '--apionly':
      nuser.webEnabled = false;
      break;

    case '--webauthonly':
      nuser.headerAuthEnabled = true;
      nuser.passStore = Auth.pass2store(process.argv[2], cryptoLib.randomBytes(48));
      break;

    case '--webauth':
      nuser.headerAuthEnabled = true;
      break;

    case '--email':
      nuser.emailSearch = true;
      break;

    case '--no-email':
      nuser.emailSearch = false;
      break;

    case '--expression':
      if (i + 1 >= process.argv.length) { help('Missing value for --expression'); }
      nuser.expression = process.argv[i + 1];
      i++;
      break;

    case '--packetSearch':
      nuser.packetSearch = true;
      break;

    case '--no-packetSearch':
      nuser.packetSearch = false;
      break;

    case '--createOnly':
      nuser._createOnly = true;
      break;

    case '--roles':
      if (i + 1 >= process.argv.length) { help('Missing value for --roles'); }
      rolesSet = true;
      process.argv[i + 1].split(',').map(r => r.trim()).filter(r => r).forEach(r => roles.add(r));
      i++;
      break;

    case '--hideDetections':
      nuser.hideDetections = true;
      break;

    case '--no-hideDetections':
      nuser.hideDetections = false;
      break;

    case '--hideFeatherprint':
      nuser.hideFeatherprint = true;
      break;

    case '--no-hideFeatherprint':
      nuser.hideFeatherprint = false;
      break;

    case '--hideFiles':
      nuser.hideFiles = true;
      break;

    case '--no-hideFiles':
      nuser.hideFiles = false;
      break;

    case '--hidePcap':
      nuser.hidePcap = true;
      break;

    case '--no-hidePcap':
      nuser.hidePcap = false;
      break;

    case '--hideStats':
      nuser.hideStats = true;
      break;

    case '--no-hideStats':
      nuser.hideStats = false;
      break;

    case '--disablePcapDownload':
      nuser.disablePcapDownload = true;
      break;

    case '--no-disablePcapDownload':
      nuser.disablePcapDownload = false;
      break;

    case '--disableCron':
      nuser.disableCron = true;
      break;

    case '--no-disableCron':
      nuser.disableCron = false;
      break;

    case '--timeLimit':
      if (i + 1 >= process.argv.length) { help('Missing value for --timeLimit'); }
      nuser.timeLimit = parseInt(process.argv[i + 1], 10);
      if (!Number.isFinite(nuser.timeLimit) || nuser.timeLimit < 0) {
        help(`--timeLimit must be a non-negative integer, got '${process.argv[i + 1]}'`);
      }
      i++;
      break;

    default:
      help(`Unknown option ${process.argv[i]}`);
    }
  }

  // --roles '' means no roles, only use the defaults when it wasn't given
  if (roles.size === 0 && !rolesSet) {
    roles.add('arkimeUser');
    roles.add('cont3xtUser');
    roles.add('parliamentUser');
    roles.add('wiseUser');
  }

  nuser.roles = [...roles];

  if (User.isReadOnly()) {
    console.log('ERROR - usersDbUrl=portal:// is read only, add the user on the viewer the packet portal goes to');
    process.exit(1);
  }

  User.setUser(process.argv[2], nuser, (err, info) => {
    if (err) {
      if (err?.meta?.body?.error?.type === 'version_conflict_engine_exception') {
        console.log('User already exists');
      } else {
        console.log('OpenSearch/Elasticsearch error', JSON.stringify(err, null, 2));
      }
    } else {
      console.log('Added');
    }
    if (Config.nodeName() !== 'cont3xt') {
      Db.close();
    }
  });
}

if (process.argv.length < 5) {
  help();
}

async function premain () {
  await Config.initialize({ initAuth: true });

  if (Config.nodeName() === 'cont3xt') {
    const usersEs = ArkimeConfig.usersDbUrls() ?? ArkimeConfig.dbUrls();
    User.initialize({
      insecure: ArkimeConfig.isInsecure([usersEs]),
      requestTimeout: Config.get('elasticsearchTimeout', 300),
      node: usersEs,
      caTrustFile: Config.get('caTrustFile'),
      clientKey: Config.get('esClientKey'),
      clientCert: Config.get('esClientCert'),
      clientKeyPass: Config.get('esClientKeyPass'),
      prefix: ArkimeConfig.usersPrefix(),
      apiKey: Config.get('usersElasticsearchAPIKey'),
      basicAuth: Config.get('usersElasticsearchBasicAuth', Config.get('elasticsearchBasicAuth')),
      noUsersCheck: true
    });
    main();
  } else {
    const escInfo = ArkimeConfig.sessionsEsUrls();
    await Db.initialize({
      host: escInfo,
      prefix: ArkimeConfig.sessionsDbPrefix(),
      clusterPrefix: ArkimeConfig.dbPrefix(),
      esClientKey: Config.get('esClientKey', null),
      esClientCert: Config.get('esClientCert', null),
      esClientKeyPass: Config.get('esClientKeyPass', null),
      insecure: ArkimeConfig.insecure,
      caTrustFile: Config.getFull(Config.nodeName(), 'caTrustFile'),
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
}
premain();
