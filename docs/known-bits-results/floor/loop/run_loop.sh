#!/bin/bash
# The known-bits hypotheses through the MFSK demapper-decoder loop
# (rx_mfsk_kb_loop; docs/KNOWN-BITS-FLOOR-FINDINGS.md, "Through the loop"):
# the same rows with the switch off (L0) and on (L1), the loop and known bits
# on in both receivers.  Then: python3 summ_loop.py .
cd "$(dirname "$0")" || exit 1
KB=${KB:-../../../../utils/kb_bench}
N=${N:-400}
for L in 0 1; do for a in "awgn -12.5 8101" "ccir-poor -15 8102"; do
  for t in accept call poll disconnect status req; do set -- $a; echo "$L $1 $2 $3 $t"; done
done; done | xargs -P "${JOBS:-3}" -L 1 bash -c 'MERCURY_MFSK_ITERATIVE=1 MERCURY_MFSK_KB_LOOP=$0 '"$KB"' floor $1 $2 '"$N"' $3 $4 > L$0_$1_$4.out 2>&1'
