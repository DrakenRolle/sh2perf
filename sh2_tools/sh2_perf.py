#!/usr/bin/env python3
r"""
Steuerung fuer sh2perf.dll (Performance-Eingriffe im laufenden Stronghold 2).

Die DLL aendert nur Code im Arbeitsspeicher des laufenden Spiels; nach einem
Neustart des Spiels ist alles wieder im Originalzustand.

Aufruf:
    python sh2_tools\sh2_perf.py start               Spiel starten, DLL laden, alles einschalten
                                                     (auch per Doppelklick: Stronghold2_fast.bat)
    python sh2_tools\sh2_perf.py start performance   wie oben, aber ohne Eingriffe in die Spiellogik
                                                     (Stronghold2_fast_performance_only.bat)
    python sh2_tools\sh2_perf.py start sort deform   nur die genannten Gruppen einschalten
Die uebrigen Befehle brauchen ein laufendes Spiel:
    python sh2_tools\sh2_perf.py inject              DLL in das laufende Spiel laden
    python sh2_tools\sh2_perf.py status              Zustand und Zaehler anzeigen
    python sh2_tools\sh2_perf.py on sort deform      Gruppen einschalten (auch: verify)
    python sh2_tools\sh2_perf.py off                 alles ausschalten (Originalverhalten)
    python sh2_tools\sh2_perf.py ab [sekunden]       Vorher-Nachher-Messung in der laufenden Partie

Gruppen:
    sort     Sichtbare Figuren einmal pro Bild sortieren statt Einfuege-Sortierung
    deform   Verformung der Modelle auf mehreren Kernen
    pose     Posen-Berechnung im Hintergrund auf mehreren Kernen (braucht deform)
    iblock   Index-Puffer pro Stapel einmal sperren (braucht deform)
    fx       Matrizen der starren Meshes direkt am aktiven Effekt setzen
    idx      Dreiecks-Indizes auf den Arbeitern kopieren (braucht deform und iblock; gemessen langsamer, aus)
    batch    groessere Vertex-/Index-Puffer: etwa 4x groessere Zeichenstapel (gemessen langsamer, aus)
    scan     Zielsuche ueberspringt Rasterfelder ohne Feind (Spiellogik!)
    vscan    Pruefmodus scan: uebersprungene Felder trotzdem durchgehen
    ballista Verhaltensaenderung: eigene Feuerballisten suchen sich selbst Ziele (Spiellogik!)
    edge     Absturzschutz: Bauen ausserhalb des Kartenrands wird abgelehnt statt abzustuerzen
    vfx      Pruefmodus fx: jeden gesetzten Wert zuruecklesen und vergleichen
    verify   Pruefmodus Verformung: parallele Ergebnisse seriell nachrechnen (langsam)
    vpose    Pruefmodus Posen: jede Pose mit dem Original nachrechnen (langsam)
    pmain / pone / keep   Testschalter fuer die Fehlersuche (Posen nur im Haupt-Thread /
             nur ein Arbeiter / Pruefmodus schaltet bei Abweichung nicht ab)
"""
import ctypes as C
import os
import struct
import sys
import time
from ctypes import wintypes as W

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import sh2_profile as P  # Prozess-/Modul-Helfer und Takt-Felder

def newest_dll():
    """Neueste gebaute Fassung (sh2perf_vN.dll), sonst sh2perf.dll."""
    import glob
    import re
    best, bestn = os.path.join(HERE, "perf", "sh2perf.dll"), 0
    for f in glob.glob(os.path.join(HERE, "perf", "sh2perf_v*.dll")):
        m = re.search(r"_v(\d+)\.dll$", f)
        if m and int(m.group(1)) > bestn:
            best, bestn = f, int(m.group(1))
    return best


DLL = os.environ.get("SH2PERF_DLL") or newest_dll()   # SH2PERF_DLL: bestimmte Fassung erzwingen (Vergleichsmessung)
MAP_NAME = "Local\\SH2PerfCtl"
GROUPS = {"sort": 0x001, "deform": 0x002, "pose": 0x004, "iblock": 0x008, "fx": 0x010, "idx": 0x020, "batch": 0x040, "scan": 0x080, "ballista": 0x10000, "edge": 0x20000, "vfx": 0x4000, "vscan": 0x8000,
          "verify": 0x100, "vpose": 0x200, "pmain": 0x400, "pone": 0x800, "keep": 0x1000,
          "pstat": 0x2000}
# Was "start" ohne weitere Angabe einschaltet: alles, was sich bewaehrt hat.
# scan und ballista greifen in die Spiellogik ein (Mehrspieler: nur, wenn alle Mitspieler sie nutzen).
DEFAULT_GROUPS = ("sort", "deform", "pose", "iblock", "fx", "edge", "scan", "ballista")
# Dasselbe ohne Eingriffe in die Spiellogik (Aufruf: start performance; "leistung" geht auch)
SAFE_GROUPS = ("sort", "deform", "pose", "iblock", "fx", "edge")

k32 = C.WinDLL("kernel32", use_last_error=True)
u32 = C.WinDLL("user32", use_last_error=True)
H = C.c_void_p
for fn, res, args in (
    ("OpenProcess", H, (W.DWORD, W.BOOL, W.DWORD)),
    ("VirtualAllocEx", H, (H, H, C.c_size_t, W.DWORD, W.DWORD)),
    ("WriteProcessMemory", W.BOOL, (H, H, C.c_void_p, C.c_size_t, C.POINTER(C.c_size_t))),
    ("CreateRemoteThread", H, (H, H, C.c_size_t, H, H, W.DWORD, C.POINTER(W.DWORD))),
    ("WaitForSingleObject", W.DWORD, (H, W.DWORD)),
    ("GetExitCodeThread", W.BOOL, (H, C.POINTER(W.DWORD))),
    ("CloseHandle", W.BOOL, (H,)),
    ("OpenFileMappingW", H, (W.DWORD, W.BOOL, W.LPCWSTR)),
    ("MapViewOfFile", H, (H, W.DWORD, W.DWORD, W.DWORD, C.c_size_t)),
):
    f = getattr(k32, fn)
    f.restype, f.argtypes = res, args
u32.GetForegroundWindow.restype = H
u32.GetWindowThreadProcessId.argtypes = (H, C.POINTER(W.DWORD))


def _ctl_class(nbases):
    """Aufbau des Steuerblocks; bis Fassung 9 hatte die Tabelle der Ladeadressen 12 Eintraege, danach 28."""
    class Ctl(C.Structure):
        _fields_ = [(n, C.c_int32) if isinstance(n, str) else n for n in _CTL_FIELDS(nbases)]
    return Ctl


def _CTL_FIELDS(nbases):
    return (
        "magic", "version", "request", "applied", "available", "workers", "frames",
        "sort_n", "sort_skipped", "jobs_frame", "sync_frame", "passes_frame",
        "locks_frame", "verify_bad", "verify_jobs", "vb_size", "last_error",
        "hook_installed", "workers_wanted", "pose_frame", "pose_serial",
        "pose_verify", "pose_bad", "ib_locks_frame",
        "pose_sync", "pose_fix", "pose_fix_lost",
        "pose_total", "pose_serial_total", "pose_sync_total", "vrec_n",
        ("vrec", (C.c_int32 * 16) * 8),
        "exc_n", ("exc", (C.c_int32 * 40) * 4), ("bases", C.c_int32 * nbases),
        "st_total", "st_repeat", "st_repeat_same", "st_prev", "st_prev_same",
        "fx_fast", "fx_slow", "fx_bad",
        "scan_skip", "scan_walk", "scan_bad", "scan_checked", "batch_vb", "fb_calls", "fb_targets", "edge_hits")


Ctl = _ctl_class(28)
Ctl9 = _ctl_class(12)


def open_ctl():
    h = k32.OpenFileMappingW(0xF001F, False, MAP_NAME)
    if not h:
        return None
    p = k32.MapViewOfFile(h, 0xF001F, 0, 0, 4096)
    if not p:
        return None
    c = Ctl.from_address(p)
    if c.magic != 0x50324853:
        return None
    return c if c.version >= 10 else Ctl9.from_address(p)


def where(c, addr):
    """Ordnet eine Adresse einem Modul zu (Adressen wie im jeweiligen Disassembly)."""
    a = addr & 0xFFFFFFFF
    b = [x & 0xFFFFFFFF for x in c.bases]
    size = b[3] or 0x92000
    if b[1] and b[1] <= a < b[1] + size:
        return "granny2 %08X" % (a - b[1] + 0x50000000)
    for i in range(24):
        if b[4 + i] and b[4 + i] <= a < b[4 + i] + size:
            return "granny-Kopie%d %08X" % (i, a - b[4 + i] + 0x50000000)
    if b[2] and b[2] <= a < b[2] + 0x100000:
        return "sh2perf %08X" % (a - b[2] + 0x10000000)
    if b[0] and b[0] <= a < b[0] + 0x2000000:
        return "EXE %08X" % (a - b[0] + 0x400000)
    return "%08X" % a


def crash_report(c, log=print):
    """Gibt die von der DLL aufgezeichneten Ausnahmen aus (letzte 4)."""
    n = c.exc_n
    if not n:
        log("  keine Ausnahme aufgezeichnet")
        return
    log("  aufgezeichnete Ausnahmen: %d" % n)
    for k in range(max(0, n - 4), n):
        v = [x & 0xFFFFFFFF for x in c.exc[k & 3]]
        who = "Haupt-Thread" if v[4] else ("Arbeiter %d" % (v[5] if v[5] < 0x80000000 else -1) if v[5] != 0xFFFFFFFF else "anderer Thread %d" % v[15])
        log("  #%d Code %08X bei %s (%s), Zugriff %s auf %08X" % (
            k + 1, v[0], where(c, v[1]), who, {0: "lesend", 1: "schreibend", 8: "ausfuehrend"}.get(v[2], "?"), v[3]))
        log("     eax=%08X ebx=%08X ecx=%08X edx=%08X esi=%08X edi=%08X ebp=%08X esp=%08X" % tuple(v[6:14]))
        log("     Stapel: " + " | ".join(where(c, x) for x in v[16:40]))


def names(mask):
    return "+".join(n for n, b in GROUPS.items() if mask & b) or "aus"


def export_rva(path, name):
    d = open(path, "rb").read()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec = struct.unpack_from("<H", d, pe + 6)[0]
    optsz = struct.unpack_from("<H", d, pe + 20)[0]
    secs = [struct.unpack_from("<8sIIII", d, pe + 24 + optsz + i * 40) for i in range(nsec)]

    def off(rva):
        for _, vs, va, rs, ro in secs:
            if va <= rva < va + max(vs, rs):
                return ro + rva - va
        raise ValueError(rva)

    exp_rva, exp_size = struct.unpack_from("<II", d, pe + 24 + 96)
    o = off(exp_rva)
    nnames, afun, anames, aord = struct.unpack_from("<I", d, o + 24)[0], *struct.unpack_from("<III", d, o + 28)
    for i in range(nnames):
        nrva = struct.unpack_from("<I", d, off(anames) + 4 * i)[0]
        no = off(nrva)
        if d[no:d.index(b"\0", no)] == name.encode():
            ordi = struct.unpack_from("<H", d, off(aord) + 2 * i)[0]
            rva = struct.unpack_from("<I", d, off(afun) + 4 * ordi)[0]
            if exp_rva <= rva < exp_rva + exp_size:
                return None  # Weiterleitung
            return rva
    return None


def inject(pid):
    if open_ctl():
        print("DLL ist bereits geladen.")
        return True
    if not os.path.isfile(DLL):
        raise SystemExit("DLL fehlt: " + DLL)
    hp = k32.OpenProcess(0x043A, False, pid)  # CREATE_THREAD|QUERY|VM_OPERATION|VM_WRITE|VM_READ
    if not hp:
        raise SystemExit("Kein Zugriff auf den Spielprozess (Fehler %d)." % C.get_last_error())
    mods = {n.lower(): b for b, s, n in P.list_modules(hp)}
    sysdir = os.path.join(os.environ.get("WINDIR", r"C:\Windows"), "SysWOW64")
    target = None
    for dll in ("kernel32.dll", "kernelbase.dll"):
        rva = export_rva(os.path.join(sysdir, dll), "LoadLibraryW")
        if rva and dll in mods:
            target = mods[dll] + rva
            break
    if not target:
        raise SystemExit("LoadLibraryW im Spielprozess nicht gefunden.")
    path = (DLL + "\0").encode("utf-16le")
    mem = k32.VirtualAllocEx(hp, None, len(path), 0x3000, 0x04)
    n = C.c_size_t()
    if not mem or not k32.WriteProcessMemory(hp, mem, path, len(path), C.byref(n)):
        raise SystemExit("Konnte den DLL-Pfad nicht in den Spielprozess schreiben.")
    th = k32.CreateRemoteThread(hp, None, 0, target, mem, 0, None)
    if not th:
        raise SystemExit("Konnte den Lade-Thread nicht starten (Fehler %d)." % C.get_last_error())
    k32.WaitForSingleObject(th, 15000)
    code = W.DWORD()
    k32.GetExitCodeThread(th, C.byref(code))
    k32.CloseHandle(th)
    if not code.value:
        raise SystemExit("LoadLibrary im Spiel ist fehlgeschlagen.")
    for _ in range(60):
        c = open_ctl()
        if c and (c.hook_installed or c.last_error):
            break
        time.sleep(0.1)
    c = open_ctl()
    if not c:
        raise SystemExit("DLL geladen, aber der Steuerblock ist nicht erreichbar.")
    print("DLL geladen. Verfuegbar: %s, Arbeiter-Threads: %d, Haken gesetzt: %s, Fehler: %d" % (
        names(c.available), c.workers, bool(c.hook_installed), c.last_error))
    return bool(c.hook_installed)


def status(c):
    print("angefordert: %-12s aktiv: %-12s verfuegbar: %s" % (names(c.request), names(c.applied), names(c.available)))
    print("Arbeiter-Threads: %d   Bilder seit Laden: %d   Fehlercode: %d" % (c.workers, c.frames, c.last_error))
    print("Sortierung: %d Figuren, uebersprungen %d" % (c.sort_n, c.sort_skipped))
    print("Verformung letztes Bild: %d Auftraege parallel, %d seriell, %d Durchlaeufe, %d Puffer-Sperren, Puffer %d KB" % (
        c.jobs_frame, c.sync_frame, c.passes_frame, c.locks_frame, c.vb_size // 1024))
    print("Pruefmodus Verformung: %d verglichen, %d Abweichungen" % (c.verify_jobs, c.verify_bad))
    if c.version >= 2:
        print("Posen letztes Bild: %d parallel, %d seriell belassen; Index-Puffer-Sperren %d" % (
            c.pose_frame, c.pose_serial, c.ib_locks_frame))
        print("Pruefmodus Posen: %d verglichen, %d Abweichungen" % (c.pose_verify, c.pose_bad))
    if c.version >= 16:
        print("Kartenrand-Schutz: %d abgefangene Zugriffe ausserhalb der Karte" % c.edge_hits)
    if c.version >= 15:
        print("Feuerballisten (eigene): %d Pruefungen, %d Ziele von selbst zugewiesen" % (c.fb_calls, c.fb_targets))
    if c.version >= 13:
        print("Zielsuche letztes Bild: %d Felder uebersprungen, %d durchgegangen; Pruefmodus: %d geprueft, %d Abweichungen | Vertex-Puffer %d KB" % (
            c.scan_skip, c.scan_walk, c.scan_checked, c.scan_bad, c.batch_vb // 1024))
    if c.version >= 9:
        print("Shader-Matrizen letztes Bild: %d direkt, %d auf dem Originalweg; Pruefmodus: %d Abweichungen" % (
            c.fx_fast, c.fx_slow, c.fx_bad))
    if c.version >= 3:
        print("Posen: %d Matrizen starrer Teile nachgetragen, %d erzwungene Abgleiche, %d verlorene Marken" % (
            c.pose_fix, c.pose_sync, c.pose_fix_lost))


class Game:
    """Liest die Zeitmessung des Spiels (nur lesend)."""

    def __init__(self):
        self.pid = P.find_pid()
        if not self.pid:
            raise SystemExit("Stronghold 2 laeuft nicht.")
        self.hp = P.k32.OpenProcess(0x0410, False, self.pid)
        self.base = next(b for b, s, n in P.list_modules(self.hp) if n.lower() == "stronghold2.exe")
        self.buf = (C.c_ubyte * 0x70)()
        self.b1 = (C.c_ubyte * 1)()
        self.n = C.c_size_t()

    def alive(self):
        return P.find_pid() == self.pid

    def fields(self):
        if not P.k32.ReadProcessMemory(self.hp, self.base + P.GAME_RVA + 0xCE2E8, self.buf, 0x70, C.byref(self.n)):
            return None
        g = struct.unpack_from("<28I", self.buf, 0)
        return {o: g[(o - 0xCE2E8) // 4] for o in (P.G_TICKMS, P.G_FRAMEMS, P.G_TICKS, P.G_RATE)}, bytes(self.buf)

    def flag(self, off):
        if not P.k32.ReadProcessMemory(self.hp, self.base + P.GAME_RVA + off, self.b1, 1, C.byref(self.n)):
            return None
        return self.b1[0]

    def in_match(self):
        f4, f5, fa, fb = self.flag(4), self.flag(5), self.flag(0x4029A), self.flag(0xCE139)
        return None not in (f4, f5, fa, fb) and fa == 0 and f4 != 0 and fb == 0 and f5 == 0

    def foreground(self):
        p = W.DWORD()
        u32.GetWindowThreadProcessId(u32.GetForegroundWindow(), C.byref(p))
        return p.value == self.pid


def wait_match(g, timeout=540):
    print("Warte auf eine laufende Partie im Vordergrund ...", flush=True)
    last, ok, t0 = None, None, time.time()
    while time.time() - t0 < timeout:
        r = g.fields()
        moving = r is not None and last is not None and r[1] != last
        last = r[1] if r else None
        if g.foreground() and moving and g.in_match():
            ok = ok or time.time()
            if time.time() - ok >= 5:
                return True
        else:
            ok = None
        time.sleep(0.5)
    return False


def measure(g, seconds):
    """Mittelt die vom Spiel selbst gemessene Bild- und Tickdauer."""
    frames, ticks, tpf, bad = [], [], [], 0
    t0 = time.time()
    while time.time() - t0 < seconds:
        if not g.alive():
            return None
        if not (g.foreground() and g.in_match()):
            bad += 1
        r = g.fields()
        if r:
            frames.append(r[0][P.G_FRAMEMS]); ticks.append(r[0][P.G_TICKMS]); tpf.append(r[0][P.G_TICKS])
        time.sleep(0.02)
    if not frames:
        return None
    avg = lambda x: sum(x) / len(x)
    fs = sorted(frames)
    return {"frame": avg(frames), "p95": fs[int(len(fs) * 0.95)], "tick": avg(ticks),
            "tpf": avg(tpf), "fps": 1000.0 / max(avg(frames), 0.1), "gestoert": bad}


def ab(seconds):
    g = Game()
    if not wait_match(g):
        raise SystemExit("Zeit abgelaufen: keine laufende Partie im Vordergrund.")
    if not inject(g.pid):
        raise SystemExit("Haken konnte nicht gesetzt werden - Abbruch.")
    c = open_ctl()
    plan = [("Original", 0), ("nur Sortierung", 0x001)]
    if c.available & 0x002:
        plan += [("PRUEFUNG", 0x103), ("Sortierung + Verformung", 0x003)]
    plan += [("Original (Gegenprobe)", 0)]
    print("%-26s %7s %9s %9s %8s %10s" % ("Einstellung", "FPS", "Bild ms", "95% ms", "Tick ms", "Ticks/Bild"))
    for name, mask in plan:
        c.request = mask
        t0 = time.time()
        while c.applied != mask and time.time() - t0 < 5:
            time.sleep(0.05)
        if not g.alive():
            raise SystemExit("Das Spiel ist nicht mehr da (Absturz?) bei Einstellung: " + name)
        if c.applied != mask:
            print("%-26s  nicht aktiv geworden (aktiv: %s, Fehler %d)" % (name, names(c.applied), c.last_error))
            if mask & 0x002:
                break
            continue
        if name == "PRUEFUNG":
            # Erst pruefen, dann messen: jedes parallele Ergebnis wird seriell nachgerechnet.
            # Bei einer Abweichung repariert die DLL das Bild und schaltet die Gruppe selbst ab.
            time.sleep(5.0)
            print("Pruefmodus: %d Verformungen nachgerechnet, %d Abweichungen" % (c.verify_jobs, c.verify_bad), flush=True)
            if c.verify_bad or c.last_error == 200 or c.verify_jobs == 0:
                print("  -> Verformung auf mehreren Kernen NICHT in Ordnung, bleibt aus.")
                c.request = 0x001
                time.sleep(0.5)
                plan = [x for x in plan if not (x[1] & 0x002)]
                break
            continue
        time.sleep(2.0)
        r = measure(g, seconds)
        if r is None:
            raise SystemExit("Das Spiel ist nicht mehr da (Absturz?) bei Einstellung: " + name)
        print("%-26s %7.1f %9.1f %9d %8.1f %10.1f%s" % (
            name, r["fps"], r["frame"], r["p95"], r["tick"], r["tpf"],
            "   (Spiel war zeitweise nicht im Vordergrund)" if r["gestoert"] > 5 else ""), flush=True)
        if mask & 0x002:
            print("    Verformung: %d Auftraege parallel, %d seriell, %d Durchlaeufe, %d Sperren pro Bild; Sortierung %d Figuren" % (
                c.jobs_frame, c.sync_frame, c.passes_frame, c.locks_frame, c.sort_n), flush=True)
    c.request = 0
    time.sleep(0.5)
    print("Zum Schluss ausgeschaltet (Originalverhalten).")


def start(groups):
    """Startet das Spiel (falls es nicht laeuft), laedt die DLL und schaltet die Gruppen ein."""
    import subprocess
    game_dir = os.path.dirname(HERE)
    pid = P.find_pid()
    if not pid:
        env = dict(os.environ, SteamAppId="40960", SteamGameId="40960")
        subprocess.Popen([os.path.join(game_dir, "Stronghold2.exe")], cwd=game_dir, env=env)
        for _ in range(80):
            pid = P.find_pid()
            if pid:
                break
            time.sleep(0.25)
        if not pid:
            raise SystemExit("Spiel ist nicht gestartet.")
        print("Spiel gestartet (PID %d)." % pid)
    # warten, bis der Prozess fertig geladen ist (alle Bibliotheken vorhanden)
    hp = P.k32.OpenProcess(0x0410, False, pid)
    for _ in range(120):
        mods = {n.lower() for b, s, n in P.list_modules(hp)}
        if {"granny2.dll", "d3dx9_27.dll", "dxrenderer.dll"} <= mods:
            break
        time.sleep(0.25)
    time.sleep(2.0)
    if not inject(pid):
        raise SystemExit("Haken konnte nicht gesetzt werden.")
    c = open_ctl()
    mask = 0
    # idx (Index-Kopie auf den Arbeitern) und batch sind gemessen langsamer und bleiben deshalb aus
    for a in groups or DEFAULT_GROUPS:
        if a not in GROUPS:
            raise SystemExit("Unbekannte Gruppe: " + a)
        mask |= GROUPS[a]
    mask &= c.available
    c.request = mask
    print("Eingeschaltet (wird mit dem ersten Bild einer Partie wirksam): " + names(mask))


def main():
    args = [a.lower() for a in sys.argv[1:]]
    cmd = args[0] if args else "status"
    if cmd == "ab":
        ab(float(args[1]) if len(args) > 1 else 12.0)
        return
    if cmd == "start":
        start(SAFE_GROUPS if args[1:] in (["performance"], ["leistung"]) else args[1:])
        return
    pid = P.find_pid()
    if not pid:
        raise SystemExit("Stronghold 2 laeuft nicht.")
    if cmd == "inject":
        inject(pid)
        return
    c = open_ctl()
    if not c:
        raise SystemExit("DLL ist nicht geladen - zuerst: python sh2_tools\\sh2_perf.py inject")
    if cmd == "on":
        mask = 0
        for a in args[1:]:
            if a not in GROUPS:
                raise SystemExit("Unbekannte Gruppe: " + a)
            mask |= GROUPS[a]
        c.request = mask or 0x003
    elif cmd == "off":
        c.request = 0
    elif cmd != "status":
        raise SystemExit(__doc__)
    time.sleep(0.3)
    status(c)


if __name__ == "__main__":
    main()
