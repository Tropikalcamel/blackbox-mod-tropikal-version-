#!/bin/sh
# Build the cave, patch the image with every set, run every test suite (side by side); prints only failures and the
# image's sha.
# ./check.sh --fast : same build and patches, but only the core suites plus the ones in fast.list (one path per
# line, # comments allowed). The known environmental suites are skipped. Plain ./check.sh runs every root test_*.py.
cd "$(dirname "$0")"
FAST=0
[ "$1" = "--fast" ] && FAST=1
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
# tests/test_b2_calls.py is in the core again: its ALLOW list was reviewed 2026-12-17.
CORE="test_patchtargets.py test_param_ids.py test_id_collisions.py test_registry.py tests/test_b2_calls.py"
if [ $FAST = 1 ]; then
  SUITES="$CORE $(sed 's/#.*//' fast.list 2>/dev/null | tr '\n' ' ')"
  for k in $KNOWN; do SUITES=$(echo " $SUITES " | sed "s# $k # #g"); done
else
  SUITES=$(ls test_*.py)
fi
JOBS=${CHECK_JOBS:-$(n=$(nproc 2>/dev/null || echo 4); [ "$n" -gt 8 ] && n=8; echo "$n")}
rm -f out/test_*.py.rc out/test_*.py.sec
{ for t in $SLOW; do case " $SUITES " in *" $t "*) echo "$t" ;; esac; done
  for t in $SUITES; do case " $SLOW " in *" $t "*) ;; *) echo "$t" ;; esac; done
} | PY="$PY" xargs -P "$JOBS" -I{} sh -c 'b=$(basename "$1"); s=$(date +%s); "$PY" "$1" > "out/$b.log" 2>&1; echo $? > "out/$b.rc"; echo $(( $(date +%s) - s )) > "out/$b.sec"' _ {}
bad=0 known=0 n=0
for p in $SUITES; do
  t=$(basename "$p"); n=$((n + 1))
  [ "$(cat "out/$t.rc" 2>/dev/null)" = 0 ] && continue
  case "$KNOWN" in
    *" $t "*) known=$((known + 1)); echo "known   $t" ;;
    *) bad=$((bad + 1)); echo "FAILED  $t"; grep -v '^PASS' "out/$t.log" | head -20 ;;
  esac
done
echo "slowest suites (seconds):"; for p in $SUITES; do t=$(basename "$p"); echo "$(cat "out/$t.sec" 2>/dev/null || echo 0) $t"; done | sort -rn | head -6
total=$(ls test_*.py | wc -l | tr -d ' ')
[ $FAST = 1 ] && echo "FAST: $n of $total suites run (known environmental skipped)"
echo "$n suites: $bad UNEXPECTED failure(s), $known known environmental"
[ $bad -eq 0 ]
