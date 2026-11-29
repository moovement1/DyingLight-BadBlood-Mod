r"""Builds equip_anim_sounds.bin, the Bad Blood sounds the plugin adds to Dying Light's sound bank on its own
(installer.cpp, at game start): no Python and no Bad Blood needed on the player's machine.

File layout (little endian):
  char[8]  "EQASND01"
  char[32] target bank name, zero padded (all_in_maps_2: DW\Data\all_in_maps_2.csb)
  u32      sound count
  per sound: 88-byte bank entry (name[64], offset, size, ...; offset and size are rewritten on install),
             u32 data size, the FSB5 data

Usage: py make_sound_pack.py --bb "<Dying Light Bad Blood>" [--out equip_anim_sounds.bin]
"""
import argparse, os, struct, sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from add_bb_sounds import SOUNDS, read_bank  # noqa: E402

BANK = 'all_in_maps_2'


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--bb', required=True)
    ap.add_argument('--out', default=os.path.join(os.path.dirname(os.path.abspath(__file__)), 'equip_anim_sounds.bin'))
    a = ap.parse_args()
    data_dir = os.path.join(a.bb, 'DW', 'Data')
    banks = sorted(f for f in os.listdir(data_dir) if f.startswith('all_in_maps_') and f.endswith('.csb'))
    out = bytearray(b'EQASND01' + BANK.encode().ljust(32, b'\0') + struct.pack('<I', len(SOUNDS)))
    for name in SOUNDS:
        for f in banks:
            bb = open(os.path.join(data_dir, f), 'rb').read()
            hit = [e for e in read_bank(bb)[2] if e[0] == name.encode()]
            if hit:
                _n, off, size, rec = hit[0]
                blob = bb[off:off + size]
                assert blob[:4] == b'FSB5', name
                out += rec + struct.pack('<I', size) + blob
                print('[ADD] %s from %s (%d bytes)' % (name, f, size))
                break
        else:
            sys.exit(name + ' not found in Bad Blood banks')
    open(a.out, 'wb').write(out)
    print('[OK] %s, %d bytes' % (a.out, len(out)))


if __name__ == '__main__':
    main()
