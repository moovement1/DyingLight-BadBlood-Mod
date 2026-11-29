r"""Copies sounds from Dying Light: Bad Blood's sound banks into Dying Light's (DW\Data\*.csb), for animation events
that name a sound only Bad Blood has (PlaySound23D / PlaySound2DExternal find a sound by its name in the loaded banks).

Bank layout (both games, version 2):
  0x00  0x40 zero bytes
  0x40  u32 first entry offset (0x4C), u32 sound count, u32 version (2)
  0x4C  count x 88-byte entries: char name[64], u32 data offset (from the file start), u32 data size, u32 channels?,
        u32 samples, u32 milliseconds, u32 loop/stream flag
  then each sound's data, one FSB5 blob (Vorbis).
Adding a sound: one more entry at the end of the table (every data offset moves 88 bytes), its FSB5 at the end.

Usage: py add_bb_sounds.py --game "<Dying Light>" --bb "<Dying Light Bad Blood>" [--bank all_in_maps_2]
       [--restore]
The original bank is kept as <bank>.csb.equip_anim_backup (written once); the script always starts from it.
"""
import argparse, os, shutil, struct, sys

# Bad Blood sounds the mod's animation events use
SOUNDS = (
    'm_fpp_fists_examine',   # the fists' inspect (FPP_Fist_BodyLoot_Mod_Upgrade_weapon_preview), the hand clap
)
HEADER = 0x40
ENTRY = 88


def read_bank(data):
    first, count, version = struct.unpack_from('<3I', data, HEADER)
    if first != HEADER + 12 or version != 2:
        raise ValueError('unknown bank layout: first entry 0x%X, version %d' % (first, version))
    entries = []
    for k in range(count):
        e = first + k * ENTRY
        name = data[e:e + 64].split(b'\0')[0]
        off, size = struct.unpack_from('<2I', data, e + 64)
        entries.append((name, off, size, data[e:e + ENTRY]))
    data_start = first + count * ENTRY
    if min(off for _n, off, _s, _r in entries) != data_start or data[data_start:data_start + 4] != b'FSB5':
        raise ValueError('table end 0x%X is not the first sound' % data_start)
    return first, count, entries


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True)
    ap.add_argument('--bb', required=True)
    ap.add_argument('--bank', default='all_in_maps_2')
    ap.add_argument('--restore', action='store_true')
    a = ap.parse_args()
    dst = os.path.join(a.game, 'DW', 'Data', a.bank + '.csb')
    backup = dst + '.equip_anim_backup'
    if not os.path.isfile(backup):
        shutil.copyfile(dst, backup)
        print('[BACKUP] ' + backup)
    if a.restore:
        shutil.copyfile(backup, dst)
        print('[RESTORE] ' + dst)
        return

    src = open(backup, 'rb').read()
    first, count, entries = read_bank(src)
    have = {n for n, _o, _s, _r in entries}

    bb_add = []  # (record, blob)
    bb_banks = [f for f in os.listdir(os.path.join(a.bb, 'DW', 'Data'))
                if f.startswith('all_in_maps_') and f.endswith('.csb')]
    for name in SOUNDS:
        key = name.encode()
        if key in have:
            print('[HAVE]  %s already in %s' % (name, a.bank))
            continue
        for f in sorted(bb_banks):
            bb = open(os.path.join(a.bb, 'DW', 'Data', f), 'rb').read()
            _f, _c, bb_entries = read_bank(bb)
            hit = [e for e in bb_entries if e[0] == key]
            if hit:
                _n, off, size, rec = hit[0]
                blob = bb[off:off + size]
                if blob[:4] != b'FSB5':
                    sys.exit('%s in %s is not an FSB5 blob' % (name, f))
                bb_add.append((rec, blob))
                print('[ADD]   %s from Bad Blood %s (%d bytes)' % (name, f, size))
                break
        else:
            sys.exit('%s not found in Bad Blood banks' % name)

    n = count + len(bb_add)
    shift = len(bb_add) * ENTRY
    out = bytearray(src[:HEADER])
    out += struct.pack('<3I', first, n, 2)
    for _name, off, size, rec in entries:
        r = bytearray(rec)
        struct.pack_into('<I', r, 64, off + shift)
        out += r
    end = len(src) + shift  # new sounds go after the existing data
    for rec, blob in bb_add:
        r = bytearray(rec)
        struct.pack_into('<2I', r, 64, end, len(blob))
        out += r
        end += len(blob)
    out += src[first + count * ENTRY:]
    for _rec, blob in bb_add:
        out += blob

    # check: every sound of the new table is a FSB5 of the recorded size
    _f, c2, e2 = read_bank(bytes(out))
    assert c2 == n
    for name, off, size, _r in e2:
        assert out[off:off + 4] == b'FSB5', name
    tmp = dst + '.equip_anim_new'
    open(tmp, 'wb').write(out)
    os.replace(tmp, dst)
    print('[OK]    %s: %d -> %d sounds, %d bytes' % (dst, count, n, len(out)))


if __name__ == '__main__':
    main()
