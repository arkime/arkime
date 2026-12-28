#!/bin/sh
# Copyright Andy Wick
# SPDX-License-Identifier: Apache-2.0
#
# Fuzz one function, by itself or alongside dofuzz.sh. Run dofuzz.sh first, it makes the build.
# Usage: ./focusfuzz.sh <function> [workers] [hours] [pcap ...]
#   ./focusfuzz.sh dns_parser 8 4 ../pcap/*dns*.pcap ../pcap/nbns.pcap
#   ./focusfuzz.sh http_parse 8 4 ../pcap/http-*.pcap ../pcap/v6-http.pcap
#   ./focusfuzz.sh tls_parser 8 4 ../pcap/*tls*.pcap ../pcap/*ssl*.pcap ../pcap/https*.pcap
# Stop: pkill -f "focus_function=<function> "
#
# The function can't be one the compiler inlined, check with: nm parsers/dns.so | grep dns_parser
#
# Loads only corpus/ and the seeds made from the pcaps, so startup is quick.
# New finds go to /dev/shm/fuzz/<function>, inside dofuzz.sh's RAM dir, so its next merge keeps them
# (merge reads corpus dirs recursively; -reload does not, so the main workers only see them after that merge).
# Seeds are in /dev/shm/seeds/<function> and used again next time, they aren't merged.
# Logs are logs/<function>-N.log, crashes are artifacts/<function>-*.
FN=$1
[ -z "$FN" ] && { echo "Usage: $0 <function> [workers] [hours] [pcap ...]"; exit 1; }
N=${2:-8}
HOURS=${3:-4}
[ $# -ge 3 ] && shift 3 || shift $#
OUT=/dev/shm/fuzz/$FN
SEEDS=/dev/shm/seeds/$FN
DIR=$(cd "$(dirname "$0")" && pwd) || exit 1

mkdir -p $DIR/corpus $DIR/artifacts $DIR/logs $OUT $SEEDS
if [ -z "$(ls -A $SEEDS)" ] && [ $# -gt 0 ]; then
    perl $DIR/pcap2fuzz.pl -f $SEEDS "$@" # a seed per flow
fi
echo "$(date) focusing on $FN with $N workers for $HOURS hours, $(ls $SEEDS | wc -l) seeds"

# The config, rules and plugins are found from tests/
cd $DIR/.. || exit 1
i=0
while [ $i -lt $N ]; do
    setsid nohup ./tests.pl --fuzz -focus_function=$FN -max_total_time=$((HOURS * 3600)) -reload=30 \
        -artifact_prefix=$DIR/artifacts/$FN- $OUT $SEEDS fuzzing/corpus > $DIR/logs/$FN-$i.log 2>&1 < /dev/null &
    i=$((i + 1))
done
