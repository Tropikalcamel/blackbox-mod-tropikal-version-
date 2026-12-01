#!/bin/sh
# Package the sequencer build for the unit: ./release.sh "SEQ 0e"  ->  ../flash-seq-0e/ + ../seq-0e-patcher.html
# Run it after check.sh. It refuses a build that check.sh or test_image.py would not pass, a name that is not the
# one the image carries, and a folder that already exists (0d was once an unrelated build).
set -e
cd "$(dirname "$0")"
NAME="$1"
[ -n "$NAME" ] || { echo "usage: ./release.sh \"SEQ 0e\""; exit 1; }
VER=$(echo "$NAME" | sed 's/^SEQ //')
DIR="../flash-seq-$VER"
[ ! -e "$DIR" ] || { echo "$DIR already exists: pick the next version"; exit 1; }
python3 test_image.py > out/test_image.py.log || { grep -v '^PASS' out/test_image.py.log; exit 1; }
IMG=$(ls out/*seqmod*cave/BLACKBOX.bin)
grep -aq "$NAME" "$IMG" || { echo "the image does not carry \"$NAME\" (src/cpu.c SEQ_NAME)"; exit 1; }
mkdir "$DIR"
cp "$IMG" out/BBEXTRA.BIN "$DIR"/
cmp -s "$IMG" "$DIR/BLACKBOX.bin" && cmp -s out/BBEXTRA.BIN "$DIR/BBEXTRA.BIN"
python3 make_patch.py "$DIR/BLACKBOX.bin" "$NAME" --extra out/BBEXTRA.BIN | tail -1
python3 make_standalone.py "docs/blackbox-mod-seq-$VER.json" "../seq-$VER-patcher.html" | tail -1
echo "released $NAME: $DIR ($(wc -c < "$DIR/BLACKBOX.bin") bytes)"
