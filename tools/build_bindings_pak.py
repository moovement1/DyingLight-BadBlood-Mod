r"""Adds the mod's two key bindings to Dying Light's Options > Controls (Actions page):
  Parry          _ACTION_UNUSED        (0xBD), default X
  Inspect weapon _ACTION_ADMIRE_WEAPON (0xC4), default Y
Dying Light names both actions but never handles them (player input switch FUN_180B980C0: default case), so the
plugin (equip_anim.asi, hook of that function) is the only one that reacts to them.

The script patches data/scripts/inputs/inputs_keyboard.scr inside the highest DW\DataN.pak that has it (Data0.pak, or
another mod's pak such as Night Runner's Data3.pak, whose own changes are kept). A separate Data4.pak is not read by
the game. The pak is backed up once as <pak>.equip_anim_backup; every run starts from that backup, --remove puts it
back. Marker file in the patched pak: data/scripts/inputs/equip_anim_bindings.txt.

Usage: py build_bindings_pak.py --game "<Dying Light>" [--remove]
"""
import argparse, os, re, shutil, sys, zipfile

SCR = 'data/scripts/inputs/inputs_keyboard.scr'
MARK = 'data/scripts/inputs/equip_anim_bindings.txt'
TAG = '// equip_anim'

ADD_ACTIONS = (
    '            ' + TAG + ': Bad Blood parry and weapon inspect (actions Dying Light never handles; equip_anim.asi does)\n'
    '            AddAction(_ACTION_UNUSED,                           EInputTarget_Player, EInputDevice_Keyboard, false, EKey__X, false, false);\n'
    '            AddAction(_ACTION_ADMIRE_WEAPON,                    EInputTarget_Player, EInputDevice_Keyboard, false, EKey__Y, false, false);\n')
LAYOUTS = (
    '    ' + TAG + '\n'
    '    LayoutKeybinding("Keybinding_EquipAnimParry", _CATEGORY_HUMAN, _COLLIDE_HUMAN)\n'
    '    {\n'
    '        Action(_ACTION_UNUSED);\n'
    '    }\n'
    '\n'
    '    LayoutKeybinding("Keybinding_EquipAnimInspect", _CATEGORY_HUMAN, _COLLIDE_HUMAN)\n'
    '    {\n'
    '        Action(_ACTION_ADMIRE_WEAPON);\n'
    '    }\n'
    '\n')
VIEW_LINES = (
    '        Layout("Keybinding_EquipAnimParry", "Parry");  ' + TAG + '\n'
    '        Layout("Keybinding_EquipAnimInspect", "Inspect weapon");  ' + TAG + '\n')


def patch(text):
    if TAG in text:
        raise ValueError('the source already has the bindings')
    nl = '\r\n' if '\r\n' in text else '\n'
    t = text.replace('\r\n', '\n')
    # 1. the actions, in the keyboard's common preset, after the attack
    m = re.search(r'^[ \t]*AddAction\(_ACTION_ATTACK\s*,.*\n', t, re.M)
    if not m:
        raise ValueError('no AddAction(_ACTION_ATTACK, ...) line')
    t = t[:m.end()] + ADD_ACTIONS + t[m.end():]
    # 2. the layouts, before the first menu page
    m = re.search(r'^[ \t]*View\(', t, re.M)
    if not m:
        raise ValueError('no View( line')
    t = t[:m.start()] + LAYOUTS + t[m.start():]
    # 3. the menu entries, on the Actions page after the kick
    m = re.search(r'View\("&Keybinding_View_Actions&"\)[^{]*\{(.*?)\n[ \t]*\}', t, re.S)
    if not m:
        raise ValueError('no Actions page')
    k = re.search(r'^[ \t]*Layout\("Keybinding_Kick".*\n', m.group(1), re.M)
    at = m.start(1) + (k.end() if k else len(m.group(1)) + 1)
    t = t[:at] + VIEW_LINES + t[at:]
    return t.replace('\n', nl)


def paks(dw):
    out = []
    for f in os.listdir(dw):
        m = re.fullmatch(r'Data(\d+)\.pak', f, re.I)
        if m:
            out.append((int(m.group(1)), os.path.join(dw, f)))
    return sorted(out)


def rewrite(path, replace):
    """Copies the pak with the entries of replace ({name: bytes or None to drop}) changed, entries kept in order."""
    tmp = path + '.equip_anim_new'
    with zipfile.ZipFile(path) as src, zipfile.ZipFile(tmp, 'w') as dst:
        done = set()
        for info in src.infolist():
            if info.filename in replace:
                done.add(info.filename)
                if replace[info.filename] is not None:
                    dst.writestr(info, replace[info.filename], compress_type=info.compress_type)
            else:
                dst.writestr(info, src.read(info.filename), compress_type=info.compress_type)
        for name, data in replace.items():
            if name not in done and data is not None:
                dst.writestr(name, data, compress_type=zipfile.ZIP_STORED)
    os.replace(tmp, path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--game', required=True)
    ap.add_argument('--remove', action='store_true')
    a = ap.parse_args()
    dw = os.path.join(a.game, 'DW')
    # v40 first try: a separate Data4.pak (the game did not read it); removed if still there
    for n, path in paks(dw):
        with zipfile.ZipFile(path) as z:
            names = z.namelist()
        if MARK in names and SCR in names and len([x for x in names if not x.endswith('/')]) == 2:
            os.remove(path)
            print('[REMOVED] separate bindings pak ' + path)
    source = None
    for n, path in paks(dw):
        with zipfile.ZipFile(path) as z:
            if SCR in z.namelist():
                source = path
    if not source:
        sys.exit('no DataN.pak has ' + SCR)
    backup = source + '.equip_anim_backup'
    if a.remove:
        if os.path.isfile(backup):
            os.replace(backup, source)
            print('[RESTORED] ' + source)
        else:
            print('no backup of %s: nothing to remove' % source)
        return
    if not os.path.isfile(backup):
        with zipfile.ZipFile(source) as z:
            if MARK in z.namelist():
                sys.exit(source + ' already has the bindings but its backup is gone')
        shutil.copyfile(source, backup)
        print('[BACKUP] ' + backup)
    with zipfile.ZipFile(backup) as z:
        raw = z.read(SCR)
    text = patch(raw.decode('latin-1'))
    shutil.copyfile(backup, source)
    rewrite(source, {SCR: text.encode('latin-1'),
                     MARK: b'equip_anim key bindings (Parry, Inspect weapon) added to inputs_keyboard.scr\n'})
    with zipfile.ZipFile(source) as z:
        assert TAG.encode() in z.read(SCR)
    print('[OK] %s: inputs_keyboard.scr + Parry (X) and Inspect weapon (Y)' % source)


if __name__ == '__main__':
    main()
