# arkstore

Arkime's own sessions database for a single host, written in C. Sessions go in a column store on the host's disk
instead of OpenSearch/Elasticsearch. The cluster db (files, stats, fields, hunts and so on) stays where `dbUrl` points.
With `sqlite://` there too, Arkime runs on one machine with no OpenSearch/Elasticsearch at all.

* `arkstore.so`: a capture `rootPlugins` writer for `arkstore://` sessions
* `arkstore.js` and `arkstore.sessions.js`: the viewer's, multies', esProxy's, Cont3xt's and WISE's `arkstore://`
  sessions, loaded the first time an `arkstore://` url is used, no `dbPlugins` needed
* `arkstore.node`: the library for node, `arkstoretool`: the library from the command line
* `migrate.js`: moves sessions between OpenSearch/Elasticsearch and arkstore, and the cluster and users dbs between any
  two dbs, see [Moving to and from OpenSearch/Elasticsearch](#moving-to-and-from-opensearchelasticsearch)

## Is it for you

arkstore is for one host that runs capture and the viewer together, such as a small site or a sensor with no cluster to
send to. It has no replicas, no shards across machines and no snapshots: one disk holds everything, and losing it loses
the sessions. Run OpenSearch/Elasticsearch when you need more than one host, high availability, or more than one
capture writing the same sessions.

* Capture, the viewer, arkstoretool, and a Cont3xt or WISE that searches the sessions must be on the same host, using a
  local disk. Not NFS or other network storage, which doesn't give SQLite's locking or mmap what they need.
* Several viewers, multies and arkstoretool can read while capture writes: SQLite's locking keeps them in step.

What we measured, on real traffic (one sensor, 30.2M sessions over 114 days) and on synthetic data:

| | OpenSearch/Elasticsearch | arkstore |
|---|---|---|
| Disk, 30.2M real sessions | 23.2 GB | 3.7 GB, about 1/6 |
| Disk, 11M synthetic sessions | 9.2 GB | 1.6 GB, about 1/6 |
| Bytes a session | 770-830 | 120-155 |
| 69 system dashboards, first load | 28 s | 33 s |
| 69 system dashboards, each reloaded right away | 8 s | 12 s |
| 69 system dashboards, reloaded after all the others | 30 s | 14 s |
| Memory after searching | 9.8 GB | 2.2 GB |

The dashboard times are the total for all 69, over every session of a 16 core, 28 GB machine that was capturing: 31.2M over
117 days, the range's end moving and new sessions arriving between loads. Elasticsearch had an 8 GB heap and its default
request cache, 1% of the heap, which can't hold all 69 dashboards at once. It had been running for hours, so its first load
isn't a cold start. arkstore had the default 2 GB of caches. Memory is anonymous memory, so not the page cache.

* **Disk**: about a sixth of what OpenSearch/Elasticsearch uses for the same sessions. Each field is kept once, as
  dictionary codes under zstd, with no `_source` copy and no separate postings and doc values.
* **Ingest**: loading runs at about 30,000 sessions a second on one process with merges, and the migration from
  Elasticsearch at about 21,000. We think one capture writing up to about 5,000 sessions a second is fine, but haven't
  run that rate for days; at that rate check `arkstoreMergeRows` against your memory (see below).
* **Size against memory**: memory follows the caches below, not the size of the store. A year of the sensor above (120M
  sessions, 15 GB of arkstore) ran every system dashboard twice with the viewer held to 4 GB, peaking at 2.7 GB, which
  leaves an 8 GB machine room for capture and the page cache: a store about twice the machine's memory. Bigger stores should work the same way but are untested, and
  searches over all of a big store read a lot of disk cold: tens of seconds for the heaviest dashboards on a year.

## Using it

```
sessionsDbUrl=arkstore:///opt/arkime/arkstore
dbUrl=sqlite:///opt/arkime/db/arkime.sqlite
usersDbUrl=sqlite:///opt/arkime/db/arkime.sqlite
rootPlugins=arkstore.so
```

The url names a local directory. `dbUrl` and `usersDbUrl` can be any cluster and users db, the `sqlite://` ones above
keep everything on the one host.

Capture's settings:

| Setting | Default | |
|---|---|---|
| `arkstoreFlushSeconds` | 2 | Seconds capture buffers sessions before writing a segment |
| `arkstoreFlushDocs` | 100000 | Sessions that write a segment before the time is up |
| `arkstoreMergeSeconds` | 30 | Seconds between merges of an index's small segments |
| `arkstoreMergeRows` | a quarter of memory | Merged segments stop growing at this many sessions |

The default is one session for every 4.5 KB in a quarter of the memory the process may use, a cgroup limit where there
is one and the machine's memory otherwise, between 100,000 and 2,000,000 sessions. The line logged when the store opens
gives the number it picked. A merge holds one column of its sessions in memory at a time, 0.5 KB a session in our tests
(360 MB for 800,000), so about 1 GB at 2,000,000. A field with long or many values in every session takes more.

A merge doesn't write a big segment again for a few new sessions: it waits until the segments beside it have a quarter
of its sessions, so the day being written has a few segments, each several times smaller than the last. An index nothing
was written to for an hour is merged whole. In a test of an hour's sessions beside a segment of 40,000, merges wrote 22 MB
instead of 1.1 GB. `arkstoretool merge` always merges whole.

Set `arkstoreMergeRows` yourself where you want less than that, or more than the 2,000,000 the automatic figure stops at;
set by hand it takes 10,000 to 100,000,000.

`rotateIndex` can be `daily`, `weekly` or `monthly`, capture won't start with an hourly one: merges already keep segments
small, so hourly indices would only be more for each search to open. Hourly indices already in the store, or copied to
it from OpenSearch/Elasticsearch, are still searched and expired. `daily` is the best choice for most: a merge that
takes the current index's biggest segment writes it again and the viewer then counts it again, and a day's is smaller
than a month's.

The viewer's settings:

| Setting | Default | |
|---|---|---|
| `arkstoreSearchThreads` | cores - 2 | Searches run at once |
| `arkstoreLoadThreads` | cores - 2, at most 8 | Threads one search spreads its segments over |
| `arkstoreCacheMB` | 2048 | Memory for all of the caches below together, at least 64 |
| `arkstoreRefreshInterval` | 60 | Seconds a search may lag capture's writes, like an index's `refresh_interval` |
| `arkstoreExpireDays` | 365 | Each viewer deletes, once an hour, the sessions indices whose newest session is older than this, -1 keeps them all |

`arkstoreCacheMB` is split between:

| Cache | Share | |
|---|---|---|
| Columns | 1/2 | Decompressed columns, the least recently used dropped past it |
| Segments | 3/16 | What each segment adds to a dashboard's aggregations, so a long time range loaded again only works out the new sessions |
| Answers | 1/8 | Whole answers, by request and the segments read |
| Dictionaries | 1/8 | Fields' dictionaries merged across segments, for terms |
| Filters | 1/16 | Each segment's matching rows for recent query terms |

One aggregation takes at most a quarter of the segments' share, so a list of millions of ip:ports or uris doesn't push out
every other widget's. For the segments over a day old only the top 16,384 or so values of such a list are kept, and a
search that can't be sure of its top values from those is worked out from all of them.

Searches run together while the columns they read fit in the columns' share, and the others wait their turn. Columns no
running search is using are dropped first to make room. One that reads more than that runs alone and lets each segment's
columns go as it finishes with it.

It isn't a limit on the viewer's memory, searches use more while they run. Each viewer, multies included, has its own
caches. With glibc, arkstore sets malloc's `MALLOC_ARENA_MAX` to 2 and `MALLOC_MMAP_THRESHOLD_` and
`MALLOC_TRIM_THRESHOLD_` to 262144, so the memory of big searches goes back to the system. One set in the viewer's
environment is used instead.

### Stats page

The viewer's Stats page gets three tabs for the sessions db:

* AS Stats has the size on disk and the free space, the viewer's memory, the searches running, queued and waiting
  for memory, and for each cache how full it is, its hit rate and evictions. A cache that is full and evicting with a
  poor hit rate is the sign that a bigger `arkstoreCacheMB` may help.
* AS Indices has the sessions, segments, size, cached memory and time range of each index. A dbAdmin with data
  removal privileges can drop one. An index that can't be read is listed with its error.
* AS Queries has the running and queued searches, which a dbAdmin can kill.

The memory, searches and caches are those of the viewer you are using. Capture's writes and merges are in its own process
and not in the queries, an index whose segments keep growing in number is one merges aren't keeping up with. The tabs
aren't available through multies.

### Cont3xt and WISE

Cont3xt's `arkime` integration and WISE's `elasticsearch` source search the sessions when their section has the viewer's
`sessionsDbUrl`:

```
[arkime:arkime]
sessionsDbUrl=arkstore:///opt/arkime/arkstore
arkimeUrl=https://arkime.example.com
```

```
[elasticsearch:hosts]
type=ip
tags=seen
sessionsDbUrl=arkstore:///opt/arkime/arkstore
esQueryField=source.ip
esResultField=http.host
fields=field:host.http;shortcut:http.host
```

Add `prefix` when it isn't `arkime_`. They only read the store and never make the directory, one started before capture
first runs finds it once it's there. They have to run as a user in capture's group, see [Permissions](#permissions). They
take the viewer's cache and thread settings in `[cont3xt]` and `[wiseService]`, with an `arkstoreCacheMB` of 256 by
default.

### Expiring old sessions

Once an hour each viewer deletes the sessions indices whose newest session is older than `arkstoreExpireDays`,
365 by default, which `db.pl expire` does for OpenSearch/Elasticsearch from cron. `arkstoreExpireDays=-1` keeps them all.
An index is kept until its newest session is that old, so a daily index is kept at least through its whole day, and a
monthly one through its month.
It doesn't need `cronQueries`, and viewers sharing a directory can all do it. Only the viewer's own `prefix` is expired. `arkstoretool expire` does the same by hand, for the days given:

```bash
/opt/arkime/bin/arkstoretool /opt/arkime/arkstore expire 90
```

`--dry-run` after the days lists what it would delete. `arkstoretool <dir> delete <index>` deletes one.

### Backups

There are none built in, and no replicas: a failed disk loses the sessions. Export them while capture and the viewer
run, each index read as it was when its export started:

```bash
/opt/arkime/bin/arkstoretool /opt/arkime/arkstore export --tokens > /backup/arkstore-sessions.ndjson
```

`--tokens` keeps the `*Tokens` fields, which `load` needs back; name indices after `--tokens` to export only those.
Restore into an empty directory, or one without those indices:

```bash
/opt/arkime/bin/arkstoretool /opt/arkime/arkstore load --merge 1000000 /backup/arkstore-sessions.ndjson
```

The export includes the viewer's tags, hunts and deletes. Back up the SQLite cluster and users dbs too, with
`sqlite3 /opt/arkime/db/arkime.sqlite ".backup /backup/arkime.sqlite"`. Copying the arkstore directory also works when
capture and the viewer are stopped. `migrate.js` below copies to an OpenSearch/Elasticsearch, another kind of backup.

## Layout

Each ES index, `<prefix>sessions3-<period>`, is a directory, and deleting an index is deleting its directory. In each one:

* `catalog.sqlite` (WAL): the live segments, the viewer's changes and the files waiting to be removed. SQLite's locking
  lets capture, the viewer and arkstoretool use an index at once.
* `*.seg`: immutable segments. A segment holds each field as a sorted, zstd compressed dictionary, plus bit-packed
  codes for its rows, which are in lastPacket order. Queries run on the dictionaries first, then on the codes.

Tags, hunts, detections, updates and deletes from the viewer go into the catalog's overlay table, keyed by session id. A
query rechecks the overlaid sessions. Merges keep the overlay as it is. Adding a tag a session already has changes
nothing and isn't stored, so tagging the same sessions again doesn't grow the overlay. Hunts and detections append
like they do in OpenSearch/Elasticsearch, so each run stores its row.

The overlay is for the fields the viewer changes, such as tags, hunt ids and detections, and some searches read the
segments' values without it:

* Filters, hits, `_source`, terms counts, cardinality, and sum, min, max, avg and value_count over all the hits use the
  overlaid values.
* Histograms, sorts, percentiles and the min and max under a terms bucket use the segments' values. A terms bucket's sum
  and count move with its sessions; its min and max don't shrink when a session leaves it.
* Setting or unsetting an object, such as `http`, changes that one field, not the fields under it.
* A session id that is in two segments, from loading the same sessions twice, is two hits until a merge takes both
  segments, an hour after the index's last write at the latest unless together they pass `arkstoreMergeRows`, and an
  update or delete changes the first one found. The merge keeps the copy written last, judged by the
  segments' write times, so in a rare arrangement (an older copy merged with a newer segment of other sessions before
  meeting the newer copy) it keeps the older one.

Regexps match the whole value, like Lucene's. One made of only literals and `.*`, such as `.*admin.*login`, is matched
without the regexp engine and costs one pass over the value. Others run with a backtracking limit, and a value past it
is matched again by PCRE's DFA, which doesn't backtrack, so a regexp costs at most about its length times the value's,
as a Lucene automaton does. Only a back reference, which Lucene doesn't have, can't go to the DFA: a search where a
value takes too much backtracking for one fails with "regexp is too costly". A value that isn't
valid UTF-8, which capture can write from the wire, is matched as bytes, so there `.` is one byte, not one character.

A search or export of hits sorted by time, or not sorted, can page through any number of sessions. Sorted by any other
field it pages with from and size, which stop at 2,000,000 sessions: past that it fails with a result window error.

A sorted page starts with the segments whose highest or lowest value is best, and leaves out those that can't have a
session on it, so the newest sessions of a year come from its last day. A time's or a number's highest and lowest are
kept with the segment. Sorted by text or an ip, it reads each segment's sorted values to find them, but only the
sessions of the segments that can be on the page. The sessions of a page are then read a few segments at a time, as many
as decompress to half of the column cache, so whole sessions from all over a year are read one segment at a time.

SPIGraph's search for each value it graphs is answered together with the others, up to 100 at a time: each segment's
columns are read once for all of them, and the Queries tab shows one search. What each segment adds is kept for each
value, as if it was searched alone.

A table with another under it, a dashboard's conversations or its nested pie and treemap charts, is answered from the top
down: its top values first, then what is under each of the ones shown. What each segment adds is kept for each of those
values, so a value new to the list is the only one worked out again. That is for counts, sums, averages, minimums and
maximums, with up to 1,024 values that have others under them. Unique counts inside one aren't kept.

For a percentile, what each segment adds is how many sessions have each value of the field, so the answer stays exact.
That is kept for the whole search, for each value a table or box plot looks at, and for each bucket of a graph. In a graph
whose buckets have fewer than 4,096 sessions on average, as one by the minute can, most sessions have a value of their own
and they are counted again instead. Percentiles of a field with several values a session aren't kept. They take more of the
segment cache than most, so they only use room that's free or that nothing has used for 10 minutes.

Each compressed block carries a checksum. A damaged block is logged once and read as missing, and `arkstoretool <dir>
verify` checks every block, exiting 2 when one is damaged. Files a crash leaves behind are removed when an index is
next opened for writing.

### Limits

A sensor, or anyone who can send it traffic, decides much of what a session holds, so one doc, search or update is
bounded, mostly at OpenSearch's own defaults:

* A session with more than 10,000 fields, 262,144 values or an array of more than 65,536 isn't stored, the rest of its
  bulk is. esProxy's tee drops a session over 16 MB, and a sensor can't define a field whose db name is `_id`, `node`,
  `firstPacket`, `lastPacket`, `index` or starts with `_`.
* A regexp, wildcard, or a prefix on a field that isn't a keyword, longer than 1,000 characters is refused, like
  OpenSearch's `index.max_regex_length`; a run of `*` in a wildcard counts as one.
* A match with more than 1,024 words, a list (`==` a list, or a shortcut) of more than 65,536 values, and a `_source`
  with more than 1,024 patterns or one longer than 1,000 characters are refused.
* An update adds or removes at most 1,000 values in one op, and 64 ops, and a field it adds to can't pass 10,000 values,
  so tagging more than 1,000 tags at once, or a session that already has 10,000, fails.

### Permissions

Like capture's PCAP, directories are made 0770 and files 0660, less the umask: capture's group, which the viewer has to
be in, reads and writes, other accounts can't. A store made by an Arkime build from before #4611 keeps the modes it was made with,
`chmod -R o-rwx /opt/arkime/arkstore` takes other accounts off it. A `catalog.sqlite` that is a symlink is refused.

## Building

`easybutton-build.sh` builds it, and the top-level `make install` builds and installs it with the rest of Arkime, so
the packages have it. By hand, after `./configure`, from the top of the tree:

```bash
make -C arkstore
```

```bash
make -C arkstore install
```

`install` puts `arkstore.so` in `<prefix>/plugins`, `arkstoretool` in `<prefix>/bin`, `arkstore.js`,
`arkstore.sessions.js` and `arkstore.node` in `<prefix>/common` and `migrate.js` in `<prefix>/db`, leaving
`<prefix>/arkstore` free for the sessions themselves. It removes the files earlier snapshots put in `<prefix>/arkstore`.
The build needs glib, zstd and SQLite 3.22 or later as found by `./configure`, and node's headers for
`arkstore.node` (`NODE=/path/to/node` picks the node). Each file is built under a temporary name and renamed, so a running
capture or viewer keeps the one it loaded. `make -f Makefile.standalone` builds the library, `arkstoretool` and `arkstore.node` without configure.

## Moving to and from OpenSearch/Elasticsearch

`migrate.js` copies one kind of data at a time and only reads its source, a SQLite one is opened read only and must
already be there. Run it with the node Arkime uses, from
`<prefix>/db` or this directory. A sessions index already in the target with as many sessions as the source is skipped,
except the two newest, which `--check-days n` sets: a session deleted in the source, or one in arkstore twice before a
merge, can make the counts agree while one is missing. One whose count differs, and those newest, get only the sessions
it's missing, found by id, so a stopped run picks up where it left off, running
it again copies only the new sessions, and tags, hunts and deletes made in arkstore stay (a session deleted there isn't
brought back). `--replace` deletes the index and copies it again instead. Changes made in OpenSearch/Elasticsearch to
sessions already copied don't come across, only `--replace` picks them up. Index names lose the `-shrink` and `-reindex` that `db.pl` leaves on
OpenSearch/Elasticsearch names; when a day and its copy are both there, as while `db.pl` shrinks it, the day is copied.
Going back, a day already there under such a name counts as that day. arkstore doesn't take those names itself. A source it
can't read, or without the `files` or `users` the prefix should give it, stops the run with an error instead of
copying nothing.

To arkstore and SQLite, with OpenSearch/Elasticsearch at `https://es:9200` and the default `arkime_` prefix:

```bash
node migrate.js sessions https://es:9200 arkstore:///opt/arkime/arkstore
```

```bash
node migrate.js cluster https://es:9200 sqlite:///opt/arkime/db/arkime.sqlite
```

```bash
node migrate.js users https://es:9200 sqlite:///opt/arkime/db/arkime.sqlite
```

Back to OpenSearch/Elasticsearch, after `db.pl https://es:9200 init` there:

```bash
node migrate.js sessions arkstore:///opt/arkime/arkstore https://es:9200
```

```bash
node migrate.js cluster sqlite:///opt/arkime/db/arkime.sqlite https://es:9200
```

```bash
node migrate.js users sqlite:///opt/arkime/db/arkime.sqlite https://es:9200
```

`--prefix` and `--to-prefix` set the prefixes, `--indices 'sessions3-2612*'` picks indices (a comma list, `*` only), `--parallel n` copies n
indices at once, `--dry-run` lists what would be copied and writes nothing, not even a target that isn't there yet.
OpenSearch/Elasticsearch auth is `--apikey-file file` or `--basic-file file` (the file's first line), or
`ARKIME_ES_APIKEY` or `ARKIME_ES_BASIC` (user:pass) in the environment. `--apikey`, `--basic user:pass` and `user:pass@`
in the url work too, but other accounts on the host can see a command line. `--insecure` or `--ca file` are for
OpenSearch/Elasticsearch's TLS; a `postgres://` url is verified whatever `--insecure` says, its `sslmode` sets that. `cluster` and `users` go between
any two of OpenSearch/Elasticsearch, `sqlite://` and `postgres://`; `cluster` also moves each node's file number
sequence forward, so capture doesn't reuse a file number, and copies the tagger plugin's files (the unprefixed
`tagger` index in OpenSearch/Elasticsearch). `users` includes Parliament's settings and issues. Cont3xt's db, its
links, views, history and overviews, isn't copied: it has its own `dbUrl` and stays where it is. `*Tokens` fields are left out going to
OpenSearch/Elasticsearch, which makes them with `copy_to`, and added going to arkstore, like the tee below.

To move without a gap while capture keeps running, tee the new sessions while the old indices are copied:

1. Point capture at esProxy, if it isn't already, and give esProxy a `[tee]` section:
   ```
   [tee]
   sessionsDbUrl=arkstore:///opt/arkime/arkstore
   ```
   Every session capture bulks to OpenSearch/Elasticsearch is also written to arkstore, and hunt updates follow it.
2. Copy the days before the tee started with `migrate.js sessions`, using `--indices` to skip today's, which the tee
   is filling. A day arkstore already has gets only the sessions it's missing, so running it again for today fills in
   anything the tee dropped (esProxy stopped, its queue full): the tee keeps the session ids, so they match.
3. Copy the cluster and users dbs, then switch capture and the viewer to the new urls.

The tee runs in esProxy's node process and writes through `arkstore.node`. It takes the capture settings above from
`[tee]`: it buffers `arkstoreFlushSeconds` of sessions before writing a segment and merges like capture, so give esProxy
the memory `arkstoreMergeRows` needs. A failed write is kept and tried again, and esProxy writes what it holds when it is
stopped with SIGTERM or SIGINT. The tee takes the ip fields' types from OpenSearch/Elasticsearch's fields.

`sessionsDbUrl` in `[tee]` can list several sessions dbs with `;` between them, such as
`clickhouse://localhost:8123/arkime;arkstore:///opt/arkime/arkstore`, to keep another sessions db filled while
trying arkstore. A comma is still several nodes of one db. The other `[tee]` settings are shared, each db using the
ones for its kind. Each db has its own queue: one that is slow or down doesn't hold up the others, and its log lines
name it. A db that can't be written when esProxy starts is logged and retried; one that can't be opened at all stops esProxy.

## arkstoretool

```
arkstoretool <dir> load [--types fields.ndjson] [--flush docs] [--merge maxRows] [--rename from:to] files...
arkstoretool <dir> export [--rename from:to] [--tokens] [index...]
arkstoretool <dir> merge [maxRows] [index]
arkstoretool <dir> indices
arkstoretool <dir> info <index>
arkstoretool <dir> verify
arkstoretool <dir> search <json|@file> [repeat]
arkstoretool <dir> update <json>
arkstoretool <dir> delete <index>
arkstoretool <dir> expire <days> [--dry-run]
```

`export` writes indices as OpenSearch/Elasticsearch bulk ndjson, the viewer's tags and deletes applied, without the
`*Tokens` fields unless `--tokens`, and fails for an index that isn't there. `verify` reads every compressed block and checks its checksum, exiting 2 when a
segment is damaged.

`search` takes the request `arkstore.sessions.js` sends: `indices`, a `query` tree from `common/esQuery.js`, `sort`, `from`,
`size`, `_source` and ES `aggs`. For timing, `ARKSTORE_NOCACHE=1` turns off the answer cache, `ARKSTORE_NOFILTER=1` the
filter cache and `ARKSTORE_NOSEGCACHE=1` the segment cache.

## Testing

With no OpenSearch/Elasticsearch, sessions in arkstore and the cluster, users and cont3xt dbs in SQLite, as CI's arkstore
box runs it:

```bash
make -C arkstore
```

```bash
cd tests && ./tests_arkstore.sh --viewer
```

`ARKSTORE_TEST_DIR` sets where the arkstore directory and SQLite files go, `/tmp/arkstore-tests` by default. A `--viewer` run empties it. The script only uses a directory it made or found empty (it marks it with a `.arkstore-tests` file) and refuses any other.

With OpenSearch/Elasticsearch for everything but the sessions, which also runs esProxy's tee into arkstore:

```bash
cd tests && ARKIME_test__sessionsDbUrl=arkstore:///tmp/arkstore-tests ARKIME_testuser__sessionsDbUrl=arkstore:///tmp/arkstore-tests \
  ARKIME_default__rootPlugins=arkstore.so ARKIME_default__pluginsDir="plugins;../tests/plugins;../capture/plugins;../arkstore" \
  ARKIME_default__arkstoreRefreshInterval=0 ARKIME_TEST_SESSIONS_HELPER=../arkstore/testSessions.mjs ./tests.pl --viewer
```

The arkstore directory must start empty.
