/******************************************************************************/
/* wise.js -- wiseService viewer plugin
 *
 * Copyright 2012-2014 AOL Inc. All rights reserved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */
'use strict';

const http = require('http');
const https = require('https');

exports.init = function (Config, emitter) {
  let baseURL = Config.get('wiseURL', undefined);
  if (baseURL === undefined) {
    baseURL = 'http://' + Config.get('wiseHost', '127.0.0.1') + ':' + Config.get('wisePort', 8081);
  }
  if (baseURL.endsWith('/')) {
    baseURL = baseURL.slice(0, -1);
  }

  const client = baseURL.startsWith('https') ? https : http;

  emitter.on('makeSessionDetail', function (cb) {
    const url = baseURL + '/views';
    const req = client.request(url, function (res) {
      let body = '';
      res.on('data', function (chunk) {
        body += chunk;
      });
      res.on('end', function () {
        if (res.statusCode !== 200) {
          return cb(null, {});
        }
        try {
          return cb(null, JSON.parse(body));
        } catch (err) {
          console.log('WISE Session Detail ERROR', err);
          return cb(err, {});
        }
      });
    });
    req.on('error', function (err) {
      console.log('WISE Session Detail ERROR', err);
      return cb(err, {});
    });
    req.end();
  });

  emitter.on('makeRightClick', function (cb) {
    const url = baseURL + '/valueActions';
    const req = client.request(url, function (res) {
      let body = '';
      res.on('data', function (chunk) {
        body += chunk;
      });
      res.on('end', function () {
        if (res.statusCode !== 200) {
          return cb(null, {});
        }
        try {
          return cb(null, JSON.parse(body));
        } catch (err) {
          console.log('WISE Right Click ERROR', err);
          return cb(err, {});
        }
      });
    });
    req.on('error', function (err) {
      console.log('WISE Right Click ERROR', err);
      return cb(err, {});
    });
    req.end();
  });

  // the names and help of WISE's fields in each language (see viewer/fieldI18n.js)
  emitter.on('makeFieldI18n', function (cb) {
    const req = client.request(baseURL + '/i18n', function (res) {
      let body = '';
      res.on('data', function (chunk) {
        body += chunk;
      });
      res.on('end', function () {
        if (res.statusCode !== 200) {
          return cb(null, {});
        }
        try {
          return cb(null, JSON.parse(body));
        } catch (err) {
          console.log('WISE Field I18n ERROR', err);
          return cb(err, {});
        }
      });
    });
    req.on('error', function (err) {
      console.log('WISE Field I18n ERROR', err);
      return cb(err, {});
    });
    req.end();
  });

  emitter.on('makeFieldActions', function (cb) {
    const url = baseURL + '/fieldActions';
    const req = client.request(url, function (res) {
      let body = '';
      res.on('data', function (chunk) {
        body += chunk;
      });
      res.on('end', function () {
        if (res.statusCode !== 200) {
          return cb(null, {});
        }
        try {
          return cb(null, JSON.parse(body));
        } catch (err) {
          console.log('WISE Field Actions ERROR', err);
          return cb(err, {});
        }
      });
    });
    req.on('error', function (err) {
      console.log('WISE Field Actions ERROR', err);
      return cb(err, {});
    });
    req.end();
  });
};
