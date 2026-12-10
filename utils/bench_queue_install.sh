#!/bin/bash
# bench_queue_install.sh -- install, once, the timer that runs the jobs of the
# fork's bench-queue branch on the board (utils/bench_queue.sh).  Run it on
# the PC that has ssh access to the board, not on the board:
#
#   curl -sL https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils/bench_queue_install.sh -o bench_queue_install.sh && bash bench_queue_install.sh
#
# It downloads bench_queue.sh, pi_job.sh and bench_upload.sh into
# ~/.local/share/mercury-bench, writes ~/.config/mercury-bench/job_pattern
# if there is none, and starts a systemd user timer that runs a pass every five
# minutes.  Run it again to update the three scripts.
#
# Needs: git, curl, flock, and a user systemd (any current desktop Linux).
# The board: run `bash pi_job.sh JOB USER@ADDRESS` once by hand first, so
# ~/.mercury-pi-host exists.  Using a dedicated, unprivileged user on the board
# for this is a good idea: the jobs run as that user.
#
# Remove it:  systemctl --user disable --now bench-queue.timer
# For tests: BENCH_QUEUE_RAW, BENCH_QUEUE_HOME, BENCH_QUEUE_CONF,
# BENCH_QUEUE_NO_SYSTEMD=1 (write the files only).
set -eu
RAW=${BENCH_QUEUE_RAW:-https://raw.githubusercontent.com/ericflores/mercury/claude/mercury-adaptive-modem-o5hsi7/utils}
BASE=${BENCH_QUEUE_HOME:-$HOME/.local/share/mercury-bench}
CONF=${BENCH_QUEUE_CONF:-$HOME/.config/mercury-bench}
UNITS=${BENCH_QUEUE_UNITS:-$HOME/.config/systemd/user}

for t in git curl flock; do
  command -v "$t" >/dev/null || { echo "missing: $t"; exit 1; }
done
mkdir -p "$BASE" "$CONF"
for f in bench_queue.sh pi_job.sh bench_upload.sh; do
  curl -fsSL "$RAW/$f" -o "$BASE/$f.new"
  chmod +x "$BASE/$f.new"; mv -f "$BASE/$f.new" "$BASE/$f"
  echo "installed $BASE/$f"
done
[ -f "$CONF/job_pattern" ] || echo '^(pi|mac)_[a-z0-9_]+$' > "$CONF/job_pattern"
[ -f "$HOME/.mercury-pi-host" ] || echo "note: ~/.mercury-pi-host does not exist yet; run pi_job.sh once by hand so it learns the board"

[ -f "$CONF/hosts" ] || printf '# name user@address -- one line for each machine besides the board pi_job.sh knows\n# mac user@192.0.2.7\n' > "$CONF/hosts"
if [ "${BENCH_QUEUE_NO_SYSTEMD:-0}" = 1 ]; then echo "files written, no timer (BENCH_QUEUE_NO_SYSTEMD=1)"; exit 0; fi
mkdir -p "$UNITS"
cat > "$UNITS/bench-queue.service" <<EOF
[Unit]
Description=Run the pending Mercury bench jobs on the board

[Service]
Type=oneshot
ExecStart=$BASE/bench_queue.sh
EOF
cat > "$UNITS/bench-queue.timer" <<EOF
[Unit]
Description=Look for Mercury bench jobs every five minutes

[Timer]
OnActiveSec=30s
OnBootSec=2min
OnUnitActiveSec=5min
Persistent=true

[Install]
WantedBy=timers.target
EOF
systemctl --user daemon-reload
systemctl --user enable --now bench-queue.timer
echo "timer installed: systemctl --user list-timers bench-queue.timer"
echo "if the PC has no session open when jobs arrive: loginctl enable-linger \$USER"
