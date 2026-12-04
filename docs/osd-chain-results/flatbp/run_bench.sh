#!/bin/bash
# The bench rows of docs/OSD-CHAIN-FINDINGS.md: utils/kb_bench chain, the six
# frame types at the cliff points of docs/KNOWN-BITS-FINDINGS.md, 500 bursts
# a row.  usage: run_bench.sh PART (awgn12|awgn13|ccir18|ccir16) -> PART.txt
# Two parts at a time at most.
cd "$(dirname "$0")"; KB=${KB:-../../../utils/kb_bench}; N=${N:-500}
part=$1
case $part in
  awgn12) chan=awgn;      x=-12; seed=1012 ;;
  awgn13) chan=awgn;      x=-13; seed=1013 ;;
  ccir18) chan=ccir-poor; x=-18; seed=2018 ;;
  ccir16) chan=ccir-poor; x=-16; seed=2016 ;;
  *) echo "usage: $0 awgn12|awgn13|ccir18|ccir16"; exit 1 ;;
esac
{
for t in accept status disconnect poll req call; do $KB chain $chan $x $N $seed $t; done
echo done
} > $part.txt 2>&1
