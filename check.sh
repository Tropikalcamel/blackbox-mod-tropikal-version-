#!/bin/sh
# Build the cave, patch the image with every set, run every test suite (side by side); prints only failures and the
# image's sha.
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
# The suites run side by side, CHECK_JOBS at a time (default: the CPU count, at most 8). They are independent: each
# only reads out/ and writes its own out/<suite>.log (test_layout compiles into a temp folder). The slowest start
# first, so the run takes about as long as the slowest suite (test_confetti, with the alignment trap) instead of the sum.
SLOW="test_confetti.py test_munchi.py test_savexml.py test_relapse.py"
JOBS=${CHECK_JOBS:-$(n=$(nproc 2>/dev/null || echo 4); [ "$n" -gt 8 ] && n=8; echo "$n")}
rm -f out/test_*.py.rc
{ for t in $SLOW; do [ -f "$t" ] && echo "$t"; done
  for t in test_*.py; do case " $SLOW " in *" $t "*) ;; *) echo "$t" ;; esac; done
} | PY="$PY" xargs -P "$JOBS" -I{} sh -c '"$PY" "$1" > "out/$1.log" 2>&1; echo $? > "out/$1.rc"' _ {}
bad=0 known=0
for t in test_*.py; do
  [ "$(cat "out/$t.rc" 2>/dev/null)" = 0 ] && continue
  case "$KNOWN" in
    *" $t "*) known=$((known + 1)); echo "known   $t" ;;
    *) bad=$((bad + 1)); echo "FAILED  $t"; grep -v '^PASS' "out/$t.log" | head -20 ;;
  esac
done
echo "$(ls test_*.py | wc -l | tr -d ' ') suites: $bad UNEXPECTED failure(s), $known known environmental"
[ $bad -eq 0 ]
