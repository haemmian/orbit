Debug files for the failed 1.1 -> 1.4 wireless update (23 Dec 2026).
coredump.bin: raw 64 KB read from 0xFF0000 on Orbit before re-flashing (app SHA 21402106b, the CI 1.4).
coredump-decoded-rebuild-elf.txt: decoded with a LOCAL rebuild of 0faf76a (SHA check patched out).
  IRAM/ROM frames are valid, flash (0x42...) frames are not.
v14-usb-boot.log: 1.4 flashed by cable, 215 s, no restart.
running-before-1.4.log: 1.1 log before re-flashing.
