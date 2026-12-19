#!/bin/bash
# Second Freerouting pass on an already routed board: everything on it stays fixed,
# only the connections still open get routed.
# usage: tools/fr_pass2.sh ROUTED.kicad_pcb WORKDIR   (layout.json/.kicad_pro taken from the project)
set -e
T=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$T"); SRC=${1:?routed board}; W=${2:?work dir}
JAVA=${JAVA:-/usr/lib/jvm/java-25-openjdk-amd64/bin/java}
JAR=${JAR:-$HOME/.local/share/kicad/10.0/3rdparty/plugins/app_freerouting_kicad-plugin/jar/freerouting-2.6.0.jar}
mkdir -p "$W"
cp "$SRC" "$W/b.kicad_pcb"
cp "$P/indicator_v1_640LX.layout.json" "$W/b.layout.json"
cp "$P/indicator_v1_640LX.kicad_pro" "$W/b.kicad_pro"
# the back GND pour is re-made by the post stage; out of the way while routing
python3 -I - "$W/b.kicad_pcb" <<'PY' 2>&1 | grep -v swig
import sys, pcbnew
b = pcbnew.LoadBoard(sys.argv[1])
zs = [z for z in b.Zones() if not z.GetIsRuleArea() and z.GetLayer() == pcbnew.B_Cu
      and z.GetNetname() == 'GND' and z.GetAssignedPriority() == 0]
for z in zs:
    b.Remove(z)
pcbnew.SaveBoard(sys.argv[1], b, True)
print('back GND pour removed:', len(zs))
PY
FR_PASS2=1 python3 -I "$T/fr_prep.py" "$W/b.kicad_pcb" "$W/b.dsn" 2>&1 | grep -v swig
rm -f "$W/b.ses"
timeout ${FRTIME:-3600} "$JAVA" -jar "$JAR" -de "$W/b.dsn" -do "$W/b.ses" \
    --router.autorouter.max_passes=${MP:-60} --gui.enabled=false > "$W/fr.log" 2>&1 || true
grep -E "Stopping the auto-router|Job .* finished" "$W/fr.log" | cut -c1-220 || true
test -s "$W/b.ses"
python3 -I "$T/fr_finish.py" "$W/b.kicad_pcb" "$W/b.ses" 2>&1 | grep -v swig
python3 -I "$T/fr_stage.py" post "$W/b.kicad_pcb" 2>&1 | grep -v swig | tail -4 | cut -c1-600
python3 -I "$T/fr_gnd_islands.py" "$W/b.kicad_pcb" 2>&1 | grep -v "swig/python"
kicad-cli pcb drc --format json --severity-all -o "$W/drc.json" "$W/b.kicad_pcb" >/dev/null 2>&1 || true
python3 -I "$T/fr_fix_thermals.py" "$W/b.kicad_pcb" "$W/drc.json" 2>&1 | grep -v swig
kicad-cli pcb drc --format json --severity-all -o "$W/drc.json" "$W/b.kicad_pcb" >/dev/null 2>&1 || true
python3 -I "$T/drc_sum.py" "$W/drc.json"
