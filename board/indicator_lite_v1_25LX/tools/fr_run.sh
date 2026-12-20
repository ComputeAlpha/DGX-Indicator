#!/bin/bash
# placed board -> fr_prep (DSN) -> Freerouting -> fr_finish (SES + pours) -> DRC
# usage: tools/fr_run.sh WORKDIR   env: SRC=placed board, MP=max passes (40), FRTIME=timeout s (1200)
set -e
T=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$T"); W=${1:?work dir}
JAVA=${JAVA:-/usr/lib/jvm/java-25-openjdk-amd64/bin/java}
JAR=${JAR:-$HOME/.local/share/kicad/10.0/3rdparty/plugins/app_freerouting_kicad-plugin/jar/freerouting-2.6.0.jar}
mkdir -p "$W"
cp "${SRC:-$P/indicator_lite_v1_25LX.kicad_pcb}" "$W/b.kicad_pcb"
SRCB="${SRC:-$P/indicator_lite_v1_25LX.kicad_pcb}"; cp "${SRCB%.kicad_pcb}.layout.json" "$W/b.layout.json"
cp "$P/indicator_lite_v1_25LX.kicad_pro" "$W/b.kicad_pro"
python3 -I "$T/fr_prep.py" "$W/b.kicad_pcb" "$W/b.dsn" 2>&1 | grep -v swig
[ -n "$NOGND" ] && python3 -I "$T/fr_dsn.py" "$W/b.dsn"
rm -f "$W/b.ses"
timeout ${FRTIME:-1200} "$JAVA" -jar "$JAR" -de "$W/b.dsn" -do "$W/b.ses" \
    --router.autorouter.max_passes=${MP:-40} --gui.enabled=false > "$W/fr.log" 2>&1 || true
grep -E "Stopping the auto-router|Job .* finished|unrouted" "$W/fr.log" | cut -c1-220 | tail -5 || true
test -s "$W/b.ses"
python3 -I "$T/fr_finish.py" "$W/b.kicad_pcb" "$W/b.ses" 2>&1 | grep -v swig
kicad-cli pcb drc --format json --severity-all --schematic-parity -o "$W/drc.json" "$W/b.kicad_pcb" >/dev/null 2>&1 || true
python3 -I "$T/drc_sum.py" "$W/drc.json"
