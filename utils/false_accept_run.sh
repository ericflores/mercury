#!/bin/bash
# false_accept_run.sh OUT [ATTEMPTS] [JOBS] [STAGES] -- how often the recovery
# of failed control frames (known bits, the decode chain) hands up a frame
# that was never sent, measured on the machine it runs on.  Called by
# amd_false_accept.sh; it can also be run by hand.  Writes OUT, ending with
# ALL DONE.  Needs git, make and gcc.  docs/FALSE-ACCEPT-FINDINGS.md says
# what each population is and what the numbers mean.
#
#   ATTEMPTS  failed frames per row of stage "llr" (default 1000000).
#   JOBS      processes at a time (default: every processor; the rows are
#             independent and CPU-bound, so all of them is the right number).
#   STAGES    a space-separated subset of "llr burst floor" (default all):
#     llr    kb_bench fa: soft bits made at the decoder's input.  Noise,
#            another session's frames around the code's cliff, another
#            session's frames clean, and this session's own frames (what the
#            recovery must keep): the chain as built and with the margin rule
#            (KB_OSD_MARGIN=0.008); noise with the OSD gate; noise and another
#            session's frames with the DISCONNECT hypothesis left out.
#            Eleven rows of ATTEMPTS failed frames each, then their sums and
#            the histograms a gate would be chosen from.
#     burst  kb_bench chain: real bursts into the real DATAC16 receiver at
#            the cliff (AWGN -13 dB, CCIR Poor No -16), this session's frames
#            (ACCEPT, STATUS, POLL: what is recovered) and another session's
#            (STATUS, POLL, REQ with wrongseed: every accept is false), with
#            and without the margin rule.  ATTEMPTS/200 bursts a row.
#     floor  kb_bench floornoise and floor ... wrongseed: the same question
#            on the MFSK floor, whose known bits accept only a converged
#            codeword that holds its pins (no OSD).  ATTEMPTS/30 noise trials
#            (about one read each three) and ATTEMPTS/200 bursts a row;
#            FA_FLOOR_FULL=1: ten times the noise trials.
set -u
OUT=$1; A=${2:-1000000}; JOBS=${3:-$(nproc)}; STAGES=${4:-llr burst floor}
DIR=$HOME/mercury-false-accept
BRANCH=claude/mercury-adaptive-modem-o5hsi7
TMP=$(mktemp -d); trap 'rm -rf "$TMP"' EXIT
CH=20000          # fa trials a process
has() { case " $STAGES " in *" $1 "*) return 0 ;; esac; return 1; }
{
  echo "# false_accept_run ATTEMPTS=$A JOBS=$JOBS STAGES=$STAGES"
  date -u; uname -a
  if command -v lscpu >/dev/null; then lscpu | grep -i -E "model name|^cpu\(s\)|max mhz"; fi
  if [ -n "${FA_SRC:-}" ]; then DIR=$FA_SRC; echo "source: $DIR (FA_SRC)"; else
    rm -rf "$DIR" && git clone -q --depth 1 -b $BRANCH https://github.com/ericflores/mercury.git "$DIR" || { echo "CLONE FAILED"; echo "ALL DONE"; exit 1; }
  fi
  git -C "$DIR" log --oneline -1
  cd "$DIR" || exit 1
  NJ=$(nproc)
  if ! make -C modem/freedv libfreedvdata.a -j"$NJ" >/dev/null || ! make -C utils kb_bench -j"$NJ" >/dev/null \
     || ! make -C tests test_decode_chain test_known_bits -j"$NJ" >/dev/null; then
    echo "BUILD FAILED"; echo "ALL DONE $(date -u)"; exit 1
  fi
  for t in test_decode_chain test_known_bits; do
    (cd tests && ./$t > "$TMP/$t" 2>&1); rc=$?
    echo "--- $t exit $rc: $(tail -2 "$TMP/$t" | tr '\n' ' ')"
  done

  if has llr; then
    echo "--- stage llr: kb_bench fa, $A failed frames a row"
    T0=$(date +%s)
    # gate, population, nodisc, margin; "other" and "own" lose frames to the stock decode
    c=0
    for cfg in "0 noise - 0" "0 other - 0" "0 clean - 0" "0 own - 0" \
               "0 noise - 0.008" "0 other - 0.008" "0 clean - 0.008" "0 own - 0.008" \
               "1 noise - 0" "0 noise nodisc 0" "0 other nodisc 0"; do
      c=$((c + 1)); set -- $cfg
      n=$A; [ "$2" = other ] && n=$((A * 9 / 8)); [ "$2" = own ] && n=$((A * 13 / 10))
      rows=$(( (n + CH - 1) / CH )); per=$(( (n + rows - 1) / rows ))
      for r in $(seq 1 $rows); do echo "$1 $2 $per $((c * 100000 + r)) $3 $4"; done
    done | xargs -P "$JOBS" -L 1 bash -c 'x=$4; [ "$x" = - ] && x=; KB_OSD_GATE=$0 KB_OSD_MARGIN=$5 utils/kb_bench fa $1 $2 $3 $x > '"$TMP"'/fa.$0.$1.$3.$4.$5 2>&1'
    cat "$TMP"/fa.* | grep -E "^WRONG" | sort
    cat "$TMP"/fa.* | grep -v -E "^(WRONG|FA|HIST|FROM) " | head -20     # anything unexpected
    cat "$TMP"/fa.* | grep -E "^FA " | sort > "$TMP/FA"
    echo "--- stage llr: the rows summed ($(wc -l < "$TMP/FA") processes, wall $(( $(date +%s) - T0 )) s)"
    echo "    per failed frame: CRC tests, wrong frames accepted with the 95% interval of that rate, and CRC tests x 2^-16"
    awk '{ k = sprintf("%-5s gate %s nodisc %s margin %s", $3, $9, $11, $13);
           tr[k] += $5; st[k] += $17; sw[k] += $19; f[k] += $22; hy[k] += $24; dec[k] += $26; ck[k] += $28; osd[k] += $30;
           ri[k] += $36; w[k] += $38; wh[k] += $40; wo[k] += $42 + 0; cpu[k] += $45 }
         END { for (k in f) {
                 lo = w[k] - 1.96 * sqrt(w[k]); if (lo < 0) lo = 0; hi = w[k] + 1.96 * sqrt(w[k]) + 3;
                 printf "SUM %s | trials %d stock accepted %d wrong %d | failed %d hypotheses/frame %.2f decodes/frame %.2f CRC tests/frame %.3f OSD runs/frame %.2f | accepted right %d WRONG %d (hypothesis %d, nothing known %d) | wrong/failed %.3g [%.3g, %.3g] expected %.3g | cpu ms/frame %.2f\n",
                   k, tr[k], st[k], sw[k], f[k], hy[k] / f[k], dec[k] / f[k], ck[k] / f[k], osd[k] / f[k], ri[k], w[k], wh[k], wo[k],
                   w[k] / f[k], lo / f[k], hi / f[k], ck[k] / 65536 / f[k], 1000 * cpu[k] / f[k] } }' "$TMP/FA" | sort
    echo "--- stage llr: where the accepted frames came from, summed"
    cat "$TMP"/fa.* | grep -E "^FROM " | awk '{ k = $3 " gate " $5 " nodisc " $7 " margin " $9; a[k] += $19; b[k] += $24; c[k] += $26; d[k] += $31; e[k] += $33 }
         END { for (k in a) printf "FROMSUM %s | sum-product codewords holding their pins %d | accepted right: bp %d list2+ %d | accepted wrong: bp %d list2+ %d\n", k, a[k], b[k], c[k], d[k], e[k] }' | sort
    echo "--- stage llr: histograms summed (distance in steps of 0.005, margin in steps of 0.002; bin:count)"
    cat "$TMP"/fa.* | grep -E "^HIST " | awk '{ k = $2 " " $3 " " $4 " " $5 " " $6 " " $7 " " $8 " " $9; keys[k] = 1
           for (i = 10; i <= NF; i++) { split($i, p, ":"); h[k, p[1] + 0] += p[2] } }
         END { for (k in keys) { line = "HISTSUM " k; for (b = 0; b < 140; b++) if ((k, b) in h) line = line " " b ":" h[k, b]; print line } }' | sort
  fi

  if has burst; then
    NB=$((A / 200)); [ "$NB" -lt 100 ] && NB=100
    per=1000; [ "$NB" -lt "$per" ] && per=$NB; rows=$(( (NB + per - 1) / per ))
    echo "--- stage burst: kb_bench chain, $NB bursts a row in processes of $per; margin 0 (the chain as built) and 0.008"
    T0=$(date +%s)
    for m in 0 0.008; do
      for a in "awgn -13 31" "ccir-poor -16 32"; do
        for t in "accept -" "status -" "poll -" "status wrongseed" "poll wrongseed" "req wrongseed"; do
          set -- $a $t
          for r in $(seq 1 $rows); do echo "$m $1 $2 $(( $3 * 100000 + r )) $4 $5"; done
        done
      done
    done | xargs -P "$JOBS" -L 1 bash -c 'x=$5; [ "$x" = - ] && x=; { echo "ROW margin $0 $1 $2 $4 $x"; KB_OSD_MARGIN=$0 utils/kb_bench chain $1 $2 '"$per"' $3 $4 $x; } > '"$TMP"'/kbc.$0.$1.$2.$3.$4.$5 2>&1'
    cat "$TMP"/kbc.*
    echo "--- stage burst: wall $(( $(date +%s) - T0 )) s"
  fi

  if has floor; then
    NT=$((A / 30)); [ -n "${FA_FLOOR_FULL:-}" ] && NT=$((A / 3))
    per=2000; [ "$NT" -lt "$per" ] && per=$NT; rows=$(( (NT + per - 1) / per ))
    NB=$((A / 200)); [ "$NB" -lt 100 ] && NB=100
    perb=500; [ "$NB" -lt "$perb" ] && perb=$NB; rowsb=$(( (NB + perb - 1) / perb ))
    echo "--- stage floor: kb_bench floornoise, $NT trials in processes of $per; floor ... wrongseed, $NB bursts a row"
    T0=$(date +%s)
    { for r in $(seq 1 $rows); do echo "floornoise $per $((4100000 + r))"; done
      for t in status poll req; do
        for r in $(seq 1 $rowsb); do echo "floor awgn -12.5 $perb $((4200000 + r)) $t wrongseed"; done
      done
    } | xargs -P "$JOBS" -L 1 bash -c 'utils/kb_bench "$0" "$@" > '"$TMP"'/fl.$$ 2>&1'
    cat "$TMP"/fl.*
    echo "--- stage floor: wall $(( $(date +%s) - T0 )) s"
  fi
  echo "ALL DONE $(date -u)"
} > "$OUT" 2>&1
