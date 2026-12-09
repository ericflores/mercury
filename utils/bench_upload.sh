#!/bin/bash
# bench_upload.sh FILE NAME -- commit FILE as results/NAME on the fork's
# bench-results branch and push it, so that a session can read it with
#   git fetch origin bench-results && git show FETCH_HEAD:results/NAME
# Used by amd_chain.sh and pi_chain.sh at the end of a run.  The push uses
# the git credentials of the machine it runs on: SSH (git@github.com) if a
# key is set up for GitHub, else HTTPS with the configured credential helper.
# Nothing else in the repository is touched; the branch holds only results/.
set -u
FILE=$1; NAME=$2
HTTPS=${BENCH_REPO:-https://github.com/ericflores/mercury.git}   # BENCH_REPO, BENCH_REPO_SSH: for testing
SSHURL=${BENCH_REPO_SSH:-git@github.com:ericflores/mercury.git}
BR=bench-results
U=$(mktemp -d)
trap 'rm -rf "$U"' EXIT

if git ls-remote --exit-code --heads "$HTTPS" "$BR" >/dev/null 2>&1; then
  git clone -q --depth 1 -b "$BR" "$HTTPS" "$U" || exit 1
else
  git init -q "$U" && git -C "$U" checkout -q --orphan "$BR" || exit 1
fi
mkdir -p "$U/results" && cp "$FILE" "$U/results/$NAME" || exit 1
id=()
git config user.email >/dev/null || id=(-c user.name="mercury bench" -c user.email="bench@localhost")
git -C "$U" add "results/$NAME" && git -C "$U" "${id[@]}" commit -q -m "bench: $NAME" || exit 1

# SSH first if it authenticates without a prompt, else HTTPS
URL=$HTTPS
GIT_SSH_COMMAND="ssh -o BatchMode=yes -o ConnectTimeout=10" git ls-remote "$SSHURL" HEAD >/dev/null 2>&1 && URL=$SSHURL
for try in 1 2 3 4; do
  if git -C "$U" push -q "$URL" "HEAD:refs/heads/$BR" 2>"$U/err"; then
    echo "Uploaded: results/$NAME on branch $BR"
    exit 0
  fi
  # someone pushed another result meanwhile: put ours on top and retry
  git -C "$U" fetch -q "$HTTPS" "$BR" 2>/dev/null && git -C "$U" "${id[@]}" rebase -q FETCH_HEAD >/dev/null 2>&1
  sleep $((try * 5))
done
cat "$U/err"
echo "UPLOAD FAILED. The result is still in $FILE: send it by hand."
exit 1
