#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 IamFelix1111
# SPDX-License-Identifier: LGPL-3.0-or-later
# Builds FastTaskManager on the host and runs its check inside a shared Windows
# Sandbox instead of on the real desktop.  The queue tool that drives that sandbox
# ("sandbox-run.js" and its SANDBOX-SHARING.md) is not part of this repository:
# point FTM_SANDBOX_TOOLS at the folder that holds it.
#
#   FTM_SANDBOX_TOOLS=/path/to/sandbox-tools tools/sandbox/submit.sh [job-name]
#   (default job name: ftm-selftest)
#
# Results: <sandbox tools>/out/sandbox/<job-name>/  (report.txt, *.png, log.txt)
# Without such a sandbox, run the check on the desktop directly:
#   build\FastTaskManager.exe --selftest <some folder>
set -euo pipefail

REPO="$(cd "$(dirname "$0")/../.." && pwd)"
if [ -z "${FTM_SANDBOX_TOOLS:-}" ]; then
    echo "FTM_SANDBOX_TOOLS is not set: it must name the folder that holds sandbox-run.js" >&2
    exit 2
fi
TOOLS="$FTM_SANDBOX_TOOLS"
JOB="${1:-ftm-selftest}"
GUEST="$TOOLS/out/guest/fasttaskmanager"

echo "[1/3] building"
cmd.exe //d //c "$(cygpath -w "$REPO")"'\build.cmd'

echo "[2/3] copying the program into the sandbox's guest folder"
mkdir -p "$GUEST"
cp "$REPO/build/FastTaskManager.exe" "$GUEST/"
cp "$REPO/tools/sandbox/launch-time.ps1" "$GUEST/"
cp "$REPO/tools/sandbox/lifecycle.ps1" "$GUEST/"

echo "[3/3] submitting job $JOB (waits in the queue behind other jobs)"
node "$TOOLS/sandbox-run.js" run "$JOB" "$(cygpath -w "$REPO/tools/sandbox/selftest.cmd")"
