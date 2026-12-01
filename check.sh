#!/bin/sh
# Build the cave, patch the image with every set, run every test suite; prints only failures and the image's sha.
cd "$(dirname "$0")"
./build.sh || exit 1
python3 patch.py solo slice duck chord cond filter cpu od comp seqfix fx2 munchi master fault cave | tail -1
python3 patch.py solo slice duck chord cond filter cpu od comp seqfix seqmod fx2 munchi master fault cave | tail -1   # the sequencer build (test_seqmod.py)
PY=.venv/bin/python
[ -x "$PY" ] || PY=python3               # needs unicorn, capstone and numpy
[ -f host/libdsp.dylib ] || sh host/build.sh     # the Mac build of the DSP, which several suites hold the firmware's against
# Suites that cannot run on this Windows PC (no scipy / clang / the Mac DSP build): listed apart, so a real failure
# does not hide among them (test_cpu and test_b2load once did, among 8 others, with "SEQ 0c.10").
KNOWN=" test_clipper.py test_filter.py test_insert.py test_machine.py test_motion.py test_stretch.py test_tapescam.py test_transient.py "
bad=0 known=0
for t in test_*.py; do
  "$PY" "$t" > "out/$t.log" 2>&1 && continue
  case "$KNOWN" in
    *" $t "*) known=$((known + 1)); echo "known   $t" ;;
    *) bad=$((bad + 1)); echo "FAILED  $t"; grep -v '^PASS' "out/$t.log" | head -20 ;;
  esac
done
echo "$(ls test_*.py | wc -l | tr -d ' ') suites: $bad UNEXPECTED failure(s), $known known environmental"
[ $bad -eq 0 ]
