#!/bin/bash
# Back-side routing flow:
#   placed board -> fr_u1_esd -> fr_u2_en -> fr_u4_ep -> fr_stage pre -> fr_5v_bezel -> fr_prep (DSN) -> Freerouting -> fr_finish (SES) -> fr_stage post -> DRC
# input: the placed board written by build_board.py (run that first)
# usage: tools/fr_run.sh WORKDIR        (WORKDIR gets b.kicad_pcb, b.dsn, b.ses, fr.log, drc.json)
# env:   SRC=placed board (default: the project board)  MP=max passes (60)  FRTIME=timeout s (3600)  JAVA=java 25 binary
set -e
T=$(cd "$(dirname "$0")" && pwd); P=$(dirname "$T"); W=${1:?work dir}
JAVA=${JAVA:-/usr/lib/jvm/java-25-openjdk-amd64/bin/java}
JAR=${JAR:-$HOME/.local/share/kicad/10.0/3rdparty/plugins/app_freerouting_kicad-plugin/jar/freerouting-2.6.0.jar}
mkdir -p "$W"
cp "${SRC:-$P/indicator_v1_640LX.kicad_pcb}" "$W/b.kicad_pcb"   # SRC= another placed board
cp "$P/indicator_v1_640LX.layout.json" "$W/b.layout.json"
cp "$P/indicator_v1_640LX.kicad_pro" "$W/b.kicad_pro"
python3 -I "$T/fr_u1_esd.py" "$W/b.kicad_pcb" 2>&1 | grep -v swig
python3 -I "$T/fr_u2_en.py" "$W/b.kicad_pcb" 2>&1 | grep -v swig
python3 -I "$T/fr_u4_ep.py" "$W/b.kicad_pcb" 2>&1 | grep -v swig
python3 -I "$T/fr_stage.py" pre "$W/b.kicad_pcb" 2>&1 | grep -v swig | tail -3
python3 -I "$T/fr_5v_bezel.py" "$W/b.kicad_pcb" 2>&1 | grep -v swig
python3 -I "$T/fr_prep.py" "$W/b.kicad_pcb" "$W/b.dsn" 2>&1 | grep -v swig
rm -f "$W/b.ses"
timeout ${FRTIME:-3600} "$JAVA" -jar "$JAR" -de "$W/b.dsn" -do "$W/b.ses" \
    --router.autorouter.max_passes=${MP:-60} --gui.enabled=false > "$W/fr.log" 2>&1 || true
grep -E "Stopping the auto-router|Job .* finished" "$W/fr.log" | cut -c1-220 || true
test -s "$W/b.ses"
python3 -I "$T/fr_finish.py" "$W/b.kicad_pcb" "$W/b.ses" 2>&1 | grep -v swig
python3 -I "$T/fr_stage.py" post "$W/b.kicad_pcb" 2>&1 | grep -v swig | tail -4 | cut -c1-600
python3 -I "$T/fr_gnd_islands.py" "$W/b.kicad_pcb" 2>&1 | grep -v "swig/python"
kicad-cli pcb drc --format json --severity-all -o "$W/drc.json" "$W/b.kicad_pcb" >/dev/null 2>&1 || true
python3 -I "$T/drc_sum.py" "$W/drc.json"
# starved thermals -> solid connection, then the final DRC
python3 -I "$T/fr_fix_thermals.py" "$W/b.kicad_pcb" "$W/drc.json" 2>&1 | grep -v swig
kicad-cli pcb drc --format json --severity-all -o "$W/drc.json" "$W/b.kicad_pcb" >/dev/null 2>&1 || true
python3 -I "$T/drc_sum.py" "$W/drc.json"
