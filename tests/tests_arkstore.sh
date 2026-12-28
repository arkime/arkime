#!/bin/sh
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Run the test suite on one host with no OpenSearch/Elasticsearch: sessions in arkstore, the cluster db, users and
# cont3xt in SQLite. arkstore must be built first, make -C ../arkstore. Nothing may answer on 127.0.0.1:9200.
# Usage: ./tests_arkstore.sh --viewer
# ARKSTORE_TEST_DIR holds the arkstore directory and the SQLite files, /tmp/arkstore-tests by default. A --viewer run starts
# them empty. The script only uses a directory it made or found empty, which it marks with a .arkstore-tests file, and
# refuses any other, so it never empties a directory that isn't its own.

cd "$(dirname "$0")" || exit 1

DIR=${ARKSTORE_TEST_DIR:-/tmp/arkstore-tests}
D=$DIR/sessions
SQL=sqlite://$DIR

if [ -e "$DIR" ] && [ ! -f "$DIR/.arkstore-tests" ]; then
  if [ ! -d "$DIR" ] || [ -n "$(ls -A "$DIR")" ]; then
    echo "ERROR - $DIR wasn't made by $0, not using it. Remove it or set ARKSTORE_TEST_DIR to a new directory." >&2
    exit 1
  fi
fi

case " $* " in
  *" --viewer "*) /bin/rm -rf "$DIR" ;;
esac
if [ ! -e "$DIR" ]; then
  mkdir "$DIR" || exit 1
fi
touch "$DIR/.arkstore-tests" || exit 1

export ARKIME_TEST_NOES=1
export ARKIME_default__elasticsearch=
export ARKIME_default__sessionsDbUrl="arkstore://$D"
export ARKIME_test__sessionsDbUrl="arkstore://$D"
export ARKIME_testuser__sessionsDbUrl="arkstore://$D"
export ARKIME_default__dbUrl="$SQL/cluster.sqlite"
export ARKIME_cont3xt__dbUrl="$SQL/cont3xt.sqlite"
export ARKIME_default__rootPlugins=arkstore.so
export ARKIME_default__pluginsDir="plugins;../tests/plugins;../capture/plugins;../arkstore"
# the tests check right after capture writes, a search may not lag it
export ARKIME_default__arkstoreRefreshInterval=0
export ARKIME_cont3xt__arkstoreRefreshInterval=0
export ARKIME_wiseService__arkstoreRefreshInterval=0
export ARKIME_TEST_SESSIONS_HELPER=../arkstore/testSessions.mjs
export USERSELASTICSEARCH="$SQL/users.sqlite"
# The multi viewer reads everything through multies, which sends each cluster to these
export ARKIME_all__sessionsDbUrl=http://127.0.0.1:8200
export ARKIME_all__dbUrl=http://127.0.0.1:8200
for section in test2 test3 test4 test5 all testmulties; do
  export "ARKIME_${section}__usersElasticsearch=$SQL/users.sqlite"
done

# a port nothing listens on, so anything still using OpenSearch/Elasticsearch fails
exec ./tests.pl --elasticsearch http://127.0.0.1:9299 "$@"
