#!/bin/bash
# x86_ldpc_simd.sh -- proposal 39 on any x86-64 Linux machine (Intel or AMD):
# checks that every SIMD LDPC kernel the CPU has (SSE2, AVX2, AVX-512) is
# bit-identical to the stock decoder, then times stock / flat / sse2 / avx2 /
# avx512 side by side, twice.  Needs git, make and gcc.  About 5-10 minutes.
# Result: ~/mercury-x86-simd.txt, ending with ALL DONE.
set -u
OUT=$HOME/mercury-x86-simd.txt; DIR=$HOME/mercury-x86
{
  date -u; uname -a
  lscpu | grep -i -E "model name|^cpu\(s\)|max mhz" ; grep -o -w -E "sse2|avx2|avx512f|avx512vl|avx512_vpopcntdq" /proc/cpuinfo | sort -u | tr '\n' ' '; echo
  rm -rf $DIR && git clone -q --depth 1 -b claude/mercury-adaptive-modem-o5hsi7 https://github.com/ericflores/mercury.git $DIR && git -C $DIR log --oneline -1
  cd $DIR && make -C modem/freedv libfreedvdata.a -j4 >/dev/null && make -C utils ldpc_speed >/dev/null && make -C tests test_ldpc_flat >/dev/null || { echo BUILD FAILED; exit 1; }
  (cd tests && ./test_ldpc_flat | tail -3)
  K=stock,flat,sse2,sse2ng
  grep -q -w avx2 /proc/cpuinfo && K=$K,avx2,avx2ng
  grep -q -w avx512f /proc/cpuinfo && K=$K,avx512,avx512ng
  for i in 1 2; do (cd utils && ./ldpc_speed 2.5 1 $K); done
  echo "ALL DONE $(date -u)"
} > "$OUT" 2>&1
echo "Done. Send me $OUT"
