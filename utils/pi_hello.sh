#!/bin/bash
# pi_hello.sh -- the smallest bench job: describes the board and proves that
# the queue (utils/bench_queue.sh) reaches it, runs a script there and brings
# the report back.  Writes $REPORT; nothing is built or installed.  The board's
# name is not part of the report.
set -u
R=${REPORT:-$HOME/pi-hello.txt}
{
  echo "pi_hello report, $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "kernel: $(uname -srm)"
  echo "model: $( (tr -d "\0" < /proc/device-tree/model) 2>/dev/null )"
  echo "cpu: $(grep -m1 -E 'Model name|^model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ *//')"
  echo "cores: $(nproc)"
  grep -E 'MemTotal|MemAvailable' /proc/meminfo
  echo "disk free in home: $(df -h --output=avail "$HOME" | tail -1 | tr -d ' ')"
  echo "gcc: $(gcc --version 2>/dev/null | head -1)"
  echo "make: $(make --version 2>/dev/null | head -1)"
  echo "git: $(git --version 2>/dev/null)"
  for p in build-essential libasound2-dev libpulse-dev libhamlib-dev libfftw3-dev libsodium-dev; do
    printf 'package %s: ' "$p"; dpkg-query -W -f='${Status}\n' "$p" 2>/dev/null | grep -q 'install ok installed' && echo installed || echo missing
  done
  if command -v vcgencmd >/dev/null 2>&1; then
    echo "temp: $(vcgencmd measure_temp)"
    echo "throttled: $(vcgencmd get_throttled)"
    echo "arm clock: $(vcgencmd measure_clock arm)"
  else
    echo "vcgencmd: not available"
  fi
  echo "load: $(cut -d' ' -f1-3 /proc/loadavg)"
} > "$R"
