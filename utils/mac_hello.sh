#!/bin/bash
# mac_hello.sh -- the smallest bench job for a Mac: describes the machine and
# proves that the queue (utils/bench_queue.sh, `host=` naming the Mac in the
# job) reaches it, runs a script there and brings the report back.  Writes
# $REPORT; nothing is built or installed.  The machine's name is not in it.
# Written for macOS's own tools (sysctl, sw_vers, df -k); every probe may fail
# without stopping the others.
R=${REPORT:-$HOME/mac-hello.txt}
{
  echo "mac_hello report, $(date -u +%Y-%m-%dT%H:%M:%SZ)"
  echo "kernel: $(uname -srm)"
  echo "macos: $(sw_vers -productName 2>/dev/null) $(sw_vers -productVersion 2>/dev/null) ($(sw_vers -buildVersion 2>/dev/null))"
  echo "cpu: $(sysctl -n machdep.cpu.brand_string 2>/dev/null)"
  echo "cores: $(sysctl -n hw.ncpu 2>/dev/null)   performance cores: $(sysctl -n hw.perflevel0.logicalcpu 2>/dev/null)"
  echo "memory bytes: $(sysctl -n hw.memsize 2>/dev/null)"
  echo "disk free in home (KB): $(df -k "$HOME" 2>/dev/null | awk 'NR==2{print $4}')"
  echo "clang: $(clang --version 2>/dev/null | head -1)"
  echo "make: $(make --version 2>/dev/null | head -1)"
  echo "git: $(git --version 2>/dev/null)"
  echo "command line tools: $(xcode-select -p 2>/dev/null || echo missing)"
  if command -v brew >/dev/null 2>&1; then
    for p in fftw libsodium hamlib pkg-config; do
      printf 'brew %s: ' "$p"; brew list --versions "$p" 2>/dev/null | head -1 | grep . || echo missing
    done
  else
    echo "brew: not installed"
  fi
  echo "load: $(sysctl -n vm.loadavg 2>/dev/null)"
  echo "thermal: $(pmset -g therm 2>/dev/null | tr '\n' ' ')"
} > "$R"
