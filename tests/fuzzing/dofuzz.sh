#!/bin/sh
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Fuzz capture around the clock with fuzzloch, the libFuzzer build of capture.
# Usage: ./dofuzz.sh        (needs clang, best run inside screen or tmux)
#
# Pulls and builds once, then repeats until stopped:
#   1. merge everything found so far into corpus/, keeping the smallest set with the same coverage
#   2. run WORKERS fuzzers at a time, JOBS in all, for up to HOURS each. That is JOBS / WORKERS * HOURS a round.
#
# Stop:  Ctrl-C while fuzzing. Finds are kept in $RAM and the next run merges them.
#        A merge ignores Ctrl-C, kill this script first and then the merge. Nothing is lost.
#        A reboot does lose what is in $RAM.
# Update: stop it and run it again, code is only pulled and built at the start.
#
# Files, none of these are in git:
#   corpus/          the merged inputs, each is a list of 2 byte length + raw ethernet frame
#   artifacts/       inputs that crashed, timed out or ran out of memory
#   ../fuzz-N.log    output of job N, overwritten each round
# Settings and rules for the fuzzer are in [fuzz] of ../config.test.ini and in ../rules.fuzz.yaml.
#
# Everything runs in tests/, so from there:
#   Run one input again:     ./tests.pl --fuzz fuzzing/artifacts/crash-XXX
#   Turn inputs into a pcap: ./tests.pl --fuzz2pcap fuzzing/artifacts/crash-XXX
#
# Give the fuzzer a start on something it doesn't reach, the next merge keeps what is new:
#   ./pcap2fuzz.pl -f /dev/shm/fuzz/NAME file.pcap       an input per flow
# focusfuzz.sh fuzzes one function, covreport.sh shows what the corpus reaches.

# Don't let the symbolizer look for debug info on the network
export DEBUGINFOD_TIMEOUT=1

RAM=/dev/shm/fuzz   # New finds go to RAM, there are too many small writes for a disk
SNAP=$RAM.merging   # Finds waiting to be merged, kept until a merge works
WORKERS=16          # Fuzzers running at once, each uses a CPU and about 1G of memory
JOBS=32             # Fuzzers run per round, the extra ones replace workers that stop on a crash
HOURS=4             # How long each fuzzer runs

# The config, rules and plugins are found from tests/
cd "$(dirname "$0")/.." || exit 1

# ja4plus.c is a link to a checkout of its own when it is being fuzzed too
JA4=$(readlink ../capture/plugins/ja4plus.c) && (cd "$(dirname "$JA4")" && git pull)
git pull
(cd ../capture ; make fuzzloch CC=clang -j)

# A normal build (easybutton, make) replaces the parsers with ones the fuzzer can't see into,
# and a merge with those throws away most of the corpus
instrumented() {
    BAD=$(grep -L __sanitizer_cov_8bit_counters_init ../capture/fuzzloch-capture ../capture/parsers/*.so \
        ../capture/plugins/ja4plus.so ../capture/plugins/entropy.so ../capture/plugins/chad.so 2>&1)
    [ -z "$BAD" ] && return 0
    echo "$(date) STOPPING, not a fuzzloch build, rerun dofuzz.sh to rebuild:" $BAD
    return 1
}

while true; do
    instrumented || exit 1
    mkdir -p $RAM fuzzing/corpus fuzzing/artifacts

    # Take a snapshot of the finds, a file that vanishes during a merge makes libFuzzer retry forever.
    # The fuzzers started below have stopped by now, so their finds are moved. Fuzzers started by hand with
    # their own $RAM/<name> directory may still be running and exit if it goes away, so those are hard linked.
    if [ -n "$(ls -A $RAM)" ]; then
        TS=$SNAP/$(date +%s)
        mkdir -p $TS
        find $RAM -maxdepth 1 -type f -exec /bin/mv -t $TS {} +
        for d in $RAM/*/; do
            [ -d "$d" ] && /bin/cp -al "$d" $TS/ 2>/dev/null
        done
    fi

    # Merge into a new directory and only replace the corpus if that worked
    if [ -n "$(ls -A $SNAP 2>/dev/null)" ]; then
        echo "$(date) merging $(find $SNAP -type f | wc -l) files"
        /bin/rm -rf fuzzing/corpus.new
        mkdir fuzzing/corpus.new
        # libFuzzer exits 0 on SIGINT/SIGTERM, turn that off so a killed merge doesn't replace the corpus.
        # The build is checked again in case it changed during the merge.
        ./tests.pl --fuzz -merge=1 -handle_int=0 -handle_term=0 fuzzing/corpus.new $SNAP fuzzing/corpus && \
            instrumented && \
            /bin/rm -rf fuzzing/corpus && /bin/mv fuzzing/corpus.new fuzzing/corpus && \
            /bin/rm -rf $SNAP
    fi

    # New finds are written to the first directory, $RAM, and -reload picks up what the other workers found
    instrumented || exit 1
    echo "$(date) fuzzing for $HOURS hours with $(ls fuzzing/corpus | wc -l) corpus files"
    ./tests.pl --fuzz -jobs=$JOBS -workers=$WORKERS -max_total_time=$((HOURS * 3600)) -reload=30 -artifact_prefix=$PWD/fuzzing/artifacts/ $RAM fuzzing/corpus
done
