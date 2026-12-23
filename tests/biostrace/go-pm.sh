cd "$(dirname "$0")"; mkdir -p tr nobios; B=${B:-bios}
one() { d=$(mktemp -d -p .); unzip -q -o -j "$1" -d $d 2>/dev/null; f=$(ls $d/* | grep -iE '\.min$' | head -1)
  b=$(basename "$1" .zip | tr ' /' '__'); if [ -n "$f" ]; then PCKT_BIOS=$B timeout 600 ./bt "$f" 1800 > "tr/$b.txt" 2>&1; fi; rm -rf $d; }
ls $PWD/games/*.zip > list.txt; i=0
while read z; do one "$z" & i=$((i+1)); [ $((i % 4)) -eq 0 ] && wait; done < list.txt; wait
ls tr | wc -l; tar cf tr.tar tr
