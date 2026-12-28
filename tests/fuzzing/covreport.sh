#!/bin/sh
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Source coverage report of the fuzz corpus, built in a separate copy so the running fuzzers aren't touched.
# Usage: ./covreport.sh [corpus dir ...]     (default corpus/)
# Output in ~/arkcov:
#   covhtml/index.html   per-line and per-branch counts
#   report.txt           llvm-cov summary per file
#   summary.txt          parsers, plugins and detections sorted by lines never run, skipping ones never loaded
# One source with branch counts:
#   cd ~/arkcov/capture && llvm-cov show fuzzloch-capture $(cat ../objects) -instr-profile=/dev/shm/arkcov/all.profdata -show-branches=count -sources parsers/camel.c
DIR=$(cd "$(dirname "$0")" && pwd) || exit 1
SRC=$(cd "$DIR/../.." && pwd)
COV=~/arkcov
PROF=/dev/shm/arkcov
JOBS=${JOBS:-16}
FLAGS="-DFUZZLOCH -fno-omit-frame-pointer -mno-omit-leaf-frame-pointer -fno-common -fsanitize=fuzzer -fcoverage-mapping"
[ $# -eq 0 ] && set -- $DIR/corpus
for d in "$@"; do
    [ -d "$d" ] || { echo "$d isn't a directory"; exit 1; }
    set -- "$@" "$(cd "$d" && pwd -P)" # the fuzzer runs in another directory
    shift
done
unset LLVM_PROFILE_FILE

echo "$(date) copying to $COV"
mkdir -p $COV
rsync -a --delete --exclude=node_modules --exclude=.git --exclude="/tests/fuzzing/corpus*" --exclude=/tests/fuzzing/artifacts \
    --exclude=/tests/fuzzing/logs --exclude="tests/*.log" --exclude="tests/perf.data*" \
    --exclude=/covhtml --exclude=/report.txt --exclude=/summary.txt --exclude=/objects \
    $SRC/ $COV/ || [ $? -eq 23 ] || exit 1
# arkstore.so has its own build, which has no coverage
sed -i 's/;arkstore\.so//' $COV/tests/config.test.ini

echo "$(date) building"
cd $COV/capture || exit 1
/bin/rm -f *.o parsers/*.so plugins/*.so plugins/*/*.o detections/samples/*.so ../tests/detections/*.so capture fuzzloch-capture
# Profiles are named by module signature (%m), which some near identical parsers share (igmp and pim),
# so each parser gets its own file name instead
make fuzzloch CC=clang -j$JOBS FUZZ_LDFLAGS="-fno-common -fsanitize=fuzzer -fprofile-instr-generate=$PROF/%p-%m.profraw -fcoverage-mapping" > build.log 2>&1 || { tail -n 20 build.log; exit 1; }
/bin/rm -f parsers/*.so
(cd parsers && ls *.c | sed 's/\.c$//' | xargs -P$JOBS -I{} make {}.so CC=clang \
    EXTRA_CFLAGS="$FLAGS -fprofile-instr-generate=$PROF/%p-{}.profraw") >> build.log 2>&1 || { tail -n 20 build.log; exit 1; }
for f in parsers/*.so plugins/*.so detections/samples/*.so ../tests/detections/*.so; do [ -f $f ] && echo -object $f; done > ../objects

echo "$(date) running $(find "$@" -type f | wc -l) inputs"
mkdir -p $PROF
/bin/rm -f $PROF/*.profraw $PROF/all.profdata
(cd $COV/tests && nice ../capture/fuzzloch-capture -runs=0 -max_len=10000 -timeout=30 -rss_limit_mb=8192 "$@" > $PROF/run.log 2>&1) || { tail -n 20 $PROF/run.log; exit 1; }

echo "$(date) reporting"
llvm-profdata merge -sparse $PROF/*.profraw -o $PROF/all.profdata 2> ../report.err || { cat ../report.err; exit 1; }
llvm-cov report fuzzloch-capture $(cat ../objects) -instr-profile=$PROF/all.profdata -show-branch-summary > ../report.txt 2>> ../report.err
/bin/rm -rf ../covhtml
llvm-cov show fuzzloch-capture $(cat ../objects) -instr-profile=$PROF/all.profdata -show-branches=count -format=html -output-dir=../covhtml 2>> ../report.err
grep -E "capture/(parsers|plugins|detections)/" ../report.txt | awk '$6 != $5 {n=$1; sub(/.*\/capture\//,"",n);
    printf "%-34s lines missed %5d/%-5d  branches missed %5d/%-5d  functions missed %3d/%d\n", n, $9, $8, $12, $11, $6, $5}' |
    sort -k4 -n -r > ../summary.txt
[ -s ../report.err ] && sed "s/\x1b\[[0-9;]*m//g" ../report.err | grep . | sort -u
grep "^TOTAL" ../report.txt | awk '{print "TOTAL lines " $10 " branches " $13 " functions " $7}'
head -n 15 ../summary.txt
echo "$(date) done, open $COV/covhtml/index.html"
