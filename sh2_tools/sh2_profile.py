#!/usr/bin/env python3
r"""
Stronghold 2 - Sampling-Profiler (nur lesend, veraendert das Spiel nicht)

Misst, WO das laufende Spiel seine CPU-Zeit verbringt: Das Skript haelt die
aktiven Threads des Spiels ca. 200x pro Sekunde fuer Mikrosekunden an, liest
die aktuelle Befehlsadresse + Aufrufkette aus und laesst sie weiterlaufen.

Benutzung:
  1. Spiel starten und eine Situation herstellen, in der es deutlich ruckelt
     (spaetes Spiel, grosse Wirtschaft / viele Truppen).
  2. In einer PowerShell im Spielordner:
         python sh2_tools\sh2_profile.py 30
     (30 = Messdauer in Sekunden; waehrenddessen normal weiterspielen)
  3. Die Zusammenfassung erscheint im Fenster, die Rohdaten landen in
     sh2_tools\profile_<Zeitstempel>.json
"""
import bisect
import collections
import ctypes as C
import json
import os
import struct
import sys
import time
from ctypes import wintypes as W

HERE = os.path.dirname(os.path.abspath(__file__))
GAME_DIR = os.path.dirname(HERE)
EXE_NAME = "stronghold2.exe"

k32 = C.WinDLL("kernel32", use_last_error=True)
psapi = C.WinDLL("psapi", use_last_error=True)

PROCESS_QUERY_INFORMATION = 0x0400
PROCESS_VM_READ = 0x0010
THREAD_SUSPEND_RESUME = 0x0002
THREAD_GET_CONTEXT = 0x0008
THREAD_QUERY_INFORMATION = 0x0040
TH32CS_SNAPPROCESS = 0x2
TH32CS_SNAPTHREAD = 0x4
WOW64_CONTEXT_CONTROL = 0x00010001
LIST_MODULES_ALL = 0x03
INVALID_HANDLE = C.c_void_p(-1).value

# Bekannte Funktionen (RVA) fuer die Aufschluesselung
F_TICK = 0x02C6F0      # S2Game: ein Simulationsschritt
F_OBJUPD = 0x36ACA0    # GlowWorm: Update-Schleife ueber alle Objekte
F_PATH = 0x3CD8C0      # GlowWorm::BiDiPathfinder: Wegsuche
F_PACE = 0x020E30      # Taktgeber (Sleep, wenn das Spiel schneller ist als noetig)
# S2Game-Objekt (RVA) und Felder, in denen das Spiel seinen Takt selbst misst
GAME_RVA = 0xD781D0
G_ACTIVE, G_TICKMS, G_FRAMEMS, G_TICKS, G_RATE = 0xCE2F0, 0xCE2F8, 0xCE308, 0xCE30C, 0xCE348

# Offsets in WOW64_CONTEXT
CTX_SIZE = 716
OFF_EBP, OFF_EIP, OFF_ESP = 180, 184, 196


class THREADENTRY32(C.Structure):
    _fields_ = [("dwSize", W.DWORD), ("cntUsage", W.DWORD),
                ("th32ThreadID", W.DWORD), ("th32OwnerProcessID", W.DWORD),
                ("tpBasePri", W.LONG), ("tpDeltaPri", W.LONG), ("dwFlags", W.DWORD)]


class PROCESSENTRY32W(C.Structure):
    _fields_ = [("dwSize", W.DWORD), ("cntUsage", W.DWORD),
                ("th32ProcessID", W.DWORD), ("th32DefaultHeapID", C.c_size_t),
                ("th32ModuleID", W.DWORD), ("cntThreads", W.DWORD),
                ("th32ParentProcessID", W.DWORD), ("pcPriClassBase", W.LONG),
                ("dwFlags", W.DWORD), ("szExeFile", W.WCHAR * 260)]


class MODULEINFO(C.Structure):
    _fields_ = [("lpBaseOfDll", C.c_void_p), ("SizeOfImage", W.DWORD),
                ("EntryPoint", C.c_void_p)]


class FILETIME(C.Structure):
    _fields_ = [("lo", W.DWORD), ("hi", W.DWORD)]


def _proto(fn, restype, *argtypes):
    fn.restype = restype
    fn.argtypes = argtypes


H = C.c_void_p
_proto(k32.OpenProcess, H, W.DWORD, W.BOOL, W.DWORD)
_proto(k32.OpenThread, H, W.DWORD, W.BOOL, W.DWORD)
_proto(k32.CloseHandle, W.BOOL, H)
_proto(k32.CreateToolhelp32Snapshot, H, W.DWORD, W.DWORD)
_proto(k32.Process32FirstW, W.BOOL, H, C.POINTER(PROCESSENTRY32W))
_proto(k32.Process32NextW, W.BOOL, H, C.POINTER(PROCESSENTRY32W))
_proto(k32.Thread32First, W.BOOL, H, C.POINTER(THREADENTRY32))
_proto(k32.Thread32Next, W.BOOL, H, C.POINTER(THREADENTRY32))
_proto(k32.Wow64SuspendThread, W.DWORD, H)
_proto(k32.ResumeThread, W.DWORD, H)
_proto(k32.Wow64GetThreadContext, W.BOOL, H, C.c_void_p)
_proto(k32.ReadProcessMemory, W.BOOL, H, C.c_void_p, C.c_void_p, C.c_size_t,
       C.POINTER(C.c_size_t))
_proto(k32.GetThreadTimes, W.BOOL, H, C.POINTER(FILETIME), C.POINTER(FILETIME),
       C.POINTER(FILETIME), C.POINTER(FILETIME))
_proto(k32.IsWow64Process, W.BOOL, H, C.POINTER(W.BOOL))
_proto(psapi.EnumProcessModulesEx, W.BOOL, H, C.POINTER(H), W.DWORD,
       C.POINTER(W.DWORD), W.DWORD)
_proto(psapi.GetModuleInformation, W.BOOL, H, H, C.POINTER(MODULEINFO), W.DWORD)
_proto(psapi.GetModuleBaseNameW, W.DWORD, H, H, W.LPWSTR, W.DWORD)


def find_pid():
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0)
    pe = PROCESSENTRY32W()
    pe.dwSize = C.sizeof(pe)
    pid = None
    ok = k32.Process32FirstW(snap, C.byref(pe))
    while ok:
        if pe.szExeFile.lower() == EXE_NAME:
            pid = pe.th32ProcessID
            break
        ok = k32.Process32NextW(snap, C.byref(pe))
    k32.CloseHandle(snap)
    return pid


def list_threads(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    te = THREADENTRY32()
    te.dwSize = C.sizeof(te)
    tids = []
    ok = k32.Thread32First(snap, C.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid:
            tids.append(te.th32ThreadID)
        ok = k32.Thread32Next(snap, C.byref(te))
    k32.CloseHandle(snap)
    return tids


def list_modules(hproc):
    arr = (H * 2048)()
    needed = W.DWORD()
    if not psapi.EnumProcessModulesEx(hproc, arr, C.sizeof(arr), C.byref(needed),
                                      LIST_MODULES_ALL):
        return []
    mods = []
    name = C.create_unicode_buffer(260)
    for i in range(min(needed.value // C.sizeof(H), 2048)):
        mi = MODULEINFO()
        if not psapi.GetModuleInformation(hproc, arr[i], C.byref(mi), C.sizeof(mi)):
            continue
        psapi.GetModuleBaseNameW(hproc, arr[i], name, 260)
        base = mi.lpBaseOfDll or 0
        mods.append((base, mi.SizeOfImage, name.value))
    mods.sort()
    return mods


def cpu_time(hthread):
    c, e, k, u = FILETIME(), FILETIME(), FILETIME(), FILETIME()
    if not k32.GetThreadTimes(hthread, C.byref(c), C.byref(e), C.byref(k), C.byref(u)):
        return 0.0
    return (((k.hi << 32) | k.lo) + ((u.hi << 32) | u.lo)) / 1e7


class ExeImage:
    """Bild der EXE von der Platte: zum Erkennen echter Ruecksprungadressen."""

    def __init__(self, path):
        self.data = open(path, "rb").read()
        d = self.data
        pe = struct.unpack_from("<I", d, 0x3C)[0]
        nsec = struct.unpack_from("<H", d, pe + 6)[0]
        optsz = struct.unpack_from("<H", d, pe + 20)[0]
        sec = pe + 24 + optsz
        self.text = None
        for i in range(nsec):
            name, vs, va, rs, ro = struct.unpack_from("<8sIIII", d, sec + i * 40)
            if name.rstrip(b"\0") == b".text":
                self.text = (va, vs, ro)
        self.funcs, self.names = [], {}
        ft = os.path.join(HERE, "sh2_funcs.txt")
        if os.path.isfile(ft):
            for line in open(ft, encoding="utf-8"):
                a, _, n = line.rstrip("\n").partition("\t")
                rva = int(a, 16)
                self.funcs.append(rva)
                if n:
                    self.names[rva] = n

    def in_text(self, rva):
        va, vs, ro = self.text
        return va <= rva < va + vs

    def is_return_addr(self, rva):
        """Steht direkt vor rva ein CALL-Befehl?"""
        va, vs, ro = self.text
        if not (va + 6 <= rva < va + vs):
            return False
        o = rva - va + ro
        d = self.data
        if d[o - 5] == 0xE8:
            return True
        for n in (2, 3, 6, 7):
            if d[o - n] == 0xFF and (d[o - n + 1] & 0x38) == 0x10:
                return True
        return False

    def func_of(self, rva):
        if not self.funcs:
            return rva
        i = bisect.bisect_right(self.funcs, rva) - 1
        return self.funcs[i] if i >= 0 else rva

    def label(self, frva):
        n = self.names.get(frva, "")
        return "Stronghold2.exe+%06X%s" % (frva, ("  " + n) if n else "")


def wait_active(pid, hproc, exe_base, timeout=1200.0, grace=6.0):
    """Wartet, bis das Spielfenster im Vordergrund ist und die Spielschleife laeuft
    (das Spiel pausiert im Hintergrund). Start erst nach `grace` Sekunden am Stueck."""
    u32 = C.WinDLL("user32")
    u32.GetForegroundWindow.restype = C.c_void_p
    u32.GetWindowThreadProcessId.argtypes = (C.c_void_p, C.POINTER(W.DWORD))
    buf = (C.c_ubyte * 0x70)()
    n = C.c_size_t()
    last, ok_since, t0 = None, None, time.time()
    print("Warte, bis das Spiel im Vordergrund ist und laeuft (max. %d min) ..." % (timeout / 60), flush=True)
    while time.time() - t0 < timeout:
        p = W.DWORD()
        u32.GetWindowThreadProcessId(u32.GetForegroundWindow(), C.byref(p))
        moving = False
        if k32.ReadProcessMemory(hproc, exe_base + GAME_RVA + 0xCE2E8, buf, 0x70, C.byref(n)):
            cur = bytes(buf)
            moving = last is not None and cur != last
            last = cur
            active = struct.unpack_from("<I", cur, G_ACTIVE - 0xCE2E8)[0] & 0xFF
        else:
            active = 0
        if p.value == pid and moving and active:
            ok_since = ok_since or time.time()
            if time.time() - ok_since >= grace:
                print("Spiel aktiv - Messung startet.", flush=True)
                return True
        else:
            ok_since = None
        time.sleep(0.5)
    return False


def main():
    nums =[a for a in sys.argv[1:] if not a.startswith("--")]
    wait = "--wait" in sys.argv
    duration = float(nums[0]) if len(nums) > 0 else 30.0
    rate = float(nums[1]) if len(nums) > 1 else 200.0

    pid = find_pid()
    if not pid:
        raise SystemExit("Stronghold2.exe laeuft nicht - erst das Spiel starten.")
    hproc = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    if not hproc:
        raise SystemExit("Kein Zugriff auf den Prozess (Fehler %d). Laeuft das Spiel "
                         "als Administrator? Dann diese Konsole auch als Admin starten."
                         % C.get_last_error())

    mods = list_modules(hproc)
    bases = [m[0] for m in mods]
    exe_mod = next((m for m in mods if m[2].lower() == EXE_NAME), None)
    if not exe_mod:
        raise SystemExit("Modul Stronghold2.exe nicht gefunden.")
    exe_base, exe_size = exe_mod[0], exe_mod[1]
    img = ExeImage(os.path.join(GAME_DIR, "Stronghold2.exe"))
    if wait and not wait_active(pid, hproc, exe_base):
        raise SystemExit("Zeit abgelaufen: Das Spiel war nicht im Vordergrund aktiv.")

    def mod_of(addr):
        i = bisect.bisect_right(bases, addr) - 1
        if i >= 0 and addr < mods[i][0] + mods[i][1]:
            return mods[i][2], addr - mods[i][0]
        return "?", addr

    # --- Threads oeffnen, 1 s CPU messen, aktive auswaehlen -----------------
    access = THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT | THREAD_QUERY_INFORMATION
    threads = {}
    for tid in list_threads(pid):
        h = k32.OpenThread(access, False, tid)
        if h:
            threads[tid] = h
    print("PID %d, %d Threads, %d Module. Messe 1 s Vorlauf ..." %
          (pid, len(threads), len(mods)))
    t0 = {tid: cpu_time(h) for tid, h in threads.items()}
    time.sleep(1.0)
    pre = {tid: cpu_time(h) - t0[tid] for tid, h in threads.items()}
    hot = [tid for tid, c in sorted(pre.items(), key=lambda x: -x[1]) if c >= 0.01][:6]
    if not hot:
        hot = [max(pre, key=pre.get)]
    print("Aktive Threads: " + ", ".join("%d (%.0f%%)" % (t, pre[t] * 100) for t in hot))
    print("Sample %.0f s mit %.0f Hz - jetzt normal weiterspielen ..." % (duration, rate))

    ctx = (C.c_ubyte * CTX_SIZE)()
    stackbuf = (C.c_ubyte * 16384)()
    gamebuf = (C.c_ubyte * 0x70)()
    meter = []          # (tickMs, frameMs, ticksProFrame, zielrate)
    cat = collections.Counter()
    last_meter = 0.0
    framebuf = (C.c_ubyte * 8)()
    nread = C.c_size_t()

    excl = {tid: collections.Counter() for tid in hot}        # (modul, rva) Blattadresse
    incl = {tid: collections.Counter() for tid in hot}        # Funktions-RVA in der EXE
    owner = {tid: collections.Counter() for tid in hot}       # erste EXE-Funktion, wenn Blatt ausserhalb
    nsamp = collections.Counter()

    cpu_start = {tid: cpu_time(h) for tid, h in threads.items()}
    wall_start = time.perf_counter()
    interval = 1.0 / rate
    nxt = wall_start
    end = wall_start + duration
    while True:
        now = time.perf_counter()
        if now >= end:
            break
        for tid in hot:
            h = threads[tid]
            if k32.Wow64SuspendThread(h) == 0xFFFFFFFF:
                continue
            try:
                struct.pack_into("<I", ctx, 0, WOW64_CONTEXT_CONTROL)
                if not k32.Wow64GetThreadContext(h, ctx):
                    continue
                ebp, eip = struct.unpack_from("<II", ctx, OFF_EBP)
                esp = struct.unpack_from("<I", ctx, OFF_ESP)[0]
                got = 0
                for size in (16384, 4096, 1024):
                    if k32.ReadProcessMemory(hproc, esp, stackbuf, size, C.byref(nread)):
                        got = nread.value
                        break
                chain = []
                fp, limit = ebp, esp + 0x100000
                for _ in range(32):
                    if not (esp <= fp < limit) or fp & 3:
                        break
                    if not k32.ReadProcessMemory(hproc, fp, framebuf, 8, C.byref(nread)):
                        break
                    nfp, ret = struct.unpack_from("<II", framebuf, 0)
                    chain.append(ret)
                    if nfp <= fp:
                        break
                    fp = nfp
            finally:
                k32.ResumeThread(h)

            nsamp[tid] += 1
            mname, rva = mod_of(eip)
            excl[tid][(mname, rva)] += 1
            seen = set()
            leaf_in_exe = exe_base <= eip < exe_base + exe_size
            if leaf_in_exe:
                seen.add(img.func_of(eip - exe_base))
            first_exe = None
            cands = list(chain)
            if got:
                cands += struct.unpack_from("<%dI" % (got // 4), stackbuf, 0)
            for v in cands:
                r = v - exe_base
                if 0 <= r < exe_size and img.is_return_addr(r):
                    f = img.func_of(r)
                    if first_exe is None:
                        first_exe = f
                    seen.add(f)
            for f in seen:
                incl[tid][f] += 1
            if not leaf_in_exe and first_exe is not None:
                owner[tid][(mname, first_exe)] += 1
            if tid == hot[0]:
                ml = mname.lower()
                in_tick = F_TICK in seen
                if F_PACE in seen and not leaf_in_exe:
                    cat["idle"] += 1
                elif in_tick:
                    cat["sim"] += 1
                    if F_PATH in seen:
                        cat["sim_path"] += 1
                    if ml == "granny2.dll":
                        cat["sim_granny"] += 1
                else:
                    cat["rest"] += 1
                    if ml == "granny2.dll":
                        cat["rest_granny"] += 1
                    elif ml in ("d3d9.dll", "d3dx9_27.dll", "vulkan-1.dll") or ml.startswith(("nvoglv", "nvd3d", "amdvlk", "dxrenderer")):
                        cat["rest_gfx"] += 1
                    elif ml in ("ntdll.dll", "win32u.dll", "kernelbase.dll", "kernel32.dll", "user32.dll"):
                        cat["rest_os"] += 1
        if now - last_meter >= 0.05:
            last_meter = now
            if k32.ReadProcessMemory(hproc, exe_base + GAME_RVA + 0xCE2E8, gamebuf, 0x70, C.byref(nread)):
                g = struct.unpack_from("<28I", gamebuf, 0)
                gv = lambda off: g[(off - 0xCE2E8) // 4]
                if gv(G_ACTIVE) & 0xFF:
                    meter.append((gv(G_TICKMS), gv(G_FRAMEMS), gv(G_TICKS), gv(G_RATE)))
        nxt += interval
        delay = nxt - time.perf_counter()
        if delay > 0:
            time.sleep(delay)
        else:
            nxt = time.perf_counter()

    wall = time.perf_counter() - wall_start
    cpu = {tid: cpu_time(h) - cpu_start[tid] for tid, h in threads.items()}
    for h in threads.values():
        k32.CloseHandle(h)
    k32.CloseHandle(hproc)

    # ------------------------------ Auswertung ------------------------------
    out = []
    P = out.append
    P("=" * 78)
    P("Stronghold 2 Profil - %.1f s, %s" % (wall, time.strftime("%d.%m.%Y %H:%M:%S")))
    P("=" * 78)
    P("CPU-Last pro Thread (100%% = ein Kern voll ausgelastet), Summe %.0f%%:" %
      (sum(cpu.values()) / wall * 100))
    for tid, c in sorted(cpu.items(), key=lambda x: -x[1])[:8]:
        P("  Thread %6d: %5.1f%%   (%d Samples)" % (tid, c / wall * 100, nsamp.get(tid, 0)))
    main_tid = hot[0]
    n = max(nsamp[main_tid], 1)
    P("")
    if meter:
        tick = sorted(m[0] for m in meter)
        frame = sorted(m[1] for m in meter)
        rate = sorted(m[3] for m in meter)[len(meter) // 2]
        avg = lambda xs: sum(xs) / len(xs)
        p95 = lambda xs: xs[min(len(xs) - 1, int(len(xs) * 0.95))]
        tpf = collections.Counter(m[2] for m in meter)
        P("--- Eigene Zeitmessung des Spiels (%d Messpunkte) ---" % len(meter))
        P("  Spielgeschwindigkeit (Ziel): %d Simulationsschritte/s -> alle %.1f ms einer" % (rate, 1000.0 / max(rate, 1)))
        P("  Dauer eines Simulationsschritts: Mittel %.1f ms, 95%%-Wert %d ms, Max %d ms" % (avg(tick), p95(tick), tick[-1]))
        P("  Dauer eines Bildes:              Mittel %.1f ms (= %.0f FPS), 95%%-Wert %d ms" % (avg(frame), 1000.0 / max(avg(frame), 0.1), p95(frame)))
        P("  Simulationsschritte pro Bild:    " + ", ".join("%dx: %.0f%%" % (k, v * 100.0 / len(meter)) for k, v in sorted(tpf.items())))
        need = avg(tick) * rate / 10.0
        P("  => Die Simulation allein braucht ca. %.0f%% eines Kerns%s" % (
            need, "  (UEBER 100%: Spiel kann das Tempo nicht halten)" if need > 100 else ""))
        P("")
    if sum(cat.values()):
        pc = lambda k: cat[k] * 100.0 / n
        P("--- Aufschluesselung Hauptlast-Thread %d ---" % main_tid)
        P("  %5.1f%%  Warten (Spiel ist schneller als noetig)" % pc("idle"))
        P("  %5.1f%%  Simulation" % pc("sim"))
        P("  %5.1f%%      davon Wegfindung" % pc("sim_path"))
        P("  %5.1f%%      davon Animation (granny2) innerhalb der Simulation" % pc("sim_granny"))
        P("  %5.1f%%  Rendering und Rest" % pc("rest"))
        P("  %5.1f%%      davon Animation (granny2)" % pc("rest_granny"))
        P("  %5.1f%%      davon Grafik-API (d3d9/DXVK, Treiber)" % pc("rest_gfx"))
        P("  %5.1f%%      davon Windows (Warten auf Praesentation, Nachrichten)" % pc("rest_os"))
        P("")
    P("--- Hauptlast-Thread %d: wo steht der Befehlszeiger? (nach Modul) ---" % main_tid)
    bymod = collections.Counter()
    for (m, rva), c in excl[main_tid].items():
        bymod[m] += c
    for m, c in bymod.most_common(14):
        P("  %5.1f%%  %s" % (c / n * 100, m))
    P("")
    P("--- Top-Funktionen im Spielcode selbst (exklusiv) ---")
    byfunc = collections.Counter()
    for (m, rva), c in excl[main_tid].items():
        if m.lower() == EXE_NAME:
            byfunc[img.func_of(rva)] += c
    for f, c in byfunc.most_common(30):
        P("  %5.1f%%  %s" % (c / n * 100, img.label(f)))
    P("")
    P("--- Top-Funktionen inklusive Unteraufrufe (wer verursacht die Last) ---")
    for f, c in incl[main_tid].most_common(45):
        P("  %5.1f%%  %s" % (c / n * 100, img.label(f)))
    P("")
    P("--- Last in fremden Modulen: aufrufende Spiel-Funktion ---")
    for (m, f), c in owner[main_tid].most_common(20):
        P("  %5.1f%%  %-18s <- %s" % (c / n * 100, m, img.label(f)))
    text = "\n".join(out)
    print(text)

    stamp = time.strftime("%Y%m%d_%H%M%S")
    res = {
        "wall": wall, "rate": rate, "exe_base": exe_base,
        "modules": [[b, s, nm] for b, s, nm in mods],
        "cpu": {str(t): c for t, c in cpu.items()},
        "meter": meter, "categories": dict(cat),
        "samples": {str(t): c for t, c in nsamp.items()},
        "excl": {str(t): [[m, r, c] for (m, r), c in ctr.most_common()]
                 for t, ctr in excl.items()},
        "incl": {str(t): [[f, c] for f, c in ctr.most_common()]
                 for t, ctr in incl.items()},
        "owner": {str(t): [[m, f, c] for (m, f), c in ctr.most_common()]
                  for t, ctr in owner.items()},
    }
    base = os.path.join(HERE, "profile_" + stamp)
    with open(base + ".json", "w", encoding="utf-8") as f:
        json.dump(res, f)
    with open(base + ".txt", "w", encoding="utf-8") as f:
        f.write(text + "\n")
    print("\nGespeichert: %s.txt / .json" % base)


if __name__ == "__main__":
    main()
