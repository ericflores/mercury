#!/bin/bash
# pi_acq_combo.sh -- bench job: what the acquisition search costs on this
# board with FFTW and with kiss_fft, each with the folded search off and on.
# It takes the integration branch Rhizomatica/mercury review/pr770-fftw-
# integration (the folded search of pull request 770 on top of the FFTW of 767),
# builds it twice -- once with FFTW, once with FREEDV_FFTW=0 (kiss_fft) -- and
# runs utils/acq_fold_measure.sh in each: acquisition tests, a noise probe
# with the fold off and on for five OFDM modes, and the real program idle
# with the fold off and on (process CPU, memory, five busiest threads), with
# temperature and throttling readings.  The four combinations are then in
# one report.
#
# Writes $REPORT.  Run it through pi_job.sh / the queue (job pi_acq_combo), not
# by hand.  Needs: git, make, a C compiler, pkg-config; libfftw3-dev for the
# FFTW half (tried with `sudo -n apt-get install`, skipped with a note when it
# cannot be had).  About 1.5 to 2.5 hours on a Raspberry Pi 3B+.
# ACQ_COMBO_SHA, ACQ_COMBO_REPO choose the commit and where it comes from;
# ACQ_FOLD_AUDIO_S and ACQ_FOLD_IDLE_S are passed on to the measurement
# (defaults here: 300 s of noise a probe run, 90 s idle windows).
set -u
REPO=${ACQ_COMBO_REPO:-https://github.com/Rhizomatica/mercury.git}
SHA=${ACQ_COMBO_SHA:-355ac21d905ce882d703a103e2e63e7fe629a362}
BRANCH=review/pr770-fftw-integration
OUT=${REPORT:-$HOME/acq-combo-report.txt}
W=$HOME/mercury-acq-combo
export ACQ_FOLD_AUDIO_S=${ACQ_FOLD_AUDIO_S:-300}
export ACQ_FOLD_IDLE_S=${ACQ_FOLD_IDLE_S:-90}

: > "$OUT" || exit 1
say() { echo "$*" | tee -a "$OUT"; }
sensors() {
  if command -v vcgencmd >/dev/null 2>&1; then
    say "SENSORS $1: $(vcgencmd measure_temp) $(vcgencmd get_throttled) $(vcgencmd measure_clock arm)"
  else
    say "SENSORS $1: vcgencmd not available"
  fi
}
installed() { dpkg-query -W -f='${Status}' "$1" 2>/dev/null | grep -q 'install ok installed'; }
try_install() {   # packages...; never asks for a password
  local pk=("$@") sudo=""
  [ "$(id -u)" = 0 ] || sudo="sudo -n"
  $sudo apt-get install -y "${pk[@]}" >> "$W/apt.log" 2>&1
}

say "pi_acq_combo, $(date -u +%Y-%m-%dT%H:%M:%SZ)"
say "kernel: $(uname -srm)"
say "model: $( (tr -d '\0' < /proc/device-tree/model) 2>/dev/null )"
say "cpu: $(grep -m1 -E 'Model name|^model name' /proc/cpuinfo | cut -d: -f2- | sed 's/^ *//')  cores: $(nproc)"
say "compiler: $(gcc --version | head -1)"
say "commit asked: $SHA"
sensors start

rm -rf "$W"; mkdir -p "$W" || exit 1
need=(build-essential pkg-config make git)
missing=(); for p in "${need[@]}"; do installed "$p" || missing+=("$p"); done
[ ${#missing[@]} -eq 0 ] || { say "missing packages: ${missing[*]}; trying to install them"; try_install "${missing[@]}"; }
for p in "${need[@]}"; do installed "$p" || { say "FAIL: package $p is missing and could not be installed (run: sudo apt-get install $p)"; exit 1; }; done
have_fftw=1
installed libfftw3-dev || { say "libfftw3-dev is missing; trying to install it"; try_install libfftw3-dev; }
installed libfftw3-dev || have_fftw=0
[ $have_fftw = 1 ] && say "libfftw3-dev: installed ($(pkg-config --modversion fftw3f 2>/dev/null))" \
                   || say "libfftw3-dev: NOT installed -- the FFTW half is skipped (run: sudo apt-get install libfftw3-dev)"

status=0
run_variant() {   # name
  local v=$1 d="$W/$1" rc
  say ""; say "######## variant $v"
  mkdir -p "$d" && cd "$d" || return 1
  git init -q . && git remote add origin "$REPO"
  if ! git fetch -q --depth 1 origin "$SHA" 2>>"$W/git.log"; then
    say "note: the commit could not be fetched by hash; taking the branch tip"
    git fetch -q --depth 1 origin "$BRANCH" 2>>"$W/git.log" || { say "FAIL: cannot fetch the source"; return 1; }
  fi
  git checkout -q FETCH_HEAD || { say "FAIL: checkout"; return 1; }
  say "source: $(git log --oneline -1 | cut -c1-100)  ($(git rev-parse HEAD))"
  (
    [ "$v" = kiss ] && export FREEDV_FFTW=0
    bash utils/acq_fold_measure.sh "$d/report.txt" > "$d/console.log" 2>&1
  )
  rc=$?
  say "measurement exit status: $rc"
  # was the backend really the one asked for?
  local f; f=$(grep -c -- '-DHAVE_FFTW3F' "$d/report.txt.build.log" 2>/dev/null)
  if [ "$v" = fftw ] && [ "${f:-0}" -eq 0 ]; then say "WARNING: this build did not use FFTW"; status=1; fi
  if [ "$v" = kiss ] && [ "${f:-0}" -gt 0 ]; then say "WARNING: this build used FFTW"; status=1; fi
  say "--- report of variant $v"
  cat "$d/report.txt" >> "$OUT" 2>/dev/null || say "(no report)"
  [ $rc -eq 0 ] || status=1
  sensors "after $v"
  cd "$W"
}

run_variant kiss
if [ $have_fftw = 1 ]; then run_variant fftw; else status=1; fi

say ""; say "######## the four combinations: SUMMARY lines of each variant"
for v in kiss fftw; do
  [ -f "$W/$v/report.txt" ] || continue
  grep '^SUMMARY' "$W/$v/report.txt" | sed "s/^/[$v] /" | tee -a "$OUT"
done
sensors end
exit $status
