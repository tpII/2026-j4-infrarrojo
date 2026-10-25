# Backup de los Arduino Uno — 2026-10-25

Flash completa (32 KiB, incluido el bootloader Optiboot) leída por bootloader con
avrdude 8.0.0-arduino1, antes de cargar el firmware nuevo. Se leyó dos veces cada placa;
las dos lecturas coincidieron y también coinciden con el backup del 2026-10-15.
Contiene el firmware del commit `f4df7e8`.

| Archivo | Nodo | Puerto | N.º de serie USB | sha256 |
|---------|------|--------|------------------|--------|
| `nodeA_0x1_flash.bin` | A (0x1) | COM10 | 5533034373135130A022 | `6915c096ada9b6d964e47c1e2e6e0aced15405f003666c9f586d865d5869b286` |
| `nodeB_0x2_flash.bin` | B (0x2) | COM5  | 557363135373515111E1 | `6c347d8c855b3075bf5227e75a79536ca14733105c771616042d6c0ecc176af2` |

La EEPROM no se puede leer por bootloader, y flashear por bootloader no la modifica.

## Restaurar

```sh
AD="$LOCALAPPDATA/Arduino15/packages/arduino/tools/avrdude/8.0.0-arduino1"
"$AD/bin/avrdude.exe" -C "$AD/etc/avrdude.conf" -p atmega328p -c arduino -P COM10 -b 115200 \
  -U flash:w:nodeA_0x1_flash.bin:r
```

Para el nodo B, usar COM5 y `nodeB_0x2_flash.bin`. El bootloader (0x7E00–0x7FFF) no se
reescribe por bootloader; queda el que ya tiene la placa, que es el mismo.
