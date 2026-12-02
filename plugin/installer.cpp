// equip_anim data installer: run once per game start, before the game opens its data files (DllMain).
// 1. Sounds: the Bad Blood sounds of equip_anim_sounds.bin (next to the .asi) are added to the Dying Light sound bank
//    they name (DW\Data\<bank>.csb) when it lacks them. After a Steam "verify integrity" they come back on their own.
// 2. Key bindings: "Parry" and "Inspect weapon" are added to Options > Controls by patching
//    data/scripts/inputs/inputs_keyboard.scr inside the highest DW\DataN.pak that has it (Data0.pak, or a mod's pak
//    such as Night Runner's Data3.pak, whose own changes are kept).
// Each file is backed up as <file>.equip_anim_backup before its first change (the unchanged file, again after a game
// update replaced it); copying the backup back undoes the change. Same results as the tools add_bb_sounds.py and
// build_bindings_pak.py, which it recognises (sound already there / marker file already in the pak).
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <string>
#include <vector>

typedef void (*InstallLog)(const char* fmt, ...);
static InstallLog L = nullptr;

static const char* const kBackup = ".equip_anim_backup";

static bool FileExists(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

// A pak or bank copied from a read-only file stays read-only (CopyFile keeps the attribute), and a read-only target
// cannot be replaced: both end in "error 5" (access denied). Clear the attribute on whatever the installer touches.
static void ClearReadOnly(const std::string& p) {
    DWORD a = GetFileAttributesA(p.c_str());
    if (a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_READONLY))
        SetFileAttributesA(p.c_str(), a & ~FILE_ATTRIBUTE_READONLY);
}

// Moves tmp over dest. Retries a few times: antivirus scanners and indexers briefly hold a freshly written file.
static bool ReplaceFileRetry(const std::string& tmp, const std::string& dest) {
    ClearReadOnly(tmp);
    ClearReadOnly(dest);
    for (int i = 0; i < 10; i++) {
        if (MoveFileExA(tmp.c_str(), dest.c_str(), MOVEFILE_REPLACE_EXISTING)) return true;
        DWORD e = GetLastError();
        if (e != ERROR_ACCESS_DENIED && e != ERROR_SHARING_VIOLATION) return false;
        Sleep(300);
    }
    return false;
}

static bool ReadAll(const std::string& p, std::vector<uint8_t>& out) {
    HANDLE h = CreateFileA(p.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz;
    bool ok = GetFileSizeEx(h, &sz) && sz.QuadPart < 0x40000000;
    if (ok) {
        out.resize((size_t)sz.QuadPart);
        DWORD got = 0;
        ok = out.empty() || (ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) && got == out.size());
    }
    CloseHandle(h);
    return ok;
}

static bool ReadAt(HANDLE h, uint64_t off, void* buf, DWORD n) {
    LARGE_INTEGER li; li.QuadPart = (LONGLONG)off;
    DWORD got = 0;
    return SetFilePointerEx(h, li, nullptr, FILE_BEGIN) && ReadFile(h, buf, n, &got, nullptr) && got == n;
}

static bool WriteAll(HANDLE h, const void* buf, size_t n) {
    const uint8_t* p = (const uint8_t*)buf;
    while (n) {
        DWORD chunk = n > 0x1000000 ? 0x1000000 : (DWORD)n, put = 0;
        if (!WriteFile(h, p, chunk, &put, nullptr) || put != chunk) return false;
        p += chunk; n -= chunk;
    }
    return true;
}

static uint32_t U32(const uint8_t* p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t U16(const uint8_t* p) { return (uint16_t)(p[0] | p[1] << 8); }
static void P32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void P16(uint8_t* p, uint16_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

// ── 1. Sounds ─────────────────────────────────────────────────────────────────
// Bank (.csb, version 2): 0x40 zero bytes; at 0x40 u32 first entry (0x4C), u32 count, u32 version; count x 88-byte
// entries (name[64], u32 data offset from the file start, u32 size, ...); then the FSB5 data of each sound.
// Adding sounds: their entries go at the end of the table (every data offset moves by 88 per entry), their data at the
// end of the file. The game finds a sound by its name.
static const uint32_t kEntry = 88, kHeader = 0x40;

struct PackSound { std::vector<uint8_t> rec, data; std::string name; };

static void InstallSounds(const std::string& gameDir, const std::string& asiDir) {
    std::vector<uint8_t> pack;
    std::string packPath = asiDir + "equip_anim_sounds.bin";
    if (!ReadAll(packPath, pack)) { L("  Sounds          equip_anim_sounds.bin not found: Bad Blood sounds not added"); return; }
    if (pack.size() < 44 || memcmp(pack.data(), "EQASND01", 8) != 0) { L("  Sounds          equip_anim_sounds.bin: unknown format"); return; }
    char bankName[33] = {};
    memcpy(bankName, pack.data() + 8, 32);
    uint32_t n = U32(pack.data() + 40);
    std::vector<PackSound> sounds;
    size_t pos = 44;
    for (uint32_t i = 0; i < n; i++) {
        if (pos + kEntry + 4 > pack.size()) { L("  Sounds          equip_anim_sounds.bin is cut"); return; }
        PackSound s;
        s.rec.assign(pack.begin() + pos, pack.begin() + pos + kEntry);
        s.name.assign((const char*)s.rec.data(), strnlen((const char*)s.rec.data(), 64));
        uint32_t size = U32(pack.data() + pos + kEntry);
        pos += kEntry + 4;
        if (pos + size > pack.size() || size < 4 || memcmp(pack.data() + pos, "FSB5", 4) != 0) {
            L("  Sounds          equip_anim_sounds.bin is cut"); return;
        }
        s.data.assign(pack.begin() + pos, pack.begin() + pos + size);
        pos += size;
        sounds.push_back(std::move(s));
    }

    std::string bank = gameDir + "DW\\Data\\" + bankName + ".csb";
    HANDLE h = CreateFileA(bank.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { L("  Sounds          %s not found", bank.c_str()); return; }
    uint8_t head[12];
    LARGE_INTEGER fsize;
    bool ok = GetFileSizeEx(h, &fsize) && ReadAt(h, kHeader, head, 12);
    uint32_t first = ok ? U32(head) : 0, count = ok ? U32(head + 4) : 0, version = ok ? U32(head + 8) : 0;
    std::vector<uint8_t> table;
    if (ok && first == kHeader + 12 && version == 2 && count < 100000) {
        table.resize((size_t)count * kEntry);
        ok = ReadAt(h, first, table.data(), (DWORD)table.size());
    } else ok = false;
    if (!ok) { CloseHandle(h); L("  Sounds          %s: unknown bank layout, nothing added", bank.c_str()); return; }

    std::vector<const PackSound*> missing;
    for (const PackSound& s : sounds) {
        bool have = false;
        for (uint32_t i = 0; i < count && !have; i++)
            have = strncmp((const char*)table.data() + i * kEntry, s.name.c_str(), 64) == 0;
        if (!have) missing.push_back(&s);
    }
    if (missing.empty()) {
        CloseHandle(h);
        L("  Sounds          %s has the Bad Blood sounds (%u)", bankName, (unsigned)sounds.size());
        return;
    }

    // backup of the unchanged bank, then the new bank written next to it and moved over it
    std::string backup = bank + kBackup;
    CloseHandle(h);
    ClearReadOnly(backup);
    if (!CopyFileA(bank.c_str(), backup.c_str(), FALSE)) { L("  Sounds          backup of %s failed, nothing added", bank.c_str()); return; }
    std::string tmp = bank + ".equip_anim_new";
    ClearReadOnly(tmp);
    HANDLE in = CreateFileA(bank.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    HANDLE out = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    ok = in != INVALID_HANDLE_VALUE && out != INVALID_HANDLE_VALUE;
    uint32_t shift = (uint32_t)missing.size() * kEntry;
    if (ok) {
        std::vector<uint8_t> top(kHeader, 0);
        top.resize(kHeader + 12);
        P32(top.data() + kHeader, first);
        P32(top.data() + kHeader + 4, count + (uint32_t)missing.size());
        P32(top.data() + kHeader + 8, 2);
        ok = WriteAll(out, top.data(), top.size());
        for (uint32_t i = 0; ok && i < count; i++) P32(table.data() + i * kEntry + 64, U32(table.data() + i * kEntry + 64) + shift);
        ok = ok && WriteAll(out, table.data(), table.size());
        uint64_t end = (uint64_t)fsize.QuadPart + shift;
        for (const PackSound* s : missing) {
            std::vector<uint8_t> rec = s->rec;
            P32(rec.data() + 64, (uint32_t)end);
            P32(rec.data() + 68, (uint32_t)s->data.size());
            ok = ok && WriteAll(out, rec.data(), rec.size());
            end += s->data.size();
        }
        ok = ok && end < 0xFFFFFFFFull;
        // the existing sounds' data, unchanged
        uint64_t from = first + (uint64_t)count * kEntry, left = (uint64_t)fsize.QuadPart - from;
        LARGE_INTEGER li; li.QuadPart = (LONGLONG)from;
        ok = ok && SetFilePointerEx(in, li, nullptr, FILE_BEGIN);
        std::vector<uint8_t> buf(1 << 22);
        while (ok && left) {
            DWORD want = left > buf.size() ? (DWORD)buf.size() : (DWORD)left, got = 0;
            ok = ReadFile(in, buf.data(), want, &got, nullptr) && got == want && WriteAll(out, buf.data(), got);
            left -= want;
        }
        for (const PackSound* s : missing) ok = ok && WriteAll(out, s->data.data(), s->data.size());
    }
    if (in != INVALID_HANDLE_VALUE) CloseHandle(in);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    DWORD err = GetLastError();
    if (ok) { ok = ReplaceFileRetry(tmp, bank); err = GetLastError(); }
    if (!ok) {
        DeleteFileA(tmp.c_str());
        L("  Sounds          could not write %s (error %lu): the Bad Blood sounds are missing this session",
          bank.c_str(), (unsigned long)err);
        return;
    }
    for (const PackSound* s : missing) L("  Sounds          added '%s' to %s (backup: %s%s)", s->name.c_str(), bankName, bankName, ".csb.equip_anim_backup");
}

// ── 2. Key bindings ───────────────────────────────────────────────────────────
// inflate (RFC 1951), after Mark Adler's puff.c
struct Inflater {
    const uint8_t* in; size_t len, pos; uint32_t bitbuf; int bitcnt; bool err; std::vector<uint8_t> out;
    int bits(int need) {
        uint64_t val = bitbuf;
        while (bitcnt < need) {
            if (pos >= len) { err = true; return 0; }
            val |= (uint64_t)in[pos++] << bitcnt;
            bitcnt += 8;
        }
        bitbuf = (uint32_t)(val >> need);
        bitcnt -= need;
        return (int)(val & ((1ull << need) - 1));
    }
};
struct Huff { short count[16]; short symbol[320]; };

static int Decode(Inflater& s, const Huff& h) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len < 16; len++) {
        code |= s.bits(1);
        if (s.err) return -1;
        int count = h.count[len];
        if (code - count < first) return h.symbol[index + (code - first)];
        index += count; first += count; first <<= 1; code <<= 1;
    }
    return -1;
}

static int Construct(Huff& h, const short* length, int n) {
    memset(h.count, 0, sizeof(h.count));
    for (int s = 0; s < n; s++) h.count[length[s]]++;
    if (h.count[0] == n) return 0;
    int left = 1;
    for (int len = 1; len < 16; len++) { left <<= 1; left -= h.count[len]; if (left < 0) return left; }
    short offs[16]; offs[1] = 0;
    for (int len = 1; len < 15; len++) offs[len + 1] = offs[len] + h.count[len];
    for (int s = 0; s < n; s++) if (length[s]) h.symbol[offs[length[s]]++] = (short)s;
    return left;
}

static bool Codes(Inflater& s, const Huff& lencode, const Huff& distcode) {
    static const short lbase[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const short lext[29] = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const short dbase[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,
                                    6145,8193,12289,16385,24577};
    static const short dext[30] = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    for (;;) {
        int sym = Decode(s, lencode);
        if (sym < 0 || s.err) return false;
        if (sym < 256) { s.out.push_back((uint8_t)sym); continue; }
        if (sym == 256) return true;
        sym -= 257;
        if (sym >= 29) return false;
        int len = lbase[sym] + s.bits(lext[sym]);
        sym = Decode(s, distcode);
        if (sym < 0 || sym >= 30) return false;
        size_t dist = (size_t)(dbase[sym] + s.bits(dext[sym]));
        if (s.err || dist > s.out.size()) return false;
        size_t from = s.out.size() - dist;
        for (int i = 0; i < len; i++) { uint8_t b = s.out[from + i]; s.out.push_back(b); }
    }
}

static bool Inflate(const uint8_t* data, size_t size, size_t expect, std::vector<uint8_t>& out) {
    Inflater s{data, size, 0, 0, 0, false, {}};
    s.out.reserve(expect);
    int last;
    do {
        last = s.bits(1);
        int type = s.bits(2);
        if (s.err) return false;
        if (type == 0) {
            s.bitbuf = 0; s.bitcnt = 0;
            if (s.pos + 4 > s.len) return false;
            unsigned n = U16(s.in + s.pos), nc = U16(s.in + s.pos + 2);
            s.pos += 4;
            if ((n ^ 0xFFFF) != nc || s.pos + n > s.len) return false;
            s.out.insert(s.out.end(), s.in + s.pos, s.in + s.pos + n);
            s.pos += n;
        } else if (type == 1) {
            static Huff lf, df;
            static bool built = false;
            if (!built) {
                short l[288];
                int i = 0;
                for (; i < 144; i++) l[i] = 8;
                for (; i < 256; i++) l[i] = 9;
                for (; i < 280; i++) l[i] = 7;
                for (; i < 288; i++) l[i] = 8;
                Construct(lf, l, 288);
                for (i = 0; i < 30; i++) l[i] = 5;
                Construct(df, l, 30);
                built = true;
            }
            if (!Codes(s, lf, df)) return false;
        } else if (type == 2) {
            static const short order[19] = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
            int nlen = s.bits(5) + 257, ndist = s.bits(5) + 1, ncode = s.bits(4) + 4;
            if (s.err || nlen > 286 || ndist > 30) return false;
            short lengths[320] = {};
            for (int i = 0; i < ncode; i++) lengths[order[i]] = (short)s.bits(3);
            Huff lc, dc;
            if (Construct(lc, lengths, 19) != 0) return false;
            int index = 0;
            while (index < nlen + ndist) {
                int sym = Decode(s, lc);
                if (sym < 0) return false;
                if (sym < 16) { lengths[index++] = (short)sym; continue; }
                short len = 0;
                if (sym == 16) { if (!index) return false; len = lengths[index - 1]; sym = 3 + s.bits(2); }
                else if (sym == 17) sym = 3 + s.bits(3);
                else sym = 11 + s.bits(7);
                if (s.err || index + sym > nlen + ndist) return false;
                while (sym--) lengths[index++] = len;
            }
            if (!lengths[256]) return false;
            int e = Construct(lc, lengths, nlen);
            if (e < 0 || (e > 0 && nlen - lc.count[0] != 1)) return false;
            e = Construct(dc, lengths + nlen, ndist);
            if (e < 0 || (e > 0 && ndist - dc.count[0] != 1)) return false;
            if (!Codes(s, lc, dc)) return false;
        } else return false;
    } while (!last);
    out.swap(s.out);
    return true;
}

static uint32_t Crc32(const uint8_t* p, size_t n) {
    static uint32_t table[256];
    static bool built = false;
    if (!built) {
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        built = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    while (n--) c = table[(c ^ *p++) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}

// zip central directory
struct ZipEntry { std::string name; uint32_t cdOff, cdLen, method, crc, csize, usize, local; };
struct Zip { std::vector<uint8_t> cd, eocd; uint32_t cdOffset = 0; std::vector<ZipEntry> entries; };

static bool ReadZip(HANDLE h, Zip& z) {
    LARGE_INTEGER sz;
    if (!GetFileSizeEx(h, &sz) || sz.QuadPart < 22 || sz.QuadPart > 0xFFFFFFFFll) return false;
    uint32_t tail = (uint32_t)(sz.QuadPart < 0x10000 + 22 ? sz.QuadPart : 0x10000 + 22);
    std::vector<uint8_t> t(tail);
    if (!ReadAt(h, (uint64_t)sz.QuadPart - tail, t.data(), tail)) return false;
    int at = -1;
    for (int i = (int)tail - 22; i >= 0; i--) if (U32(&t[i]) == 0x06054b50) { at = i; break; }
    if (at < 0) return false;
    z.eocd.assign(t.begin() + at, t.end());
    uint32_t count = U16(&z.eocd[10]), cdSize = U32(&z.eocd[12]);
    z.cdOffset = U32(&z.eocd[16]);
    if (U16(&z.eocd[8]) != count || z.cdOffset + (uint64_t)cdSize > (uint64_t)sz.QuadPart) return false;  // one disk, no zip64
    z.cd.resize(cdSize);
    if (cdSize && !ReadAt(h, z.cdOffset, z.cd.data(), cdSize)) return false;
    uint32_t p = 0;
    for (uint32_t i = 0; i < count; i++) {
        if (p + 46 > cdSize || U32(&z.cd[p]) != 0x02014b50) return false;
        uint32_t nl = U16(&z.cd[p + 28]), el = U16(&z.cd[p + 30]), cl = U16(&z.cd[p + 32]);
        ZipEntry e;
        e.cdOff = p; e.cdLen = 46 + nl + el + cl;
        if (p + e.cdLen > cdSize) return false;
        e.name.assign((const char*)&z.cd[p + 46], nl);
        e.method = U16(&z.cd[p + 10]); e.crc = U32(&z.cd[p + 16]);
        e.csize = U32(&z.cd[p + 20]); e.usize = U32(&z.cd[p + 24]); e.local = U32(&z.cd[p + 42]);
        z.entries.push_back(e);
        p += e.cdLen;
    }
    return true;
}

static const ZipEntry* FindEntry(const Zip& z, const char* name) {
    for (const ZipEntry& e : z.entries) if (_stricmp(e.name.c_str(), name) == 0) return &e;
    return nullptr;
}

static bool ReadEntry(HANDLE h, const ZipEntry& e, std::vector<uint8_t>& out) {
    uint8_t lh[30];
    if (!ReadAt(h, e.local, lh, 30) || U32(lh) != 0x04034b50) return false;
    std::vector<uint8_t> raw(e.csize);
    if (e.csize && !ReadAt(h, (uint64_t)e.local + 30 + U16(lh + 26) + U16(lh + 28), raw.data(), e.csize)) return false;
    if (e.method == 0) out.swap(raw);
    else if (e.method != 8 || !Inflate(raw.data(), raw.size(), e.usize, out)) return false;
    return out.size() == e.usize && Crc32(out.data(), out.size()) == e.crc;
}

static const char* const kScr  = "data/scripts/inputs/inputs_keyboard.scr";
static const char* const kMark = "data/scripts/inputs/equip_anim_bindings.txt";
static const char* const kTag  = "// equip_anim";

// Same edit as build_bindings_pak.py: the two actions after the attack (keyboard common preset), their layouts before
// the first menu page, the menu entries on the Actions page after the kick.
static bool PatchScript(std::string& t) {
    if (t.find(kTag) != std::string::npos) return false;
    std::string nl = t.find("\r\n") != std::string::npos ? "\r\n" : "\n";
    auto lines = [&](std::initializer_list<const char*> ls) { std::string s; for (const char* l : ls) { s += l; s += nl; } return s; };
    auto lineStart = [&](size_t p) { size_t b = t.rfind('\n', p == 0 ? 0 : p - 1); return b == std::string::npos ? 0 : b + 1; };
    auto lineEnd = [&](size_t p) { size_t e = t.find('\n', p); return e == std::string::npos ? t.size() : e + 1; };

    size_t a = t.find("AddAction(_ACTION_ATTACK,");
    if (a == std::string::npos) a = t.find("AddAction(_ACTION_ATTACK ");
    if (a == std::string::npos) return false;
    t.insert(lineEnd(a), lines({
        "            // equip_anim: Bad Blood parry and weapon inspect (actions Dying Light never handles; equip_anim.asi does)",
        "            AddAction(_ACTION_UNUSED,                           EInputTarget_Player, EInputDevice_Keyboard, false, EKey__X, false, false);",
        "            AddAction(_ACTION_ADMIRE_WEAPON,                    EInputTarget_Player, EInputDevice_Keyboard, false, EKey__Y, false, false);"}));

    size_t v = std::string::npos;
    for (size_t p = t.find("View("); p != std::string::npos; p = t.find("View(", p + 1)) {
        size_t s = lineStart(p);
        if (t.find_first_not_of(" \t", s) == p) { v = s; break; }
    }
    if (v == std::string::npos) return false;
    t.insert(v, lines({
        "    // equip_anim",
        "    LayoutKeybinding(\"Keybinding_EquipAnimParry\", _CATEGORY_HUMAN, _COLLIDE_HUMAN)",
        "    {",
        "        Action(_ACTION_UNUSED);",
        "    }",
        "",
        "    LayoutKeybinding(\"Keybinding_EquipAnimInspect\", _CATEGORY_HUMAN, _COLLIDE_HUMAN)",
        "    {",
        "        Action(_ACTION_ADMIRE_WEAPON);",
        "    }",
        ""}));

    size_t page = t.find("View(\"&Keybinding_View_Actions&\")");
    if (page == std::string::npos) return false;
    size_t open = t.find('{', page), close = open == std::string::npos ? open : t.find('}', open);
    if (close == std::string::npos) return false;
    size_t kick = t.find("Layout(\"Keybinding_Kick\"", open);
    size_t at = kick != std::string::npos && kick < close ? lineEnd(kick) : lineStart(close);
    t.insert(at, lines({
        "        Layout(\"Keybinding_EquipAnimParry\", \"Parry\");  // equip_anim",
        "        Layout(\"Keybinding_EquipAnimInspect\", \"Inspect weapon\");  // equip_anim"}));
    return true;
}

static std::vector<uint8_t> LocalHeader(const std::string& name, uint32_t crc, uint32_t size) {
    std::vector<uint8_t> h(30 + name.size(), 0);
    P32(&h[0], 0x04034b50); P16(&h[4], 10);
    P32(&h[14], crc); P32(&h[18], size); P32(&h[22], size); P16(&h[26], (uint16_t)name.size());
    memcpy(&h[30], name.data(), name.size());
    return h;
}

static std::vector<uint8_t> CentralEntry(const std::string& name, uint32_t crc, uint32_t size, uint32_t local) {
    std::vector<uint8_t> c(46 + name.size(), 0);
    P32(&c[0], 0x02014b50); P16(&c[4], 20); P16(&c[6], 10);
    P32(&c[16], crc); P32(&c[20], size); P32(&c[24], size); P16(&c[28], (uint16_t)name.size()); P32(&c[42], local);
    memcpy(&c[46], name.data(), name.size());
    return c;
}

// true when the keys are in the menu (already there, or added now); write = false only checks
static bool InstallBindings(const std::string& gameDir, bool write) {
    std::string dw = gameDir + "DW\\";
    // the highest DataN.pak with the keyboard script is the one the game uses
    int bestN = -1;
    std::string best;
    WIN32_FIND_DATAA fd;
    HANDLE f = FindFirstFileA((dw + "Data*.pak").c_str(), &fd);
    if (f != INVALID_HANDLE_VALUE) {
        do {
            const char* p = fd.cFileName + 4;
            char* end = nullptr;
            long n = strtol(p, &end, 10);
            if (end == p || _stricmp(end, ".pak") != 0 || n <= bestN) continue;
            HANDLE h = CreateFileA((dw + fd.cFileName).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
            if (h == INVALID_HANDLE_VALUE) continue;
            Zip z;
            if (ReadZip(h, z) && FindEntry(z, kScr)) { bestN = (int)n; best = dw + fd.cFileName; }
            CloseHandle(h);
        } while (FindNextFileA(f, &fd));
        FindClose(f);
    }
    if (best.empty()) { L("  Bindings        no DW\\DataN.pak has %s: no Parry / Inspect keys in the menu", kScr); return false; }
    const char* shortName = strrchr(best.c_str(), '\\') + 1;

    HANDLE h = CreateFileA(best.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    Zip z;
    bool ok = h != INVALID_HANDLE_VALUE && ReadZip(h, z);
    if (ok && FindEntry(z, kMark)) {
        CloseHandle(h);
        L("  Bindings        %s has the Parry / Inspect weapon keys", shortName);
        return true;
    }
    if (!write) {
        if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
        L("  Bindings        off (InstallBindings=0) and %s has no Parry / Inspect keys", shortName);
        return false;
    }
    std::vector<uint8_t> raw;
    const ZipEntry* scr = ok ? FindEntry(z, kScr) : nullptr;
    ok = scr && ReadEntry(h, *scr, raw);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    std::string text(raw.begin(), raw.end());
    if (!ok || !PatchScript(text)) { L("  Bindings        %s: %s not understood, keys not added", shortName, kScr); return false; }

    // backup of the unchanged pak, then a patched copy: the new script and the marker appended where the central
    // directory was, then the central directory again with the script's entry pointing at the new copy
    std::string backup = best + kBackup, tmp = best + ".equip_anim_new";
    ClearReadOnly(backup);
    ClearReadOnly(tmp);
    if (!CopyFileA(best.c_str(), backup.c_str(), FALSE) || !CopyFileA(best.c_str(), tmp.c_str(), FALSE)) {
        DWORD e = GetLastError();
        DeleteFileA(tmp.c_str());
        L("  Bindings        could not copy %s (error %lu), keys not added", shortName, (unsigned long)e);
        return false;
    }
    std::string mark = "equip_anim key bindings (Parry, Inspect weapon) added to inputs_keyboard.scr\n";
    uint32_t crcS = Crc32((const uint8_t*)text.data(), text.size()), crcM = Crc32((const uint8_t*)mark.data(), mark.size());
    std::vector<uint8_t> blob;
    uint32_t scrLocal = z.cdOffset;
    std::vector<uint8_t> lh = LocalHeader(scr->name, crcS, (uint32_t)text.size());
    blob.insert(blob.end(), lh.begin(), lh.end());
    blob.insert(blob.end(), text.begin(), text.end());
    uint32_t markLocal = z.cdOffset + (uint32_t)blob.size();
    lh = LocalHeader(kMark, crcM, (uint32_t)mark.size());
    blob.insert(blob.end(), lh.begin(), lh.end());
    blob.insert(blob.end(), mark.begin(), mark.end());
    uint32_t cdStart = z.cdOffset + (uint32_t)blob.size();
    for (const ZipEntry& e : z.entries) {
        if (&e == scr) {
            std::vector<uint8_t> c(z.cd.begin() + e.cdOff, z.cd.begin() + e.cdOff + e.cdLen);
            P16(&c[8], (uint16_t)(U16(&c[8]) & ~8)); P16(&c[10], 0);
            P32(&c[16], crcS); P32(&c[20], (uint32_t)text.size()); P32(&c[24], (uint32_t)text.size()); P32(&c[42], scrLocal);
            blob.insert(blob.end(), c.begin(), c.end());
        } else {
            blob.insert(blob.end(), z.cd.begin() + e.cdOff, z.cd.begin() + e.cdOff + e.cdLen);
        }
    }
    std::vector<uint8_t> mc = CentralEntry(kMark, crcM, (uint32_t)mark.size(), markLocal);
    blob.insert(blob.end(), mc.begin(), mc.end());
    uint32_t cdSize = z.cdOffset + (uint32_t)blob.size() - cdStart;
    std::vector<uint8_t> eocd = z.eocd;
    uint16_t count = (uint16_t)(z.entries.size() + 1);
    P16(&eocd[8], count); P16(&eocd[10], count); P32(&eocd[12], cdSize); P32(&eocd[16], cdStart);
    blob.insert(blob.end(), eocd.begin(), eocd.end());

    ClearReadOnly(tmp);
    HANDLE out = CreateFileA(tmp.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    DWORD werr = out == INVALID_HANDLE_VALUE ? GetLastError() : 0;
    const char* step = "open the working copy";
    LARGE_INTEGER li; li.QuadPart = z.cdOffset;
    ok = out != INVALID_HANDLE_VALUE && SetFilePointerEx(out, li, nullptr, FILE_BEGIN) &&
         WriteAll(out, blob.data(), blob.size()) && SetEndOfFile(out);
    if (out != INVALID_HANDLE_VALUE) CloseHandle(out);
    // check the result before it replaces the pak
    if (ok) {
        HANDLE c = CreateFileA(tmp.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
        Zip z2;
        std::vector<uint8_t> back;
        const ZipEntry* e2 = nullptr;
        ok = c != INVALID_HANDLE_VALUE && ReadZip(c, z2) && z2.entries.size() == z.entries.size() + 1 &&
             FindEntry(z2, kMark) && (e2 = FindEntry(z2, kScr)) && ReadEntry(c, *e2, back) &&
             back.size() == text.size() && memcmp(back.data(), text.data(), text.size()) == 0;
        if (c != INVALID_HANDLE_VALUE) CloseHandle(c);
    }
    if (!ok && !werr) { werr = GetLastError(); step = "write or check the working copy"; }
    if (ok) { step = "replace the pak (is it open in another program?)"; ok = ReplaceFileRetry(tmp, best); werr = ok ? 0 : GetLastError(); }
    if (!ok) {
        DeleteFileA(tmp.c_str());
        L("  Bindings        could not write %s (error %lu, at: %s), keys not added; attributes 0x%lX", shortName,
          (unsigned long)werr, step, (unsigned long)GetFileAttributesA(best.c_str()));
        return false;
    }
    L("  Bindings        Parry (X) and Inspect weapon (Y) added to Options > Controls in %s (backup: %s%s)", shortName,
      shortName, kBackup);
    return true;
}

bool InstallModData(const char* asiDir, bool sounds, bool bindings, InstallLog log) {
    L = log;
    std::string dir = asiDir;  // the game folder (the .asi sits next to DyingLightGame.exe)
    L("Data install");
    if (!FileExists(dir + "DW\\Data\\common_anims_PC.rpack")) {
        L("  %s is not the game folder (no DW\\Data\\common_anims_PC.rpack): nothing installed", asiDir);
        return false;
    }
    if (sounds) InstallSounds(dir, dir);
    else L("  Sounds          off (InstallSounds=0)");
    return InstallBindings(dir, bindings);
}
