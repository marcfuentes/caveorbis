#!/usr/bin/env bash
# Tests each supported game: boots it, plays it with scripted inputs, saves screenshots and audio, restores a saved
# state and applies automatic filters (the process exits cleanly, the picture has colors, the audio is neither
# silent nor continuously clipping, and the restored state gives the same result).
# This is a filter; it does NOT replace looking at the screenshots.
#   tools/check_games.sh <folder_with_zips> [output=/tmp/caveorbis_check] [game...]
set -u
ROMS=${1:?usage: tools/check_games.sh <roms_folder> [output] [game...]}
OUT=${2:-/tmp/caveorbis_check}
shift; [ $# -gt 0 ] && shift
BIN="$(cd "$(dirname "$0")/.." && pwd)/build-pc/caveorbis_pc"
[ -x "$BIN" ] || { echo "missing $BIN (run: cmake --build build-pc)"; exit 2; }
mkdir -p "$OUT"

# Frame at which each game accepts the coin (after its boot sequence)
coin_frame() {
  case $1 in
    donpachi) echo 1000;; ddonpach) echo 2100;; dfeveron) echo 1400;; esprade) echo 2700;; guwange) echo 2300;;
    *) echo 4000;;   # CV1000 boards boot slower
  esac
}
GAMES=("$@"); [ ${#GAMES[@]} -gt 0 ] || GAMES=(donpachi ddonpach dfeveron esprade guwange mushisam ibara deathsml espgal2 futari15 pinkswts mmpork ddpdfk akatana ddpsdoj)
fail=0
for g in "${GAMES[@]}"; do
  zip=$(find "$ROMS" -name "$g.zip" 2>/dev/null | head -1)
  if [ -z "$zip" ]; then echo "SKIP   $g (no $g.zip in $ROMS)"; continue; fi
  c=$(coin_frame "$g"); frames=$((c + 3000))
  # coin, start, character selection, held shot and movement
  P=(--press "$c:8:80" --press "$((c+60)):8:100" --press "$((c+160)):8:10" --press "$((c+260)):8:10" --press "$((c+360)):8:10" --press "$((c+460)):8:10")
  for ((i = c + 500; i < frames; i += 8)); do P+=(--press "$i:4:10"); done
  P+=(--press "$((c+600)):60:4" --press "$((c+900)):60:8" --press "$((c+1200)):60:4" --press "$((c+1500)):8:20" \
      --press "$((c+1800)):80:1" --press "$((c+2100)):80:2" --press "$((c+2400)):70:8")
  shots=(); for f in 200 700 1100 1700 2300 2999; do shots+=(--shot "$((c+f)):$OUT/$g-$f.bmp"); done
  if ! "$BIN" "$zip" "$frames" "${shots[@]}" "${P[@]}" --wav "$OUT/$g.wav" >"$OUT/$g.log" 2>&1; then
    echo "FAIL   $g: $(tail -1 "$OUT/$g.log")"; fail=1; continue
  fi
  state=$("$BIN" "$zip" 1 --check-state "$((c+1500)):600" "${P[@]}" 2>&1 | tail -1)
  res=$(python3 -I - "$OUT/$g.wav" "$OUT"/"$g"-*.bmp <<'PY'
import sys, wave, array
colors = 0
for f in sys.argv[2:]:
    b = open(f, 'rb').read()[54:]
    colors = max(colors, len({b[i:i+4] for i in range(0, len(b), 4)}))
w = wave.open(sys.argv[1]); a = array.array('h', w.readframes(w.getnframes()))
peak = max(map(abs, a)) if a else 0
sat = sum(1 for x in a if abs(x) >= 32767)
ok = colors >= 16 and peak > 200 and sat < len(a) // 50
print(('OK    ' if ok else 'FAIL  ') + f'colors={colors} audio_peak={peak} clipped={sat}')
PY
)
  case "$state" in OK*) st="state OK";; *) st="state FAIL ($state)"; res="FAIL  ${res#* }";; esac
  echo "$res  $st  $g   (screenshots: $OUT/$g-*.bmp)"
  case "$res" in OK*) ;; *) fail=1;; esac
done
exit $fail
