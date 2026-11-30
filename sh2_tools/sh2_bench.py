#!/usr/bin/env python3
r"""
Automatischer Testlauf fuer Stronghold 2: startet das Spiel, klickt sich bis in
die Testkarte, platziert das Vorratslager und stellt die Kamera auf die Armee.

WICHTIG: Waehrend das Skript laeuft, Maus und Tastatur nicht benutzen. Es
bricht ab, sobald das Spielfenster nicht mehr im Vordergrund ist (kein Klick
landet in einem anderen Programm).

Aufruf:
    python sh2_tools\sh2_bench.py prepare [--restart]   Spiel starten und Testszene herstellen
    python sh2_tools\sh2_bench.py run [--restart] [--keep] [sek] [--shots <vorsilbe>]
                                                        Testszene herstellen, DLL laden, pruefen,
                                                        alle Gruppen der Reihe nach messen und das
                                                        Spiel danach beenden (--keep: offen lassen)
    python sh2_tools\sh2_bench.py shot <datei.png> [x0 y0 x1 y1] [teiler]
    python sh2_tools\sh2_bench.py quit                   Spiel beenden

Der Menueweg (fuer 3840x2160, Koordinaten werden auf andere Aufloesungen
umgerechnet): Spielen -> Kriegspfad -> Koenigsmacher -> Liste 2x umsortieren ->
oberste Karte (neueste) -> Wuerfel -> Start.
"""
import ctypes as C
import os
import struct
import subprocess
import sys
import time
import zlib
from ctypes import wintypes as W

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
GAME_DIR = os.path.dirname(HERE)
sys.path.insert(0, HERE)
import sh2_profile as P

u32 = C.WinDLL("user32", use_last_error=True)
gdi = C.WinDLL("gdi32", use_last_error=True)
try:
    C.WinDLL("shcore").SetProcessDpiAwareness(2)
except Exception:
    u32.SetProcessDPIAware()

ULONG_PTR = C.c_size_t


class MOUSEINPUT(C.Structure):
    _fields_ = [("dx", W.LONG), ("dy", W.LONG), ("mouseData", W.DWORD),
                ("dwFlags", W.DWORD), ("time", W.DWORD), ("dwExtraInfo", ULONG_PTR)]


class KEYBDINPUT(C.Structure):
    _fields_ = [("wVk", W.WORD), ("wScan", W.WORD), ("dwFlags", W.DWORD),
                ("time", W.DWORD), ("dwExtraInfo", ULONG_PTR)]


class _U(C.Union):
    _fields_ = [("mi", MOUSEINPUT), ("ki", KEYBDINPUT)]


class INPUT(C.Structure):
    _fields_ = [("type", W.DWORD), ("u", _U)]


class POINT(C.Structure):
    _fields_ = [("x", W.LONG), ("y", W.LONG)]


class RECT(C.Structure):
    _fields_ = [("l", W.LONG), ("t", W.LONG), ("r", W.LONG), ("b", W.LONG)]


class BITMAPINFOHEADER(C.Structure):
    _fields_ = [("biSize", W.DWORD), ("biWidth", W.LONG), ("biHeight", W.LONG),
                ("biPlanes", W.WORD), ("biBitCount", W.WORD), ("biCompression", W.DWORD),
                ("biSizeImage", W.DWORD), ("biXPelsPerMeter", W.LONG),
                ("biYPelsPerMeter", W.LONG), ("biClrUsed", W.DWORD), ("biClrImportant", W.DWORD)]


EnumProc = C.WINFUNCTYPE(W.BOOL, W.HWND, W.LPARAM)
u32.EnumWindows.argtypes = (EnumProc, W.LPARAM)
u32.EnumChildWindows.argtypes = (W.HWND, EnumProc, W.LPARAM)
u32.GetWindowThreadProcessId.argtypes = (W.HWND, C.POINTER(W.DWORD))
u32.GetWindowTextW.argtypes = (W.HWND, W.LPWSTR, C.c_int)
u32.GetClassNameW.argtypes = (W.HWND, W.LPWSTR, C.c_int)
u32.IsWindowVisible.argtypes = (W.HWND,)
u32.PostMessageW.argtypes = (W.HWND, W.UINT, W.WPARAM, W.LPARAM)
u32.SendInput.argtypes = (W.UINT, C.POINTER(INPUT), C.c_int)
u32.GetForegroundWindow.restype = W.HWND
u32.AttachThreadInput.argtypes = (W.DWORD, W.DWORD, W.BOOL)
u32.BringWindowToTop.argtypes = (W.HWND,)
u32.SetForegroundWindow.argtypes = (W.HWND,)
u32.ClientToScreen.argtypes = (W.HWND, C.POINTER(POINT))
u32.GetClientRect.argtypes = (W.HWND, C.POINTER(RECT))
u32.MapVirtualKeyW.argtypes = (W.UINT, W.UINT)
u32.GetDC.restype = W.HDC
u32.GetDC.argtypes = (W.HWND,)
u32.ReleaseDC.argtypes = (W.HWND, W.HDC)
u32.PrintWindow.argtypes = (W.HWND, W.HDC, W.UINT)
gdi.CreateCompatibleDC.restype = W.HDC
gdi.CreateCompatibleDC.argtypes = (W.HDC,)
gdi.CreateDIBSection.restype = W.HBITMAP
gdi.CreateDIBSection.argtypes = (W.HDC, C.c_void_p, W.UINT, C.POINTER(C.c_void_p), W.HANDLE, W.DWORD)
gdi.SelectObject.restype = W.HGDIOBJ
gdi.SelectObject.argtypes = (W.HDC, W.HGDIOBJ)
gdi.DeleteObject.argtypes = (W.HGDIOBJ,)
gdi.DeleteDC.argtypes = (W.HDC,)

REF_W, REF_H = 3840, 2160     # Koordinaten unten gelten fuer diese Aufloesung


class Lost(Exception):
    """Spielfenster ist nicht mehr im Vordergrund."""


# ------------------------------------------------------------------ Fenster
def _text(h):
    b = C.create_unicode_buffer(256)
    u32.GetWindowTextW(h, b, 256)
    return b.value


def _cls(h):
    b = C.create_unicode_buffer(256)
    u32.GetClassNameW(h, b, 256)
    return b.value


def windows(pid):
    out = []

    def cb(h, _):
        p = W.DWORD()
        u32.GetWindowThreadProcessId(h, C.byref(p))
        if p.value == pid and u32.IsWindowVisible(h):
            out.append(h)
        return True

    u32.EnumWindows(EnumProc(cb), 0)
    return out


def game_window(pid):
    for h in windows(pid):
        if _cls(h) == "DragonflyWindow":
            return h
    return None


def click_start_dialog(pid):
    """Start-Dialog (Grafikeinstellungen): 'Spielen' per Fensternachricht, ohne Maus."""
    for h in windows(pid):
        if _cls(h) != "#32770":
            continue
        kids = []
        u32.EnumChildWindows(h, EnumProc(lambda c, _: kids.append(c) or True), 0)
        for c in kids:
            if _cls(c) == "Button" and _text(c).replace("&", "") in ("Spielen", "Play"):
                u32.PostMessageW(c, 0x00F5, 0, 0)  # BM_CLICK
                return True
    return False


class Game:
    def __init__(self, pid):
        self.pid = pid
        self.hwnd = None
        self.hp = P.k32.OpenProcess(0x0410, False, pid)
        self.base = None
        self.w, self.h = REF_W, REF_H

    def attach_window(self, timeout=60):
        t0 = time.time()
        while time.time() - t0 < timeout:
            if not P.find_pid():
                raise SystemExit("Das Spiel hat sich beendet.")
            click_start_dialog(self.pid)
            h = game_window(self.pid)
            if h:
                self.hwnd = h
                r = RECT()
                u32.GetClientRect(h, C.byref(r))
                self.w, self.h = r.r, r.b
                return True
            time.sleep(0.5)
        raise SystemExit("Kein Spielfenster erschienen.")

    # --- Zustand (nur lesend) ---
    def _flag(self, off):
        if self.base is None:
            self.base = next(b for b, s, n in P.list_modules(self.hp) if n.lower() == "stronghold2.exe")
        b = (C.c_ubyte * 1)()
        n = C.c_size_t()
        if not P.k32.ReadProcessMemory(self.hp, self.base + P.GAME_RVA + off, b, 1, C.byref(n)):
            return None
        return b[0]

    def in_match(self):
        f4, f5, fa, fb = self._flag(4), self._flag(5), self._flag(0x4029A), self._flag(0xCE139)
        return None not in (f4, f5, fa, fb) and fa == 0 and f4 != 0 and fb == 0 and f5 == 0

    def frame_fields(self):
        buf = (C.c_ubyte * 0x70)()
        n = C.c_size_t()
        if self.base is None:
            self._flag(4)
        if not P.k32.ReadProcessMemory(self.hp, self.base + P.GAME_RVA + 0xCE2E8, buf, 0x70, C.byref(n)):
            return None
        return bytes(buf)

    # --- Eingabe ---
    def front(self):
        return u32.GetForegroundWindow() == self.hwnd

    def focus(self):
        if self.front():
            return True
        for vk_flags in ((0x12, 0), (0x12, 2)):   # Alt antippen hebt die Vordergrund-Sperre auf
            i = INPUT(); i.type = 1; i.u.ki = KEYBDINPUT(vk_flags[0], 0, vk_flags[1], 0, 0)
            u32.SendInput(1, C.byref(i), C.sizeof(INPUT))
        u32.SetForegroundWindow(self.hwnd)
        time.sleep(0.5)
        if self.front():
            return True
        # zweiter Weg: Eingabe kurz an den Thread des Vordergrundfensters koppeln
        k32 = C.WinDLL("kernel32")
        fg = u32.GetForegroundWindow()
        t_fg = u32.GetWindowThreadProcessId(fg, None)
        t_me = k32.GetCurrentThreadId()
        u32.AttachThreadInput(t_me, t_fg, True)
        u32.BringWindowToTop(self.hwnd)
        u32.SetForegroundWindow(self.hwnd)
        u32.AttachThreadInput(t_me, t_fg, False)
        time.sleep(0.5)
        return self.front()

    def _need_front(self):
        if not self.front():
            for f in (0x0004, 0x0010):          # Maustasten sicher loslassen
                i = INPUT(); i.type = 0; i.u.mi = MOUSEINPUT(0, 0, 0, f, 0, 0)
                u32.SendInput(1, C.byref(i), C.sizeof(INPUT))
            raise Lost()

    def xy(self, x, y):
        """Referenzkoordinaten (3840x2160) -> Fensterpixel."""
        return int(round(x * self.w / REF_W)), int(round(y * self.h / REF_H))

    def move(self, x, y, settle=0.08):
        self._need_front()
        px, py = self.xy(x, y)
        p = POINT(px, py)
        u32.ClientToScreen(self.hwnd, C.byref(p))
        u32.SetCursorPos(p.x, p.y)
        time.sleep(settle)

    def click(self, x, y, right=False, hold=0.07, after=0.15):
        self.move(x, y)
        down, up = (0x0008, 0x0010) if right else (0x0002, 0x0004)
        for f, wait in ((down, hold), (up, after)):
            self._need_front()
            i = INPUT(); i.type = 0; i.u.mi = MOUSEINPUT(0, 0, 0, f, 0, 0)
            u32.SendInput(1, C.byref(i), C.sizeof(INPUT))
            time.sleep(wait)

    def key(self, vk, dur=0.07):
        self._need_front()
        ext = 1 if vk in (0x25, 0x26, 0x27, 0x28) else 0
        for up in (0, 2):
            i = INPUT(); i.type = 1
            i.u.ki = KEYBDINPUT(0, u32.MapVirtualKeyW(vk, 0), 0x0008 | up | ext, 0, 0)
            u32.SendInput(1, C.byref(i), C.sizeof(INPUT))
            time.sleep(dur)

    # --- Bild ---
    def capture(self):
        """Fensterinhalt als (breite, hoehe, BGRA-Bytes); braucht das Fenster im Vordergrund."""
        w, h = self.w, self.h
        sdc = u32.GetDC(None)
        mdc = gdi.CreateCompatibleDC(sdc)
        bmi = BITMAPINFOHEADER(40, w, -h, 1, 32, 0, 0, 0, 0, 0, 0)
        bits = C.c_void_p()
        bmp = gdi.CreateDIBSection(mdc, C.byref(bmi), 0, C.byref(bits), None, 0)
        old = gdi.SelectObject(mdc, bmp)
        u32.PrintWindow(self.hwnd, mdc, 2)
        data = C.string_at(bits, w * h * 4)
        gdi.SelectObject(mdc, old)
        gdi.DeleteObject(bmp)
        gdi.DeleteDC(mdc)
        u32.ReleaseDC(None, sdc)
        return w, h, data


def save_png(path, cap, region=None, div=1):
    w, h, data = cap
    x0, y0, x1, y1 = region or (0, 0, w, h)
    x0, y0, x1, y1 = max(0, x0), max(0, y0), min(w, x1), min(h, y1)
    rows = []
    ow = len(range(x0, x1, div))
    for y in range(y0, y1, div):
        row = data[(y * w + x0) * 4:(y * w + x1) * 4]
        out = bytearray(3 * ow)
        out[0::3] = row[2::4 * div]
        out[1::3] = row[1::4 * div]
        out[2::3] = row[0::4 * div]
        rows.append(b"\0" + bytes(out))

    def chunk(tag, body):
        return struct.pack(">I", len(body)) + tag + body + struct.pack(">I", zlib.crc32(tag + body) & 0xFFFFFFFF)

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", ow, len(rows), 8, 2, 0, 0, 0)) \
        + chunk(b"IDAT", zlib.compress(b"".join(rows), 6)) + chunk(b"IEND", b"")
    with open(path, "wb") as f:
        f.write(png)
    return ow, len(rows)


# ------------------------------------------------------------------ Ablauf
def start_game(restart=False):
    pid = P.find_pid()
    if pid and restart:
        subprocess.run(["taskkill", "/F", "/PID", str(pid)], capture_output=True)
        for _ in range(40):
            if not P.find_pid():
                break
            time.sleep(0.25)
        time.sleep(1.5)
        pid = None
    if not pid:
        env = dict(os.environ, SteamAppId="40960", SteamGameId="40960")
        subprocess.Popen([os.path.join(GAME_DIR, "Stronghold2.exe")], cwd=GAME_DIR, env=env)
        for _ in range(60):
            pid = P.find_pid()
            if pid:
                break
            time.sleep(0.25)
        if not pid:
            raise SystemExit("Spiel ist nicht gestartet.")
    g = Game(pid)
    g.attach_window()
    return g


# Menueweg zur Testkarte: (x, y, Wartezeit danach, Beschreibung)
MENU_PATH = [
    (977, 503, 2.0, "Hauptmenue: Spielen"),
    (2477, 864, 2.0, "Waehlt Euren Weg: Kriegspfad (rechtes Bild)"),
    (1323, 674, 2.5, "Koenigsmacher"),
    (3097, 925, 1.5, "Kartenliste umsortieren (1)"),
    (3097, 925, 1.5, "Kartenliste umsortieren (2)"),
    (2634, 1002, 1.5, "oberste Karte waehlen (Testmap)"),
    (2160, 438, 1.5, "Wuerfel: zufaellige Spielerzuweisung"),
    (3145, 1958, 1.0, "Start"),
]


def wait_moving(g, seconds, timeout=40):
    """Wartet, bis die Spielschleife 'seconds' lang durchgehend laeuft."""
    last, ok, t0 = None, None, time.time()
    while time.time() - t0 < timeout:
        cur = g.frame_fields()
        if cur is not None and last is not None and cur != last:
            ok = ok or time.time()
            if time.time() - ok >= seconds:
                return True
        else:
            ok = None
        last = cur
        time.sleep(0.25)
    return False


def pixel(cap, x, y):
    """(r, g, b) an Fensterpixel x, y."""
    w, h, data = cap
    o = (min(max(y, 0), h - 1) * w + min(max(x, 0), w - 1)) * 4
    return data[o + 2], data[o + 1], data[o]


def is_main_menu(g, cap):
    """Hauptmenue: tiefrotes Banner links, an drei Stellen zwischen/unter den Knoepfen."""
    for x, y in ((614, 1344), (1344, 1344), (960, 1651)):
        r, gr, b = pixel(cap, *g.xy(x, y))
        if not (r > 70 and r > 2.2 * gr and r > 2.2 * b):
            return False
    return True


def wait_main_menu(g, log=print, timeout=90):
    """Wartet, bis der Ladebildschirm vorbei ist und das Hauptmenue 1,5 s stabil steht."""
    t0, ok = time.time(), None
    while time.time() - t0 < timeout:
        if not P.find_pid():
            raise SystemExit("Das Spiel hat sich beendet.")
        if not g.front() and not g.focus():
            raise Lost()
        if is_main_menu(g, g.capture()):
            ok = ok or time.time()
            if time.time() - ok >= 1.5:
                return True
        else:
            ok = None
        time.sleep(0.4)
    try:                                 # Bild fuer die Fehlersuche ablegen
        save_png(os.path.join(HERE, "bench_fehler.png"), g.capture(), None, 3)
    except Exception:
        pass
    raise SystemExit("Hauptmenue nicht erkannt (Zeit abgelaufen). Bild: sh2_tools\\bench_fehler.png")


def goto_test_map(g, log=print):
    if not g.focus():
        raise SystemExit("Spielfenster laesst sich nicht in den Vordergrund holen.")
    log("  warte auf das Hauptmenue ...")
    wait_main_menu(g, log)
    for x, y, wait, what in MENU_PATH:
        log("  Klick: " + what)
        g.click(x, y)
        time.sleep(wait)
    log("  warte auf das Laden der Karte ...")
    t0 = time.time()
    while time.time() - t0 < 90:
        if not P.find_pid():
            raise SystemExit("Das Spiel hat sich beim Laden beendet.")
        if g.in_match():
            break
        time.sleep(0.5)
    else:
        raise SystemExit("Die Partie ist nicht gestartet (Menueweg passt nicht?).")
    time.sleep(3.0)
    return True


# Bedienleiste unten (Referenz 3840x2160)
STOCKPILE_ICON = (744, 1948)
PROMPT_BOX = (680, 1765, 1180, 1805)          # weisse Schrift "Platziert Euer Vorratslager"
MINIMAP = (116, 1740, 524, 2144)
STOCKPILE_SPOTS = [(1200, 1560), (1000, 1640), (1350, 1650), (800, 1560), (1500, 1700)]


def count_pixels(g, cap, box, test):
    x0, y0 = g.xy(box[0], box[1])
    x1, y1 = g.xy(box[2], box[3])
    w, h, data = cap
    n = 0
    for y in range(y0, y1):
        row = data[(y * w + x0) * 4:(y * w + x1) * 4]
        for i in range(0, len(row), 4):
            if test(row[i + 2], row[i + 1], row[i]):
                n += 1
    return n


def place_stockpile(g, log=print):
    """Partiebeginn: 'Platziert Euer Vorratslager' - Symbol waehlen, auf freie Wiese setzen."""
    white = lambda r, gr, b: r > 215 and gr > 215 and b > 215
    before = count_pixels(g, g.capture(), PROMPT_BOX, white)
    if before < 150:
        log("  kein Vorratslager-Hinweis zu sehen (schon platziert?)")
        return True
    for x, y in STOCKPILE_SPOTS:
        g.click(*STOCKPILE_ICON)
        time.sleep(0.5)
        g.click(x, y)
        time.sleep(1.5)
        g.move(1900, 900)
        time.sleep(0.3)
        now = count_pixels(g, g.capture(), PROMPT_BOX, white)
        if now < before * 0.3:
            log("  Vorratslager platziert bei (%d, %d)" % (x, y))
            return True
    raise SystemExit("Vorratslager liess sich nicht platzieren.")


def center_on_army(g, log=print):
    """Klickt auf der Minikarte in den Schwerpunkt der roten Truppen-Punkte."""
    x0, y0 = g.xy(MINIMAP[0], MINIMAP[1])
    x1, y1 = g.xy(MINIMAP[2], MINIMAP[3])
    for attempt in range(5):
        # Das Fensterbild ist nur brauchbar, wenn das Spiel im Vordergrund ist.
        if not g.front() and not g.focus():
            raise Lost()
        time.sleep(0.6)
        w, h, data = g.capture()
        sx = sy = n = 0
        for y in range(y0, y1):
            row = data[(y * w + x0) * 4:(y * w + x1) * 4]
            for i in range(0, len(row), 4):
                if row[i + 2] > 200 and row[i + 1] < 50 and row[i] < 50:
                    sx += x0 + i // 4
                    sy += y
                    n += 1
        if n >= 50:
            break
        time.sleep(1.0)
    if n < 50:
        raise SystemExit("Keine Truppen auf der Minikarte gefunden.")
    cx, cy = sx / n, sy / n
    rx, ry = cx * REF_W / g.w, cy * REF_H / g.h
    log("  Armee auf der Minikarte: %d rote Pixel, Schwerpunkt (%d, %d)" % (n, rx, ry))
    g.click(rx, ry)
    time.sleep(0.8)
    g.move(1900, 900)
    time.sleep(0.5)
    return True


def army_pixels(g):
    """Zahl der roten Truppen-Punkte auf der Minikarte (die Testkarte zeigt etwa 21.000)."""
    red = lambda r, gr, b: r > 200 and gr < 50 and b < 50
    best = 0
    for attempt in range(4):
        if not g.front() and not g.focus():
            raise Lost()
        time.sleep(0.6)
        best = max(best, count_pixels(g, g.capture(), MINIMAP, red))
        if best >= 5000:
            break
        time.sleep(1.0)
    return best


def scene(g, log=print):
    """Stellt die Testszene her: Partie laden (falls noetig), Vorratslager, Kamera auf die Armee.
    Erkennt die Testkarte an der grossen roten Armee auf der Minikarte; ist eine andere Karte
    geladen (die Kartenliste war dann anders sortiert), wird das Spiel neu gestartet.
    Gibt das (evtl. neu gestartete) Spiel zurueck."""
    for attempt in range(3):
        if not g.in_match():
            goto_test_map(g, log)
        elif not g.focus():
            raise Lost()
        n = army_pixels(g)
        if n >= 5000:
            place_stockpile(g, log)
            center_on_army(g, log)
            return g
        log("  falsche Karte geladen (%d rote Punkte auf der Minikarte) - Spiel wird neu gestartet" % n)
        g = start_game(restart=True)
    raise SystemExit("Die Testkarte liess sich nicht laden (dreimal die falsche Karte).")


def bench(g, seconds, shots=None, log=print):
    """Laedt die DLL, prueft die Posen-Gruppe und misst alle Gruppen in der stehenden Testszene."""
    import sh2_perf as S
    if not S.inject(g.pid):
        raise SystemExit("Haken konnte nicht gesetzt werden.")
    c = S.open_ctl()
    m = S.Game()
    log("Fassung %d, verfuegbar: %s, Arbeiter: %d" % (c.version, S.names(c.available), c.workers))

    def switch(mask, wait=25):
        c.request = mask
        t = time.time()
        while c.applied != mask and time.time() - t < wait:
            if not m.alive():
                raise SystemExit("Spiel nicht mehr da beim Umschalten auf " + S.names(mask))
            time.sleep(0.05)
        return c.applied == mask

    def shot(name):
        if shots and g.front():
            save_png("%s_%s.png" % (shots, name), g.capture(), None, 3)

    def run(name, mask, tag=None):
        if not g.front() and not g.focus():
            raise Lost()
        if not switch(mask):
            log("%-34s nicht aktiv geworden (aktiv: %s, Fehler %d)" % (name, S.names(c.applied), c.last_error))
            return None
        time.sleep(2.0)
        r = S.measure(m, seconds)
        for _ in range(2):
            if r is None or r["gestoert"] <= 5:
                break
            # Fenster war nicht durchgehend vorn: Kamera neu setzen und die Phase wiederholen
            log("      (Messung gestoert - wird wiederholt)")
            if not g.focus():
                raise Lost()
            center_on_army(g, lambda t: None)
            time.sleep(2.0)
            r = S.measure(m, seconds)
        if r is None:
            raise SystemExit("Spiel nicht mehr da bei: " + name)
        log("%-34s %6.1f %8.1f %7d %7.1f %6.1f%s" % (
            name, r["fps"], r["frame"], r["p95"], r["tick"], r["tpf"],
            "  (zeitweise nicht im Vordergrund)" if r["gestoert"] > 5 else ""))
        if mask & 2:
            log("      pro Bild: %d Figuren, Verformung %d parallel/%d seriell, Posen %d im Hintergrund/%d sofort,"
                " %d Matrizen nachgetragen, %d Abgleiche" % (
                    c.sort_n, c.jobs_frame, c.sync_frame, c.pose_frame, c.pose_serial, c.pose_fix, c.pose_sync))
        if tag:
            shot(tag)
        return r

    log("%-34s %6s %8s %7s %7s %6s" % ("Einstellung", "FPS", "Bild ms", "95% ms", "Tick ms", "T/Bild"))
    res = {}
    res["orig"] = run("Original", 0x000, "original")
    base = 0x003 | (0x008 if c.available & 0x008 else 0)
    res["base"] = run("Sortierung + Verformung + Index", base)
    pose_ok = False
    if c.available & 0x004:
        v0, b0 = c.pose_verify, c.pose_bad
        if switch(base | 0x204):
            time.sleep(8.0)
            if not m.alive():
                raise SystemExit("Spiel nicht mehr da im Pruefmodus Posen.")
            nv, nb = c.pose_verify - v0, c.pose_bad - b0
            log("Pruefmodus Posen: %d Posen mit dem Original nachgerechnet, %d Abweichungen; pro Bild %d im"
                " Hintergrund, %d sofort, %d Matrizen nachgetragen, %d verlorene Marken" % (
                    nv, nb, c.pose_frame, c.pose_serial, c.pose_fix, c.pose_fix_lost))
            pose_ok = nb == 0 and nv > 0 and c.pose_fix_lost == 0 and c.last_error < 200
            shot("pruefung")
        else:
            log("Posen-Gruppe nicht aktiv geworden (aktiv: %s, Fehler %d)" % (S.names(c.applied), c.last_error))
        if not pose_ok:
            log("  -> Posen im Hintergrund NICHT in Ordnung, bleiben aus.")
    best = base | (0x004 if pose_ok else 0)
    if pose_ok:
        res["pose"] = run("  + Posen im Hintergrund", best, "posen")
    if c.available & 0x010:
        b0 = c.fx_bad
        if switch(best | 0x010 | 0x4000):
            time.sleep(5.0)
            if not m.alive():
                raise SystemExit("Spiel nicht mehr da im Pruefmodus Shader-Matrizen.")
            fx_ok = c.fx_bad == b0 and c.fx_fast > 0
            log("Pruefmodus Shader-Matrizen: pro Bild %d direkt, %d auf dem Originalweg, %d Abweichungen" % (
                c.fx_fast, c.fx_slow, c.fx_bad - b0))
            shot("fx")
            if fx_ok:
                best |= 0x010
                res["fx"] = run("  + Shader-Matrizen direkt", best)
            else:
                log("  -> Shader-Matrizen direkt NICHT in Ordnung oder ohne Wirkung, bleibt aus.")
        else:
            log("fx nicht aktiv geworden (aktiv: %s, Fehler %d)" % (S.names(c.applied), c.last_error))
    res["orig2"] = run("Original (Gegenprobe)", 0x000)
    res["best2"] = run("alles Verfuegbare (2. Durchgang)", best)
    switch(best)
    log("Am Ende eingeschaltet: %s | aktiv: %s | Fehlercode %d" % (S.names(best), S.names(c.applied), c.last_error))
    return res


def diag(g, seconds, log=print):
    """Fehlersuche: Pruefmodus Posen in drei Betriebsarten, mit Einzelheiten zu den Abweichungen."""
    import sh2_perf as S
    if not S.inject(g.pid):
        raise SystemExit("Haken konnte nicht gesetzt werden.")
    c = S.open_ctl()
    m = S.Game()
    log("Fassung %d, verfuegbar: %s, Arbeiter: %d" % (c.version, S.names(c.available), c.workers))
    base = 0x003 | (0x008 if c.available & 0x008 else 0)
    names = ("Knoten im Auftrag", "abweichender Knoten", "was (1 Welt, 2 Verbund, 4 Detailstufe)",
             "erste abweichende Zahl", "Wert Hintergrund", "Wert Original", "abweichende Zahlen",
             "Knochen am Eltern-Modell", "mit Grundstellung", "flag", "lod", "Knochen", "Original wiederholbar",
             "Eltern-Knoten", "Knochen Wurzel", "Bild")
    for title, extra in (("alle Arbeiter", 0), ("nur Haupt-Thread (ohne Parallelitaet)", 0x400),
                         ("nur ein Arbeiter", 0x800)):
        if not g.front() and not g.focus():
            raise Lost()
        c.request = base
        time.sleep(1.0)
        c.vrec_n = 0
        v0, b0, t0, s0, y0 = c.pose_verify, c.pose_bad, c.pose_total, c.pose_serial_total, c.pose_sync_total
        c.request = base | 0x004 | 0x200 | 0x1000 | extra
        time.sleep(seconds)
        if not m.alive():
            raise SystemExit("Spiel nicht mehr da bei: " + title)
        active = c.applied
        c.request = base
        time.sleep(0.5)
        log("%-38s aktiv %s: %d Posen im Hintergrund, %d sofort, %d Abgleiche; %d nachgerechnet, %d Abweichungen, Fehler %d" % (
            title, S.names(active), c.pose_total - t0, c.pose_serial_total - s0, c.pose_sync_total - y0,
            c.pose_verify - v0, c.pose_bad - b0, c.last_error))
        if c.exc_n:
            S.crash_report(c, log)
        for r in range(min(c.vrec_n, 8)):
            v = list(c.vrec[r])
            log("    Abweichung %d: " % (r + 1) + "; ".join(
                "%s=%s" % (names[i], ("%08X" % (v[i] & 0xFFFFFFFF)) if i in (4, 5) else v[i]) for i in range(16)))
    # Statistik: wie oft ist eine Pose bitgleich zu einer frueheren?
    if c.pose_bad == 0 and not c.exc_n:
        c.request = base | 0x004 | 0x2000
        time.sleep(1.5)
        a = (c.st_total, c.st_repeat, c.st_repeat_same, c.st_prev, c.st_prev_same, c.frames)
        time.sleep(seconds)
        b = (c.st_total, c.st_repeat, c.st_repeat_same, c.st_prev, c.st_prev_same, c.frames)
        c.request = base
        time.sleep(0.5)
        tot, rp, rps, pv, pvs, fr = (y - x for x, y in zip(a, b))
        log("Statistik ueber %d Bilder: %d Posen gerechnet (%.0f pro Bild)" % (fr, tot, tot / max(fr, 1)))
        log("    selbes Modell bei gleicher Spielzeit nochmals gerechnet: %d (%.1f %%), davon bitgleich: %d (%.1f %%)" % (
            rp, 100.0 * rp / max(tot, 1), rps, 100.0 * rps / max(rp, 1)))
        log("    gegenueber der vorigen Spielzeit: %d verglichen, davon bitgleich (Figur voellig unveraendert): %d (%.1f %%)" % (
            pv, pvs, 100.0 * pvs / max(pv, 1)))
    return c


def death_report(g, log=print):
    """Nach einem unerwarteten Ende des Spiels: Rueckgabecode und aufgezeichnete Ausnahmen."""
    import sh2_perf as S
    code = W.DWORD()
    k32 = C.WinDLL("kernel32")
    k32.GetExitCodeProcess.argtypes = (C.c_void_p, C.POINTER(W.DWORD))
    if k32.GetExitCodeProcess(g.hp, C.byref(code)):
        log("  Rueckgabecode des Spiels: %08X" % code.value)
    c = S.open_ctl()
    if c:
        S.crash_report(c, log)


def seq(g, masks, seconds, log=print):
    """Misst eine Folge von Einstellungen nacheinander (ohne Pruefmodus) und mittelt je Einstellung."""
    import sh2_perf as S
    if not S.inject(g.pid):
        raise SystemExit("Haken konnte nicht gesetzt werden.")
    c = S.open_ctl()
    m = S.Game()
    log("Fassung %d (%s), verfuegbar: %s" % (c.version, os.path.basename(S.DLL), S.names(c.available)))
    log("%-34s %6s %8s %7s %7s %6s" % ("Einstellung", "FPS", "Bild ms", "95% ms", "Tick ms", "T/Bild"))
    got = {}
    for mask in masks:
        if not g.front() and not g.focus():
            raise Lost()
        c.request = mask
        t = time.time()
        while c.applied != mask and time.time() - t < 25:
            if not m.alive():
                raise SystemExit("Spiel nicht mehr da beim Umschalten auf " + S.names(mask))
            time.sleep(0.05)
        if c.applied != mask:
            log("%-34s nicht aktiv geworden (aktiv: %s)" % (S.names(mask), S.names(c.applied)))
            continue
        time.sleep(2.0)
        r = S.measure(m, seconds)
        for _ in range(2):
            if r is None or r["gestoert"] <= 5:
                break
            if not g.focus():
                raise Lost()
            center_on_army(g, lambda t: None)
            time.sleep(2.0)
            r = S.measure(m, seconds)
        if r is None:
            raise SystemExit("Spiel nicht mehr da bei: " + S.names(mask))
        log("%-34s %6.1f %8.1f %7d %7.1f %6.1f%s" % (
            S.names(mask), r["fps"], r["frame"], r["p95"], r["tick"], r["tpf"],
            "  (gestoert)" if r["gestoert"] > 5 else ""))
        got.setdefault(mask, []).append(r["frame"])
    log("Mittel je Einstellung:")
    for mask, v in got.items():
        avg = sum(v) / len(v)
        log("   %-34s %5.1f ms = %4.1f FPS  (%d Messungen, %.1f bis %.1f ms)" % (
            S.names(mask), avg, 1000.0 / avg, len(v), min(v), max(v)))
    log("Arbeiter: %d | Pruefzaehler: Verformung/Indizes %d nachgerechnet, %d Abweichungen; Posen %d Abweichungen;"
        " Shader-Matrizen %d Abweichungen; Zielsuche %d Felder geprueft, %d Abweichungen;"
        " Vertex-Puffer %d KB; Stapel-Sperren im letzten Bild %d; Fehlercode %d" % (
            c.workers, c.verify_jobs, c.verify_bad, c.pose_bad, c.fx_bad, c.scan_checked, c.scan_bad,
            c.batch_vb // 1024, c.locks_frame, c.last_error))
    if c.exc_n:
        S.crash_report(c, log)
    return got


def quit_game(log=print):
    pid = P.find_pid()
    if pid:
        subprocess.run(["taskkill", "/F", "/PID", str(pid)], capture_output=True)
        log("Spiel beendet.")


def main():
    args = sys.argv[1:]
    cmd = args[0] if args else "help"
    if cmd == "prepare":
        g = start_game(restart="--restart" in args)
        print("Spiel laeuft (PID %d), Fenster %dx%d" % (g.pid, g.w, g.h), flush=True)
        try:
            g = scene(g)
        except Lost:
            raise SystemExit("ABBRUCH: Spielfenster nicht mehr im Vordergrund (jemand hat geklickt?).")
        print("Partie laeuft, Kamera steht auf der Armee.")
    elif cmd == "diag":
        nums = [a for a in args[1:] if a.replace(".", "", 1).isdigit()]
        g = start_game(restart="--restart" in args)
        log = lambda t: print(t, flush=True)
        log("Spiel laeuft (PID %d), Fenster %dx%d" % (g.pid, g.w, g.h))
        try:
            g = scene(g, log)
            time.sleep(3.0)
            diag(g, float(nums[0]) if nums else 6.0, log)
        except Lost:
            raise SystemExit("ABBRUCH: Spielfenster nicht mehr im Vordergrund (jemand hat geklickt?).")
        except SystemExit as e:
            log(str(e))
            death_report(g, log)
            raise SystemExit(1)
        if "--keep" in args:
            log("Spiel bleibt offen (--keep).")
        else:
            quit_game(log)
    elif cmd == "seq":
        # Beispiel: sh2_bench.py seq 0x0 0xF 0x1F 0xF 0x1F --sec=8
        masks = [int(a, 16) for a in args[1:] if a.lower().startswith("0x")]
        sec = float(next((a[6:] for a in args if a.startswith("--sec=")), "8"))
        g = start_game(restart="--restart" in args)
        log = lambda t: print(t, flush=True)
        log("Spiel laeuft (PID %d), Fenster %dx%d" % (g.pid, g.w, g.h))
        try:
            g = scene(g, log)
            time.sleep(3.0)
            seq(g, masks, sec, log)
        except Lost:
            u32.IsHungAppWindow.argtypes = (W.HWND,)
            if P.find_pid() and u32.IsHungAppWindow(g.hwnd):
                raise SystemExit("ABBRUCH: Das Spiel reagiert nicht mehr (Fenster haengt).")
            raise SystemExit("ABBRUCH: Spielfenster nicht mehr im Vordergrund (jemand hat geklickt?).")
        except SystemExit as e:
            log(str(e))
            death_report(g, log)
            raise SystemExit(1)
        if "--keep" in args:
            log("Spiel bleibt offen (--keep).")
        else:
            quit_game(log)
    elif cmd == "run":
        shots = args[args.index("--shots") + 1] if "--shots" in args else None
        nums = [a for a in args[1:] if a.replace(".", "", 1).isdigit()]
        seconds = float(nums[0]) if nums else 10.0
        keep = "--keep" in args
        g = start_game(restart="--restart" in args)
        log = lambda t: print(t, flush=True)
        log("Spiel laeuft (PID %d), Fenster %dx%d" % (g.pid, g.w, g.h))
        try:
            g = scene(g, log)
            time.sleep(3.0)
            bench(g, seconds, shots, log)
        except Lost:
            # Nach einem Abbruch bleibt das Spiel offen: dann sitzt jemand am Rechner.
            raise SystemExit("ABBRUCH: Spielfenster nicht mehr im Vordergrund (jemand hat geklickt?).")
        except SystemExit as e:
            log(str(e))
            death_report(g, log)
            raise SystemExit(1)
        if keep:
            log("Spiel bleibt offen (--keep).")
        else:
            quit_game(log)
    elif cmd == "do":
        # Bedienfolge im laufenden Spiel, Koordinaten fuer 3840x2160:
        #   c:x,y Klick   r:x,y Rechtsklick   m:x,y Maus bewegen   w:sek warten   s:datei.png Bild (1/3)   k:vk Taste
        pid = P.find_pid()
        if not pid:
            raise SystemExit("Spiel laeuft nicht.")
        g = Game(pid)
        g.attach_window(5)
        if not g.focus():
            raise SystemExit("Spielfenster nicht im Vordergrund.")
        time.sleep(0.3)
        try:
            for a in args[1:]:
                kind, _, val = a.partition(":")
                if kind in ("c", "r", "m"):
                    x, y = (float(v) for v in val.split(","))
                    if kind == "m":
                        g.move(x, y)
                    else:
                        g.click(x, y, right=(kind == "r"))
                elif kind == "w":
                    time.sleep(float(val))
                elif kind == "k":
                    g.key(int(val, 0))
                elif kind == "s":
                    print("Bild %dx%d" % save_png(val, g.capture(), None, 3), val)
                if not P.find_pid():
                    raise SystemExit("Das Spiel hat sich beendet (nach Schritt %s)." % a)
        except Lost:
            raise SystemExit("ABBRUCH: Spielfenster nicht mehr im Vordergrund.")
    elif cmd == "shot":
        pid = P.find_pid()
        if not pid:
            raise SystemExit("Spiel laeuft nicht.")
        g = Game(pid)
        g.attach_window(5)
        if not g.focus():
            raise SystemExit("Spielfenster nicht im Vordergrund.")
        time.sleep(0.4)
        nums = [int(a) for a in args[2:]]
        region = tuple(nums[:4]) if len(nums) >= 4 else None
        div = nums[4] if len(nums) >= 5 else (nums[0] if len(nums) == 1 else 3)
        print("Bild %dx%d" % save_png(args[1], g.capture(), region, div))
    elif cmd == "quit":
        quit_game()
    else:
        print(__doc__)


if __name__ == "__main__":
    main()
