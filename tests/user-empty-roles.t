# Users and roles saved with an empty role must still load. Uses a small node
# runner and a fake OpenSearch, so this needs no cluster.
#
# Copyright Andy Wick
#
# SPDX-License-Identifier: Apache-2.0

use Test::More tests => 5;
use strict;

my $runner = "/tmp/arkime-user-empty-roles-$$.js";
END { unlink $runner if $runner; }

open(my $rf, '>', $runner) or die "can't write $runner";
print $rf <<'JS';
const http = require('http');
const path = require('path');
const common = path.resolve(process.argv[2]);
const ArkimeConfig = require(path.join(common, 'arkimeConfig'));
const User = require(path.join(common, 'user'));

ArkimeConfig.getSection = () => undefined;
ArkimeConfig.get = ArkimeConfig.getBool = ArkimeConfig.getArray = (k, d) => d;

const docs = {
  'role:direct': { userId: 'role:direct', enabled: true, roles: [''] },
  'role:ok': { userId: 'role:ok', enabled: true, roles: [] },
  user1: { userId: 'user1', enabled: true, roles: ['arkimeUser', '', 'role:direct', 'role:ok'] }
};

process.on('unhandledRejection', (e) => console.log('UNHANDLED', e.meta?.statusCode));

const srv = http.createServer((req, res) => {
  res.setHeader('content-type', 'application/json');
  if (!req.url.includes('/_doc/')) { return res.end('{"count":1,"indices":{}}'); }
  const id = decodeURIComponent(req.url.split('/_doc/')[1]);
  if (id === '') {
    console.log('EMPTY GET');
    res.statusCode = 405;
    return res.end('{"error":"Incorrect HTTP method","status":405}');
  }
  if (!docs[id]) {
    res.statusCode = 404;
    return res.end('{"found":false}');
  }
  res.end(JSON.stringify({ found: true, _source: docs[id] }));
});

srv.listen(0, '127.0.0.1', async () => {
  User.initialize({ node: [`http://127.0.0.1:${srv.address().port}`], prefix: 'arkime', noUsersCheck: true, requestTimeout: 5 });
  setTimeout(() => { console.log('TIMEOUT'); process.exit(1); }, 5000);
  for (const id of ['role:direct', 'user1']) {
    const user = await User.getUserCache(id);
    console.log('LOADED', id, [...await user.getRoles()].sort().join(','));
  }
  process.exit(0);
});
JS
close($rf);

my $out = `node $runner ../common 2>&1`;
is($? >> 8, 0, "users with an empty role finish loading") or diag $out;
like($out, qr/^LOADED role:direct $/m, "role with only an empty role has no roles");
like($out, qr/^LOADED user1 arkimeUser,role:direct,role:ok$/m, "the other roles are kept");
unlike($out, qr/EMPTY GET/, "empty role isn't looked up");
unlike($out, qr/UNHANDLED/, "no unhandled rejection");
