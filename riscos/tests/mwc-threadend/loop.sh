#!/bin/sh
# RISC OS port, copyright David Sharp 2026.
# Runs threadend on a Pi (Rorth target $RO_RUN_TARGET, under this session's lease) again and again
# with MWC loaded and UnixLib$CtxCheck 1, keeping every run's output and, for a run that doesn't
# PASS, *MWCInfo and UnixLib's <Wimp$ScrapDir>.ULCtxCheck report. Reboots after each failure.
#   riscos/tests/mwc-threadend/loop.sh <runs> <seconds> <at once> <outdir> [extra * commands;...]
# Prints one line a run; a summary at the end.
RUNS=$1 SECS=$2 AT=$3 OUT=$4 EXTRA=$5
RR=tools/rr
mkdir -p "$OUT"
setup() {
  $RR reboot >/dev/null 2>&1; sleep 5
  $RR cmd 'Set RISC3D$HUD off' >/dev/null 2>&1
  $RR cmd 'RMLoad MWCTest.Pi4' >/dev/null 2>&1
  $RR cmd 'Set UnixLib$CtxCheck 1' >/dev/null 2>&1
  if [ -n "$EXTRA" ]; then
    echo "$EXTRA" | tr ';' '\n' | while read -r c; do [ -n "$c" ] && $RR cmd "$c" >/dev/null 2>&1; done
  fi
}
pass=0 fail=0
setup
i=1
while [ $i -le "$RUNS" ]; do
  f="$OUT/run$i.txt"
  $RR cmd --timeout $((SECS + 60)) "MWCTest.threadend $SECS $AT" > "$f" 2>&1
  if grep -q "^PASS" "$f"; then
    pass=$((pass + 1)); echo "run $i: PASS ($(grep '^PASS' "$f" | cut -c7-80))"
  else
    fail=$((fail + 1))
    echo "run $i: FAIL, last lines:"; tail -4 "$f" | sed 's/^/    /'
    $RR cmd 'MWCInfo' > "$OUT/run$i.mwcinfo.txt" 2>&1
    $RR get '<Wimp$ScrapDir>.ULCtxCheck' "$OUT/run$i.ULCtxCheck" >/dev/null 2>&1 && echo "    ULCtxCheck saved"
    $RR cmd 'Delete <Wimp$ScrapDir>.ULCtxCheck' >/dev/null 2>&1
    setup
  fi
  i=$((i + 1))
done
echo "summary: $pass PASS, $fail FAIL of $RUNS ($SECS s each, $AT at once)"
