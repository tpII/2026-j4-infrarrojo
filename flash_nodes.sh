#!/usr/bin/env bash
# Compila y flashea los nodos con arduino-cli.
# Solo se flashean los nodos cuyo puerto se indique:
#
#   PORT_A=COM5 PORT_B=COM6 PORT_C=COM7 ./flash_nodes.sh     # Windows (Git Bash)
#   PORT_A=/dev/cu.usbmodem112101 ./flash_nodes.sh           # macOS
#
# Procedimiento completo y particularidades de la ESP32: docs/registro_flasheo.md
set -e

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
FQBN_UNO="arduino:avr:uno"
FQBN_ESP32="esp32:esp32:d1_uno32"

flash() {
    local nombre="$1" sketch="$2" fqbn="$3" port="$4" verify="$5"
    echo "=========================================="
    echo " Flasheando $nombre en $port"
    echo "=========================================="
    arduino-cli compile --fqbn "$fqbn" "$REPO/$sketch"
    arduino-cli upload -p "$port" --fqbn "$fqbn" $verify "$REPO/$sketch"
    echo " $nombre flasheado."
    echo ""
}

if [ -z "$PORT_A" ] && [ -z "$PORT_B" ] && [ -z "$PORT_C" ]; then
    echo "Indicar al menos un puerto: PORT_A, PORT_B o PORT_C (ver el encabezado del script)."
    exit 1
fi

[ -n "$PORT_A" ] && flash "Nodo A (0x1)" node_A "$FQBN_UNO"   "$PORT_A" --verify
[ -n "$PORT_B" ] && flash "Nodo B (0x2)" node_B "$FQBN_UNO"   "$PORT_B" --verify
[ -n "$PORT_C" ] && flash "Nodo C (0x3)" node_C "$FQBN_ESP32" "$PORT_C"

echo "Listo."
