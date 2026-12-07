#!/bin/bash
# One validation session: HeartScope (live) and the Garmin watch logged side by side, then paired.
#   reference/compare_session.sh [--seconds 120] [any other heartbeat options, e.g. --mic 1]
# Output: sessions/<date-time>/{heartscope.csv, garmin.csv, paired.csv, heartscope.wav, garmin.log}
# Set GARMIN_ARGS="--ant" to use an ANT+ USB stick instead of Bluetooth.
set -u
REF="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(dirname "$REF")"
HB="${HEARTBEAT:-$ROOT/build/heartbeat}"
[ -x "$HB" ] || { echo "HeartScope not built: $HB"; exit 1; }

PY="$REF/.venv/bin/python3"
if [ ! -x "$PY" ]; then
  echo "First run: setting up Python for the watch logger (needs internet once)..."
  python3 -m venv "$REF/.venv" && "$PY" -m pip -q install bleak || { echo "could not install bleak"; exit 1; }
fi
case "${GARMIN_ARGS:-}" in *--ant*) "$PY" -c "import openant" 2>/dev/null || "$PY" -m pip -q install openant ;; esac

OUT="$ROOT/sessions/$(date +%Y%m%d-%H%M%S)"
mkdir -p "$OUT"
echo "Session folder: $OUT"
echo "On the watch: Broadcast Heart Rate must be on."

"$PY" "$REF/garmin_hr.py" ${GARMIN_ARGS:-} --csv "$OUT/garmin.csv" > "$OUT/garmin.log" 2>&1 &
GPID=$!
# wait until the watch delivers values before starting HeartScope
for i in $(seq 1 60); do
  [ "$(wc -l 2>/dev/null < "$OUT/garmin.csv" || echo 0)" -ge 3 ] && break
  kill -0 $GPID 2>/dev/null || { echo "watch logger stopped:"; cat "$OUT/garmin.log"; exit 1; }
  [ $((i % 5)) = 1 ] && tail -1 "$OUT/garmin.log"
  sleep 1
done
if [ "$(wc -l 2>/dev/null < "$OUT/garmin.csv" || echo 0)" -lt 3 ]; then
  echo "No heart rate from the watch after 60 s. Check Broadcast Heart Rate and Bluetooth permission."
  kill $GPID 2>/dev/null; exit 1
fi
echo "Watch connected: $(tail -1 "$OUT/garmin.log")"
echo "Starting HeartScope. Keep still, Ctrl-C to finish."

trap '' INT        # Ctrl-C stops heartbeat (it handles SIGINT) but not this script
"$HB" --csv "$OUT/heartscope.csv" --record "$OUT/heartscope.wav" "$@"
trap - INT
kill -TERM $GPID 2>/dev/null; wait $GPID 2>/dev/null

echo
"$PY" "$REF/pair.py" "$OUT/heartscope.csv" "$OUT/garmin.csv" "$OUT/paired.csv"
echo "Files in $OUT"
