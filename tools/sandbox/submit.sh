#!/usr/bin/env bash
# Builds FastTaskManager on the host and runs its check inside the shared Windows
# Sandbox, so no test window ever appears on the real desktop.  See SANDBOX-SHARING.md
# in that tools folder for the rules; in short: jobs queue, results come back on
# their own, and nothing may be left running.
#
#   tools/sandbox/submit.sh [job-name]      (default job name: ftm-selftest)
#
# Results: <tools>\out\sandbox\<job-name>\  (report.txt, *.png, log.txt)
set -euo pipefail

REPO="$(cd "$(dirname "$0")/../.." && pwd)"
# The shared sandbox queue lives outside this repository; point FTM_SANDBOX_TOOLS at it on another machine.
TOOLS="${FTM_SANDBOX_TOOLS:-/c/Users/Administrator/.zcode/workspace/default/tools/super-well-chess}"
JOB="${1:-ftm-selftest}"
GUEST="$TOOLS/out/guest/fasttaskmanager"

echo "[1/3] building"
cmd.exe //d //c "$(cygpath -w "$REPO")"'\build.cmd'

echo "[2/3] copying the program into the sandbox's guest folder"
mkdir -p "$GUEST"
cp "$REPO/build/FastTaskManager.exe" "$GUEST/"
cp "$REPO/tools/sandbox/launch-time.ps1" "$GUEST/"
cp "$REPO/tools/sandbox/lifecycle.ps1" "$GUEST/"

echo "[3/3] submitting job $JOB (waits in the queue behind other sessions' jobs)"
node "$TOOLS/sandbox-run.js" run "$JOB" "$(cygpath -w "$REPO/tools/sandbox/selftest.cmd")"
