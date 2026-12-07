#!/bin/bash
# HeartScope vs. Garmin watch: logs both side by side, then pairs them (reference/compare_session.sh).
# Each session folder also gets session_info.txt (mic, speaker, tones, amp, length, your note).
cd "/Users/meir/Desktop/projects/sonar-hackathon/5-heartscope/heartbeat"
echo "HeartScope vs. Garmin - validation session (prototype, not a medical device)"
echo "On the watch: Broadcast Heart Rate must be on."
echo
echo "Building (quietly)..."
cmake --build build -j > build.log 2>&1 || { echo "Build failed, see heartbeat/build.log"; read -p "Press Enter to close"; exit 1; }
LIST="$(./build/heartbeat --list)"
echo "$LIST"
echo
read -p "Mic number (Enter = default): " MIC
read -p "Speaker number (Enter = default): " SPK
read -p "Seconds to record (Enter = 120): " SECS
read -p "Note for this session (e.g. breath held, 30 cm): " NOTE
SECS="${SECS:-120}"
TONES="16000,16500"   # MacBook Air speaker is much weaker at 18 kHz
AMP="0.2"
ARGS=(--tones "$TONES" --amp "$AMP" --seconds "$SECS")
[ -n "$MIC" ] && ARGS+=(--mic "$MIC")
[ -n "$SPK" ] && ARGS+=(--spk "$SPK")

# device name for a number in the Microphones:/Speakers: section of --list (or the "(default)" one)
devname() { echo "$LIST" | awk -v sec="$1" -v n="$2" '
  /^Microphones:/ {s="mic"; next} /^Speakers:/ {s="spk"; next}
  s==sec { line=$0; sub(/^ +/, "", line); split(line, a, ": ");
           if ((n != "" && a[1] == n) || (n == "" && line ~ /\(default\)/)) { sub(/^[0-9]+: /, "", line); print line; exit } }'; }

MARK="$(mktemp)"
reference/compare_session.sh "${ARGS[@]}"
SESSION="$(find sessions -mindepth 1 -maxdepth 1 -type d -newer "$MARK" | sort | tail -1)"
rm -f "$MARK"
if [ -n "$SESSION" ]; then
  {
    echo "date:     $(date '+%Y-%m-%d %H:%M:%S')"
    echo "mic:      ${MIC:-default} - $(devname mic "$MIC")"
    echo "speaker:  ${SPK:-default} - $(devname spk "$SPK")"
    echo "tones:    $TONES Hz"
    echo "amp:      $AMP"
    echo "seconds:  $SECS"
    echo "note:     $NOTE"
  } > "$SESSION/session_info.txt"
  echo "Saved $SESSION/session_info.txt"
fi
echo
read -p "Press Enter to close"
