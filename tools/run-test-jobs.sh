#!/usr/bin/env bash
# Runs the test jobs tools/build-tests.sh has written, several at once: under WSL for the arm, linux64 and arm64 builds,
# in this shell for the win build.
#
#   tools/run-test-jobs.sh <folder of jobs> <at once> <folder of its own>
#
# The folder of jobs holds `jobs`, their names one a line in the order they are best started, and <name>.sh for each:
# commands run in turn, the job failed if any of them failed (build-tests.sh writes them so). <at once> of them run at
# a time (build-tests.sh -j, MEGLER_JOBS), each in a process of its own with its own data folders -- no two jobs share
# one, and the steps that must see what another left are steps of one job. The longest go first, as the last run timed
# them (<folder of its own>/times; the order of `jobs` for those it has not timed), so that the last to end is not a
# long one started late. Each job's output is printed whole when it ends, under a line with its name and time; then a
# line for each job, and the exit status is 1 if any failed.
#
#   MEGLER_TEST_TIMEOUT  seconds a job may take before it is stopped and failed (3600; 0: no limit)
set -u
D="$1"
J="${2:-1}"
S="${3/#\~/$HOME}"
TO="${MEGLER_TEST_TIMEOUT:-3600}"
L="$S/logs"
mkdir -p "$L"
rm -rf "$L"/* "$L/.lock" "$L/.status"
touch "$L/.status"
[ "$J" -ge 1 ] 2> /dev/null || J=1

# Longest first: a job the times file knows by its time, one it does not before all of them, in the order given.
ORDER=()
mapfile -t ORDER < <(awk -v times="$S/times" '
  BEGIN { while ((getline line < times) > 0) { split(line, f, " "); t[f[1]] = f[2] } }
  NF { n++; key = ($1 in t) ? t[$1] : 1000000000 - n; printf "%d %d %s\n", key, n, $1 }' "$D/jobs" | sort -k1,1nr -k2,2n | cut -d' ' -f3)

run_one() {
  local n="$1" start rc took
  start=$(date +%s)
  if [ "$TO" -gt 0 ] && command -v timeout > /dev/null; then
    timeout -k 30 "$TO" bash "$D/$n.sh" > "$L/$n.log" 2>&1 < /dev/null
  else
    bash "$D/$n.sh" > "$L/$n.log" 2>&1 < /dev/null
  fi
  rc=$?
  took=$(( $(date +%s) - start ))
  [ "$rc" = 124 ] && echo "(the job $n was stopped after ${TO}s: MEGLER_TEST_TIMEOUT)" >> "$L/$n.log"
  # (One job's output at a time: a folder made is the lock, as on every system this runs on.)
  while ! mkdir "$L/.lock" 2> /dev/null; do sleep 0.1; done
  if [ "$rc" = 0 ]; then echo "=== $n: ${took}s"; else echo "=== $n: ${took}s, FAILED (exit status $rc)"; fi
  cat "$L/$n.log"
  echo "$n $rc $took" >> "$L/.status"
  rmdir "$L/.lock"
}
export -f run_one
export D L TO

START=$(date +%s)
echo "${#ORDER[@]} test jobs, $J at once: ${ORDER[*]}"
printf '%s\n' "${ORDER[@]}" | xargs -P "$J" -I{} bash -c 'run_one "$1"' _ {}
WALL=$(( $(date +%s) - START ))

FAILED=0
echo "=== the jobs, ${WALL}s in all (each one's time; FAILED where it failed):"
while read -r n rc took; do
  if [ "$rc" = 0 ]; then printf '  %-22s %5ss\n' "$n" "$took"; else printf '  %-22s %5ss  FAILED\n' "$n" "$took"; FAILED=1; fi
done < <(sort -k3,3nr "$L/.status")
for n in "${ORDER[@]}"; do
  grep -q "^$n " "$L/.status" || { echo "  $n did not run"; FAILED=1; }
done
# The times, for the next run's order: this run's for the jobs it ran, the last ones' for the others.
[ -f "$S/times" ] || : > "$S/times"
awk 'NR == FNR { ran[$1] = 1; print $1, $3; next } !($1 in ran)' "$L/.status" "$S/times" > "$S/times.new" && mv -f "$S/times.new" "$S/times"
exit $FAILED
