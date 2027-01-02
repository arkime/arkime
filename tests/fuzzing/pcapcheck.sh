#!/bin/bash
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Run the fuzz corpus through a normal sanitized capture, which has the packet threads, pcap reading, main loop,
# yara and undefined behavior checks the fuzzer doesn't. Good to do before a release, takes about a minute.
# Built in a separate copy so the running fuzzers aren't touched.
# Usage: ./pcapcheck.sh [corpus dir ...]     (default corpus/)
# Everything is run twice, as is (raw) and with a vlan tag per input so inputs don't share sessions (vlan).
# Only crashes, leaks and sanitizer reports are looked for, the sessions aren't compared with anything.
# Exits 1 if any capture failed. Output in /dev/shm/arkpcap:
#   raw/NNN.pcap, vlan/NNN.pcap     the pcaps, NNN.txt has the first packet number of each input
#   raw/NNN.out, vlan/NNN.out       capture's log
#   raw/NNN.san.*, vlan/NNN.san.*   sanitizer reports
#   raw/NNN.err, vlan/NNN.err       stderr, which has all the sessions, only kept if capture failed
DIR=$(cd "$(dirname "$0")" && pwd) || exit 1
SRC=$(cd "$DIR/../.." && pwd)
COPY=~/arkpcap
export OUT=/dev/shm/arkpcap
JOBS=${JOBS:-12}
PCAPS=${PCAPS:-64}
[ $# -eq 0 ] && set -- "$DIR/corpus"
for d in "$@"; do
    [ -d "$d" ] || { echo "$d isn't a directory"; exit 1; }
done

echo "$(date) making pcaps"
/bin/rm -rf $OUT
mkdir -p $OUT
"$DIR/fuzz2pcap.pl" $OUT/raw $PCAPS "$@" || exit 1
"$DIR/fuzz2pcap.pl" -v $OUT/vlan $PCAPS "$@" || exit 1

echo "$(date) copying to $COPY"
mkdir -p $COPY
rsync -a --delete --exclude=node_modules --exclude=.git --exclude=/tests/fuzzing --exclude="tests/*.log" \
    --exclude="tests/perf.data*" "$SRC/" $COPY/ || [ $? -eq 23 ] || exit 1

echo "$(date) building"
cd $COPY/capture || exit 1
/bin/rm -f *.o parsers/*.so plugins/*.so plugins/*/*.o detections/samples/*.so ../tests/detections/*.so capture fuzzloch-capture
# Arkime's function pointers often don't have the exact type, so leave out that check
make sanitize CC=clang -j$JOBS SANITIZE_LDFLAGS="-fno-common -fsanitize=address,undefined -fno-sanitize=function -fno-omit-frame-pointer" \
    > build.log 2>&1 || { tail -n 20 build.log; exit 1; }

echo "$(date) running"
cd $COPY/tests || exit 1
export LSAN_OPTIONS=suppressions=./arkime.supp:print_suppressions=0
one() {
    nsm=$(mktemp -d)
    export ASAN_OPTIONS=fast_unwind_on_malloc=true:log_path=$OUT/$1.san
    export UBSAN_OPTIONS=print_stacktrace=1:log_path=$OUT/$1.san
    timeout -k 5 600 nice ../capture/capture --tests -c config.test.ini -n fuzz -r $OUT/$1.pcap \
        -o "plugins=ja4plus.so;entropy.so;chad.so;nsmlog.so" -o nsmLogDir=$nsm \
        -o yara=detections.yara -o yaraDetections=true > $OUT/$1.out 2> $OUT/$1.err
    status=$?
    /bin/rm -rf "$nsm"
    if [ $status -eq 0 ]; then
        /bin/rm -f $OUT/$1.err
    else
        echo "$1 FAILED status $status, $(grep -hs "^SUMMARY: [AL]" $OUT/$1.san.* | head -1)"
    fi
}
export -f one
(cd $OUT && ls raw/*.pcap vlan/*.pcap) | sed 's/\.pcap$//' | xargs -P$JOBS -I{} bash -c 'one {}' | tee $OUT/failed

echo "$(date) undefined behavior, by place"
cat $OUT/*/*.san.* 2> /dev/null | grep -a "runtime error: " | sed -E 's/0x[0-9a-f]{6,}/ADDR/g' |
    awk -F': runtime error: ' '{n[$1]++; m[$1] = $2} END {for (k in n) printf "%6d %s %s\n", n[k], k, m[k]}' | sort -k2
if [ -s $OUT/failed ]; then
    echo "$(wc -l < $OUT/failed) of $((PCAPS * 2)) pcaps FAILED"
    exit 1
fi
echo "All $((PCAPS * 2)) pcaps ran"
