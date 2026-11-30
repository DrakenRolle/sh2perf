/*
 * sh2perf.dll - Verbesserungen fuer Stronghold 2 (Steam Edition 1.5.0.0), 32 Bit.
 *
 * WAS DAS IST
 *   Eine Bibliothek, die in das laufende Spiel geladen wird (sh2_perf.py) und
 *   dort einzelne Stellen des Spielcodes IM ARBEITSSPEICHER umleitet. Die
 *   Dateien des Spiels auf der Platte bleiben unberuehrt; nach einem Neustart
 *   ohne diese Bibliothek ist alles wieder im Originalzustand.
 *
 * GRUPPEN
 *   Jeder Eingriff gehoert zu einer Gruppe. Jede Gruppe laesst sich im
 *   laufenden Spiel einzeln ein- und ausschalten (Bitmaske im Steuerblock).
 *
 *   Mehr Bilder pro Sekunde, ohne das Bild oder das Spielgeschehen zu aendern:
 *     Bit 0  SORT    Sichtbare Figuren einmal pro Bild sortieren statt bei jeder
 *                    Figur neu einzusortieren (Original: 0x4F4420).
 *     Bit 1  DEFORM  Die Verformung der Figuren-Modelle (GrannyDeformVertices)
 *                    laeuft auf Arbeiter-Threads. Der Vertex-Puffer bleibt pro
 *                    Stapel gesperrt und wird erst vor dem Zeichnen freigegeben.
 *                    granny2.dll (2006) legt Zwischenwerte in festen globalen
 *                    Variablen ab und ist deshalb nicht thread-sicher. Jeder
 *                    Arbeiter benutzt darum eine eigene geladene Kopie der
 *                    Bibliothek (granny_wN.dll): derselbe Code, eigene Globals.
 *                    Die Bibliothek ruft ausserdem Funktionen ueber Zeiger auf,
 *                    die in den gemeinsamen Animationsdaten stehen und deshalb
 *                    ins Original zeigen; in jeder Kopie werden diese Aufrufe so
 *                    geaendert, dass sie in der Kopie bleiben (patch_granny_copy).
 *     Bit 2  POSE    Die Posen-Berechnung (Animation abtasten) laeuft im
 *                    Hintergrund auf den Arbeitern, waehrend der Haupt-Thread
 *                    schon die naechsten Figuren einreiht. Braucht DEFORM.
 *     Bit 3  IBLOCK  Index-Puffer pro Stapel einmal sperren statt pro Figur.
 *                    Braucht DEFORM.
 *     Bit 4  FX      Matrizen der starren Meshes direkt am aktiven Effekt setzen
 *                    (spart die Suche von D3DX in der Liste aller Effekte).
 *     Bit 5  IDX     Dreiecks-Indizes auf den Arbeitern kopieren. Gemessen
 *                    langsamer, deshalb nicht voreingestellt.
 *     Bit 6  BATCH   Groessere Vertex-/Index-Puffer (groessere Zeichenstapel).
 *                    Gemessen langsamer, deshalb nicht voreingestellt.
 *
 *   Fehlerbehebung:
 *     Bit 17 EDGE    Absturzschutz: Feldnummern ausserhalb der Karte (z. B. Turm
 *                    am oberen Kartenrand) gelten als "nicht baubar".
 *
 *   Eingriffe in die Spiellogik (Mehrspieler: nur, wenn ALLE Mitspieler sie nutzen):
 *     Bit 7  SCAN    Zielsuche der Fernkaempfer ueberspringt Rasterfelder, in
 *                    denen kein Feind steht.
 *     Bit 16 FBAUTO  Feuerballisten menschlicher Spieler suchen sich selbst ein
 *                    Ziel (wie die des Computergegners und die Turmballisten).
 *
 *   Pruefmodi (langsam; rechnen das Ergebnis mit dem Originalweg nach und
 *   vergleichen Bit fuer Bit; bei einer Abweichung schaltet sich die Gruppe ab):
 *     Bit 8  VERIFY  prueft DEFORM        Bit 9  VPOSE   prueft POSE
 *     Bit 14 VFX     prueft FX            Bit 15 VSCAN   prueft SCAN
 *
 *   Testschalter fuer die Fehlersuche: Bit 10 PMAIN, 11 PONE, 12 KEEP, 13 PSTAT.
 *
 * WIE EIN EINGRIFF AUSSIEHT
 *   Jede geaenderte Stelle ist ein Eintrag vom Typ "Patch": Adresse, die
 *   erwarteten Originalbytes und die Ersatzbytes (meist ein "call" oder "jmp"
 *   auf eine Funktion dieser Datei). Alle Eintraege baut build_patches() auf.
 *   Sicherungen:
 *     - Vor dem Einschalten wird geprueft, ob an der Stelle genau die
 *       erwarteten Originalbytes stehen. Passt etwas nicht (andere Spielversion),
 *       bleibt die Gruppe aus und das Spiel laeuft unveraendert.
 *     - Geschaltet wird nur vom Haupt-Thread des Spiels an einer festen,
 *       ungefaehrlichen Stelle: einmal pro Bild in frame_hook().
 *     - Ausschalten schreibt die Originalbytes zurueck.
 *   Adressen: Alle Adressen in dieser Datei sind die der unveraenderten EXE mit
 *   Basis 0x400000. Windows laedt die EXE oft an eine andere Adresse; das Makro
 *   P(adresse) rechnet auf die tatsaechliche Ladeadresse um.
 *
 * THREADS
 *   Haupt-Thread des Spiels: Simulation und Zeichnen; nur er aendert Spielcode,
 *                            legt Auftraege an und spricht mit Direct3D.
 *   Arbeiter (bis zu 8):     rechnen Auftraege (Verformung, Posen), sonst nichts.
 *   Steuer-Thread:           control_main(); richtet alles ein und reicht danach
 *                            nur noch die gewuenschten Gruppen weiter.
 *
 * AUFBAU DIESER DATEI (in dieser Reihenfolge)
 *   Steuerblock   gemeinsamer Speicher mit sh2_perf.py: Wuensche, Zaehler, Fehler
 *   Adressen      alle benutzten Stellen des Spiels
 *   Hilfen        Patch-Tabelle, Code schreiben
 *   SORT          Sortierung der sichtbaren Figuren
 *   Arbeiter      Auftrags-Ringe, Arbeiter-Threads, Kopien von granny2.dll
 *   DEFORM        gehaltene Puffer-Sperren, Verformung als Auftrag
 *   POSE          Posen als Auftrag, Marken fuer starre Anhaenge, Pruefmodus
 *   FX            Shader-Matrizen direkt am aktiven Effekt
 *   BATCH, SCAN, FBAUTO, EDGE
 *   Schalten      Gruppen ein/aus (apply_groups), frame_hook
 *   Diagnose      Aufzeichnung von Abstuerzen
 *   Start         build_patches, control_main, DllMain
 *
 * BEGRIFFE
 *   Figur        eine sichtbare Einheit oder ein Tier (im Code des Spiels "actor")
 *   Pose         Stellung aller Knochen eines Modells zu einem Zeitpunkt
 *   Verformung   aus Pose und Grundmodell die Eckpunkte berechnen ("skinning")
 *   starres Mesh Teil ohne Knochen-Verformung (Waffe, Schild, Gebaeudeteil)
 *   Stapel       mehrere Figuren, die mit einem Zeichenaufruf gezeichnet werden
 *   Detailstufe  LOD: einfacheres Modell fuer weit entfernte Figuren
 *   Durchlauf    ein Leeren der Render-Warteschlange (0x76B210 bzw. 0x76B8D0)
 *
 * FEHLERCODES (Steuerblock: last_error)
 *   1        Stelle fuer frame_hook hat nicht die erwarteten Bytes (andere Version)
 *   2        frame_hook liess sich nicht setzen
 *   101-110  Gruppe liess sich nicht schalten: 101 SORT, 102 DEFORM, 103 POSE,
 *            104 IBLOCK, 105 FX, 106 IDX, 108 SCAN, 109 FBAUTO, 110 EDGE
 *   107      BATCH: neuer Puffer konnte nicht angelegt werden
 *   200+x    ein Pruefmodus hat eine Abweichung gefunden; x = Bitwert der Gruppe,
 *            die sich deshalb abgeschaltet hat (202 DEFORM, 204 POSE, 328 SCAN)
 *
 * BAUEN (siehe auch build.bat)
 *   zig cc -target x86-windows-gnu -O2 -msse2 -mstackrealign -Wall -Wextra \
 *          -shared -o sh2perf_vN.dll sh2perf.c
 *
 * Ausfuehrliche Beschreibung mit allen Adressen: sh2_tools\TECHNIK.md
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <tlhelp32.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include <xmmintrin.h>

#define G_SORT   0x001
#define G_DEFORM 0x002
#define G_POSE   0x004
#define G_IBLOCK 0x008
#define G_FX     0x010
#define G_IDX    0x020
#define G_BATCH  0x040
#define G_SCAN   0x080
#define G_FBAUTO 0x10000          /* Feuerballisten greifen von selbst an (Spiellogik!) */
#define G_EDGE   0x20000          /* Absturzschutz am Kartenrand */
#define G_VSCAN  0x8000           /* Pruefmodus SCAN: uebersprungene Felder trotzdem durchgehen */
#define G_VFX    0x4000           /* Pruefmodus FX: jeden gesetzten Wert ueber den Haupt-Effekt zuruecklesen */
#define G_VERIFY 0x100            /* Pruefmodus Verformung (langsam) */
#define G_VPOSE  0x200            /* Pruefmodus Posen (Stichprobe) */
#define G_PMAIN  0x400            /* Test: Posen-Auftraege rechnet nur der Haupt-Thread (beim Abschliessen) */
#define G_PONE   0x800            /* Test: Posen-Auftraege rechnet nur EIN Arbeiter */
#define G_KEEP   0x1000           /* Test: Pruefmodus Posen schaltet bei Abweichung nicht ab */
#define G_PSTAT  0x2000           /* Test: zaehlen, wie oft eine Pose bitgleich zur vorigen ist */
#define G_TESTS  (G_PMAIN | G_PONE | G_KEEP | G_PSTAT)
#define G_CHECKS (G_VERIFY | G_VPOSE)
#define G_NEEDS_DEFORM (G_POSE | G_IBLOCK | G_IDX | G_CHECKS)

/* ---------------------------------------------------------------- Steuerblock */
/* Gemeinsamer Speicher "Local\SH2PerfCtl" (4096 Bytes). sh2_perf.py schreibt
 * nur das Feld "request"; alles andere schreibt diese Bibliothek, und das
 * Skript liest es fuer "status". Die Reihenfolge der Felder muss zu
 * _CTL_FIELDS in sh2_perf.py passen. "letztes Bild" = Zaehler des zuletzt
 * fertig gezeichneten Bildes. */
typedef struct {
    uint32_t magic;               /* 'SH2P' */
    uint32_t version;
    volatile LONG request;        /* gewuenschte Gruppen (von aussen gesetzt) */
    volatile LONG applied;        /* tatsaechlich aktive Gruppen */
    volatile LONG available;      /* Gruppen, deren Originalbytes passen */
    volatile LONG workers;        /* Anzahl Arbeiter-Threads */
    volatile LONG frames;         /* Bilder seit dem Laden */
    volatile LONG sort_n;         /* Eintraege der letzten Sortierung */
    volatile LONG sort_skipped;   /* Sortierung uebersprungen (Listen ungleich lang) */
    volatile LONG jobs_frame;     /* Verformungs-Auftraege im letzten Bild */
    volatile LONG sync_frame;     /* davon seriell (Rueckfall) */
    volatile LONG passes_frame;   /* Durchlaeufe von 0x76B210 im letzten Bild */
    volatile LONG locks_frame;    /* echte Vertex-Puffer-Sperren im letzten Bild */
    volatile LONG verify_bad;     /* Abweichungen Verformung (muss 0 bleiben) */
    volatile LONG verify_jobs;    /* im Pruefmodus verglichene Verformungen */
    volatile LONG vb_size;        /* Groesse des dynamischen Vertex-Puffers */
    volatile LONG last_error;     /* letzter Fehlercode (0 = keiner) */
    volatile LONG hook_installed;
    volatile LONG workers_wanted; /* Index-Kopien auf den Arbeitern im letzten Bild (Gruppe IDX; Feldname historisch) */
    volatile LONG pose_frame;     /* Posen parallel im letzten Bild */
    volatile LONG pose_serial;    /* Posen seriell belassen (Konflikt) im letzten Bild */
    volatile LONG pose_verify;    /* im Pruefmodus verglichene Posen */
    volatile LONG pose_bad;       /* Abweichungen Posen (muss 0 bleiben) */
    volatile LONG ib_locks_frame; /* echte Index-Puffer-Sperren im letzten Bild */
    volatile LONG pose_sync;      /* erzwungene Abgleiche (Modell doppelt angefasst) im letzten Bild */
    volatile LONG pose_fix;       /* nachgetragene Matrizen starrer Teile im letzten Bild */
    volatile LONG pose_fix_lost;  /* Marken ohne Eintrag (muss 0 bleiben) */
    volatile LONG pose_total;     /* Posen im Hintergrund seit dem Laden */
    volatile LONG pose_serial_total;
    volatile LONG pose_sync_total;
    volatile LONG vrec_n;         /* Anzahl aufgezeichneter Abweichungen */
    volatile LONG vrec[8][16];    /* Einzelheiten der ersten 8 Abweichungen */
    volatile LONG exc_n;          /* Anzahl aufgezeichneter Ausnahmen (Absturz-Diagnose) */
    volatile LONG exc[4][40];     /* die letzten 4: Code, Adresse, Register, Stapel */
    volatile LONG bases[28];      /* Ladeadressen: EXE, granny2, diese DLL, Groesse granny2, Kopien 0..23 */
    volatile LONG st_total;       /* Statistik G_PSTAT: untersuchte Posen */
    volatile LONG st_repeat;      /* ... davon: selbes Modell, selbe Spielzeit schon einmal gerechnet */
    volatile LONG st_repeat_same; /* ... und Ergebnis bitgleich */
    volatile LONG st_prev;        /* ... Modell war zur vorigen Spielzeit schon dabei */
    volatile LONG st_prev_same;   /* ... und Ergebnis bitgleich zur vorigen Spielzeit */
    volatile LONG fx_fast;        /* Matrizen im letzten Bild direkt am aktiven Effekt gesetzt */
    volatile LONG fx_slow;        /* ... auf dem Originalweg gesetzt */
    volatile LONG fx_bad;         /* Pruefmodus FX: Abweichungen (muss 0 bleiben) */
    volatile LONG scan_skip;      /* Zielsuche: uebersprungene Felder im letzten Bild */
    volatile LONG scan_walk;      /* ... durchgegangene Felder */
    volatile LONG scan_bad;       /* Pruefmodus SCAN: zu Unrecht uebersprungen (muss 0 bleiben) */
    volatile LONG scan_checked;   /* Pruefmodus SCAN: nachgepruefte Felder */
    volatile LONG batch_vb;       /* Groesse des getauschten Vertex-Puffers */
    volatile LONG fb_calls;       /* FBAUTO: Pruefungen fuer Feuerballisten menschlicher Spieler (seit dem Laden) */
    volatile LONG fb_targets;     /* FBAUTO: dabei zugewiesene Ziele */
    volatile LONG edge_hits;      /* EDGE: abgefangene Zugriffe mit Feldnummer ausserhalb der Karte (seit dem Laden) */
} Ctl;

static HINSTANCE g_self;
static Ctl g_local_ctl;
static Ctl *ctl = &g_local_ctl;

/* ---------------------------------------------------------------- Adressen */
/* VA_... = Adresse in der unveraenderten EXE (Basis 0x400000). Der Kommentar
 * nennt jeweils den Originalbefehl an dieser Stelle. Zugriff immer ueber P(). */
static uintptr_t g_base;            /* tatsaechliche Ladeadresse der EXE */
#define P(va) ((uint8_t *)(g_base + ((uint32_t)(va) - 0x400000u)))

#define VA_SORT_JE        0x4F4484u  /* je -> jmp: immer anhaengen */
#define VA_FRAME_CALL     0x40DEC3u  /* call 0x76BD90 nach der Figuren-Schleife */
#define VA_FLUSH_QUEUE    0x76BD90u
#define VA_SKINNED_PASS   0x76B210u
#define VA_ACTOR_MGR      0x11B8CB8u /* +0x1268 Eintraege (8 B), +0x1278 Distanzen (float) */

#define VA_D_LOCK         0x76B704u  /* mov edx,[eax]; mov edx,[edx+2Ch] */
#define VA_D_UNLOCK       0x76B763u  /* mov ecx,[eax]; mov edx,[ecx+30h] */
#define VA_D_COMPOSITE    0x76B73Eu  /* call [GrannyGetWorldPoseComposite4x4Array] */
#define VA_D_DEFORM       0x76B75Au  /* call [GrannyDeformVertices] */
#define VA_D_DRAW1        0x76B6BBu  /* mov eax,[ecx+148h] */
#define VA_D_DRAW2        0x76B81Du  /* mov edx,[eax+148h] */
#define VA_D_PASS1        0x76BE18u  /* call 0x76B210 */
#define VA_D_PASS2        0x76C188u
#define VA_D_PASS3        0x76C451u
#define VA_IAT_COMPOSITE  0x900AF4u
#define VA_IAT_DEFORM     0x900AFCu

#define VA_POSE_UPDATE    0x78E4D0u  /* Modell::PoseBerechnen(matrix, clock, lod, flag) */
#define VA_POSE_SITE      0x796764u  /* call 0x78E4D0 in der Render-Funktion der Figuren */
#define VA_POSE_DETOUR    0x78E61Fu  /* mov eax,[ebx+4Ch]; mov ecx,[eax+0Ch] */
#define VA_POSE_RESUME    0x78E625u
#define VA_POSE_SKIP      0x78E845u  /* Funktionsende (pop edi ...) */
#define VA_MAP_LOOKUP     0x765A10u  /* Knochen-Zuordnung je Detailstufe (std::map) */
#define VA_LOOP_CALL      0x40E453u  /* call 0x40DE40 (Schleife ueber sichtbare Figuren) */
#define VA_ACTOR_LOOP     0x40DE40u
#define VA_RIGID_COMP     0x76C375u  /* call [GrannyGetWorldPoseComposite4x4] beim Einreihen */
#define VA_IAT_COMPOSITE1 0x900AF0u
#define VA_RIGID_PASS     0x76B8D0u
#define VA_R_PASS1        0x76BE1Fu  /* call 0x76B8D0 */
#define VA_R_PASS2        0x76C1A4u
#define VA_R_PASS3        0x76C486u
#define VA_MODEL_RENDER   0x7965E0u
#define VA_RENDER_CALL1   0x4E6061u  /* call 0x7965E0 */
#define VA_RENDER_CALL2   0x5242FCu
#define VA_RENDER_CALL3   0x529B03u
#define VA_RENDERER       0x1152398u /* Objekt mit den Render-Warteschlangen */
#define VA_MIRROR_FLAG    0x107FBE8u /* gespiegeltes Zeichnen: Posen werden sofort gelesen */
#define VA_IAT_MATMUL     0x9004C4u  /* D3DXMatrixMultiply */
#define VA_IAT_MATINV     0x90053Cu  /* D3DXMatrixInverse */
#define VA_FX_CALL        0x76BC96u  /* call 0x76AFD0 in der Zeichenschleife der starren Meshes */
#define VA_FX_FUNC        0x76AFD0u
#define VA_IDX_CALL       0x76B7B7u  /* call 0x76B0A0 beim Zeichnen der verformten Meshes */
#define VA_IDX_FUNC       0x76B0A0u  /* Indizes kopieren: cdecl(dst, src, basis, anzahl) */

#define VA_I_LOCK         0x76B787u  /* mov eax,[ecx+2Ch]; call eax */
#define VA_I_UNLOCK       0x76B7C5u  /* mov eax,[edx+30h]; call eax */

/* Render-Warteschlange in 0x76B210: this+0xC814 = Anzahl, Eintraege je 0x60 B */
#define Q_OFF       0xC814u
#define Q_ITEM      0x60u
#define Q_MAX       512u
#define IT_MODEL    0x14u
#define IT_MATRIX   0x1Cu
#define IT_FLAG     0x5Cu
#define RQ_OFF      0x19028u         /* Warteschlange der starren Meshes, gleicher Aufbau */

/* ---------------------------------------------------------------- Hilfen */
static void put32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4); }

static int write_code(uint8_t *at, const uint8_t *bytes, size_t n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return 1;
}

/* Ein Eingriff: n Bytes an Adresse va. "orig" muss dort stehen, bevor
 * eingeschaltet wird; "patch" steht dort, solange die Gruppe aktiv ist. */
typedef struct {
    uint32_t va;                    /* Adresse (Basis 0x400000, siehe P()) */
    uint8_t n;                      /* Laenge in Bytes */
    uint8_t orig[8];                /* Originalbytes des Spiels */
    uint8_t patch[8];               /* Ersatzbytes */
} Patch;

#define N_DEFORM 9
#define N_POSE   10
#define N_IB     2
static Patch g_sort_patches[1];
static Patch g_deform_patches[N_DEFORM];
static Patch g_pose_patches[N_POSE];
static Patch g_ib_patches[N_IB];
static Patch g_fx_patches[1];
static Patch g_idx_patches[1];
static Patch g_scan_patches[8];
static Patch g_fb_patches[1];
static Patch g_edge_patches[2];
static Patch g_frame_patch;

/* Stehen an allen Stellen die erwarteten Bytes (Original bzw. Ersatz)? */
static int patches_match(const Patch *p, int count, int want_patched)
{
    for (int i = 0; i < count; i++)
        if (memcmp(P(p[i].va), want_patched ? p[i].patch : p[i].orig, p[i].n) != 0)
            return 0;
    return 1;
}

/* Alle Stellen einer Gruppe umschreiben: enable = Ersatzbytes, sonst Original. */
static int patches_write(const Patch *p, int count, int enable)
{
    for (int i = 0; i < count; i++)
        if (!write_code(P(p[i].va), enable ? p[i].patch : p[i].orig, p[i].n))
            return 0;
    return 1;
}

/* ---------------------------------------------------------------- Granny */
/* Funktionen der Animationsbibliothek granny2.dll, die hier direkt aufgerufen
 * werden (Adressen per GetProcAddress in control_main). */
typedef void (__stdcall *fn_deform)(void *deformer, const int *indices, const float *matrices,
                                   int count, const void *src, void *dst);
typedef float *(__stdcall *fn_composite)(void *world_pose);
typedef int (__stdcall *fn_bonecount)(void *world_pose);
typedef void (__stdcall *fn_free_completed)(void *model_instance);
typedef void (__stdcall *fn_set_clock)(void *model_instance, uint32_t clock_bits);
typedef void (__stdcall *fn_sample)(void *model_instance, int bones, const float *offset,
                                    void *local_pose, void *world_pose);
typedef void (__stdcall *fn_build_xf)(const void *transform, float *m4x4);
typedef float *(__stdcall *fn_wp4x4)(void *world_pose, int bone);
typedef uint8_t *(__stdcall *fn_skeleton)(void *model_instance);
typedef float *(__stdcall *fn_matmul)(float *out, const float *a, const float *b);

static fn_deform g_deform;
static fn_composite g_composite;
static fn_bonecount g_bonecount;
static fn_free_completed g_free_completed;
static fn_set_clock g_set_clock;
static fn_sample g_sample;
static fn_build_xf g_build_xf;
static fn_wp4x4 g_wp4x4, g_composite1;
static fn_skeleton g_skeleton;
static fn_matmul g_matmul;

static DWORD g_main_tid;
static volatile LONG g_force_off;   /* Bitmaske: Pruefmodus hat Abweichung gefunden */

/* ================================================================ SORT ====== */
typedef struct { uint32_t key; uint32_t idx; } SortKey;
static SortKey *g_sk, *g_sk_tmp;
static uint8_t *g_perm_tmp;
static uint32_t g_sort_cap;

static int sort_reserve(uint32_t n)
{
    if (n <= g_sort_cap)
        return 1;
    uint32_t cap = n + n / 2 + 1024;
    HANDLE h = GetProcessHeap();
    SortKey *a = HeapAlloc(h, 0, cap * sizeof(SortKey));
    SortKey *b = HeapAlloc(h, 0, cap * sizeof(SortKey));
    uint8_t *c = HeapAlloc(h, 0, cap * 8);
    if (!a || !b || !c)
        return 0;
    if (g_sk) { HeapFree(h, 0, g_sk); HeapFree(h, 0, g_sk_tmp); HeapFree(h, 0, g_perm_tmp); }
    g_sk = a; g_sk_tmp = b; g_perm_tmp = c; g_sort_cap = cap;
    return 1;
}

/* Die Originalfunktion fuegt jede Figur vor dem ersten Eintrag mit KLEINERER
 * Distanz ein: Ergebnis = absteigend sortiert, gleiche Distanzen in
 * Einfuege-Reihenfolge. Das ist genau eine stabile absteigende Sortierung.
 * Die Distanzen sind Quadratsummen (>= 0), daher ordnen ihre Bitmuster wie
 * die Zahlen selbst - der Vergleich braucht keine Gleitkomma-Befehle. */
static void sort_visible_actors(void)
{
    uint8_t *m = P(VA_ACTOR_MGR);
    uint32_t *db = *(uint32_t **)(m + 0x1278), *de = *(uint32_t **)(m + 0x127C);
    uint64_t *eb = *(uint64_t **)(m + 0x1268), *ee = *(uint64_t **)(m + 0x126C);
    uint32_t n = (uint32_t)(de - db);
    ctl->sort_n = (LONG)n;
    if (n < 2)
        return;
    if ((uint32_t)(ee - eb) != n) { InterlockedIncrement(&ctl->sort_skipped); return; }

    uint32_t i, sorted = 1;
    for (i = 1; i < n; i++)
        if (db[i] > db[i - 1]) { sorted = 0; break; }
    if (sorted)
        return;
    if (!sort_reserve(n)) { InterlockedIncrement(&ctl->sort_skipped); return; }

    for (i = 0; i < n; i++) { g_sk[i].key = db[i]; g_sk[i].idx = i; }
    /* stabile Bottom-up-Mergesortierung, absteigend */
    SortKey *src = g_sk, *dst = g_sk_tmp;
    for (uint32_t w = 1; w < n; w *= 2) {
        for (uint32_t lo = 0; lo < n; lo += 2 * w) {
            uint32_t mid = lo + w < n ? lo + w : n;
            uint32_t hi = lo + 2 * w < n ? lo + 2 * w : n;
            uint32_t a = lo, b = mid, o = lo;
            while (a < mid && b < hi)
                dst[o++] = (src[b].key > src[a].key) ? src[b++] : src[a++];
            while (a < mid) dst[o++] = src[a++];
            while (b < hi) dst[o++] = src[b++];
        }
        SortKey *t = src; src = dst; dst = t;
    }
    uint32_t *td = (uint32_t *)g_perm_tmp;
    for (i = 0; i < n; i++) td[i] = src[i].key;
    memcpy(db, td, n * 4);
    uint64_t *te = (uint64_t *)g_perm_tmp;
    for (i = 0; i < n; i++) te[i] = eb[src[i].idx];
    memcpy(eb, te, n * 8);
}

/* ================================================================ Arbeiter == */
#define MAX_JOBS   65536            /* Ringgroesse Verformung (Zweierpotenz) */
#define JOB_MASK   (MAX_JOBS - 1)
#define PT_RING    2048             /* Ringgroesse Posen-Auftraege (Zweierpotenz) */
#define PT_MASK    (PT_RING - 1)
#define PT_NODES   6                /* Modell + Anhaenge je Auftrag */
#define PT_MAXPEND 768              /* mehr offene Auftraege -> erst abarbeiten */
#define ARENA_SIZE (48u * 1024u * 1024u)
#define MAX_WORKERS 24

/* Ein Auftrag belegt genau eine Cache-Zeile: sonst schreibt der Haupt-Thread
 * den naechsten Auftrag in dieselbe Zeile, die ein Arbeiter gerade liest.
 * deformer == NULL: Index-Kopie (dst, src, Basis in "indices", Anzahl in "count"). */
typedef struct {
    void *deformer;
    const int *indices;
    const float *matrices;
    int count;
    const void *src;
    void *dst;
    uint32_t dst_size;
} __attribute__((aligned(64))) Job;
typedef void (__cdecl *fn_idx_copy)(void *dst, const void *src, int base, uint32_t count);

/* Ein Posen-Auftrag: ein Figurenmodell samt allem, was daran haengt. Der
 * Haupt-Thread legt beim Aufruf alles fest, was das Original an dieser Stelle
 * festlegt (Detailstufen, Knochen-Zuordnung, Matrizen als Kopie); der Arbeiter
 * rechnet nur noch die Animation ab. */
typedef struct {
    void *inst, *wp, *lp;           /* Granny: Modell-Instanz, Welt-Pose, lokale Pose */
    const void *xform;              /* != NULL: Grundstellung des Modells voranstellen */
    int bones;
    int parent;                     /* Index des Eltern-Knotens, -1 = Wurzel */
    int bone;                       /* >= 0: Knochen des Eltern-Modells, -1: Eltern-Matrix */
    uint8_t *model, *entry;         /* Modell und gewaehlte Detailstufe */
    float offset[16];
} PoseNode;

typedef struct {
    uint32_t clock;                 /* Bitmuster der Spielzeit */
    int n;
    int lod_arg, flag;
    uint16_t cw, pad;
    uint32_t mxcsr;
    uint8_t *model;
    float matrix[16];
    PoseNode node[PT_NODES];
} PoseTree;

/* Alle Zaehler laufen nur vorwaerts (mit Ueberlauf) und werden nie
 * zurueckgesetzt: so kann kein Thread einen veralteten Platz beanspruchen. */
#define PENDING(count, i) ((LONG)((uint32_t)(count) - (uint32_t)(i)) > 0)
/* Zaehler, die mehrere Threads staendig lesen oder schreiben, liegen jeder auf
 * einer eigenen Cache-Zeile. Sonst bremst jeder Schreibzugriff des
 * Haupt-Threads alle wartenden Arbeiter aus (und umgekehrt). Aus demselben
 * Grund gibt der Haupt-Thread neue Auftraege paketweise bekannt (g_*_tail ist
 * sein privater Stand, g_*_count der veroeffentlichte). */
typedef struct { volatile LONG v; char pad[60]; } __attribute__((aligned(64))) Shared;
static Shared g_sh[8];
#define g_job_count   (g_sh[0].v)   /* veroeffentlichte Auftraege Verformung */
#define g_job_next    (g_sh[1].v)
#define g_job_done    (g_sh[2].v)
#define g_pt_count    (g_sh[3].v)   /* veroeffentlichte Auftraege Posen */
#define g_pt_next     (g_sh[4].v)
#define g_pt_done     (g_sh[5].v)
#define g_pass_active (g_sh[6].v)
#define g_pose_mode   (g_sh[7].v)   /* Testschalter G_PMAIN / G_PONE fuer die Arbeiter */
static Job *g_jobs;
static uint32_t g_job_tail, g_job_base;   /* nur Haupt-Thread: angelegt / beim letzten Abschluss */
static int g_pose_on;               /* POSE aktiv: jede Posen-Aenderung laeuft ueber pose_decide */
static int g_in_pass;               /* ein Durchlauf der Warteschlange der verformten Meshes laeuft */
static PoseTree *g_pt;
static uint32_t g_pt_tail;          /* nur Haupt-Thread: angelegte Posen-Auftraege */
static uint32_t g_pt_freed;         /* bis hierhin abgeschlossen und freigegeben */

static uint8_t *g_arena;
static uint32_t g_arena_used;
static volatile LONG g_in_loop;
static HANDLE g_evt_pass;
static uint16_t g_fpu_cw;
static uint32_t g_mxcsr;
static void *g_last_world_pose;
static uint8_t *g_verify_buf;
static uint32_t g_verify_cap;

static LONG g_jobs_acc, g_sync_acc, g_pass_acc, g_lock_acc, g_iblock_acc, g_idx_acc;
static LONG g_pose_acc, g_pose_serial_acc;

typedef HRESULT (__stdcall *fn_buf_lock)(void *, UINT, UINT, void **, DWORD);
typedef HRESULT (__stdcall *fn_buf_unlock)(void *);
typedef HRESULT (__stdcall *fn_buf_getdesc)(void *, void *);
typedef HRESULT (__stdcall *fn_draw)(void *, int, int, UINT, UINT, UINT, UINT);
#define VTBL(obj) (*(void ***)(obj))
/* Benutzte Eintraege der Direct3D-9-Funktionstabellen (Index = Offset / 4):
 *   Vertex-/Index-Puffer:  [2] Release  [11] Lock  [12] Unlock  [13] GetDesc
 *                          (GetDesc: Feld [4] der Beschreibung = Groesse in Bytes)
 *   Geraet (Device):       [26] CreateVertexBuffer  [27] CreateIndexBuffer
 *                          [82] DrawIndexedPrimitive
 *   Lock-Flag 0x2000 = D3DLOCK_DISCARD (das Spiel will einen frischen Puffer). */

/* Die Bibliothek waehlt die Verformungsroutine ueber Funktionszeiger im
 * Deformer-Objekt (+4 ohne, +8 mit Knochen-Indizes; +0x14 Zusatzparameter).
 * Fuer einen Arbeiter wird derselbe Code in SEINER Kopie aufgerufen
 * (delta = Basis der Kopie - Basis des Originals). delta 0 = Original. */
typedef void (__cdecl *fn_def_idx)(int, const void *, void *, const int *, const float *, int);
typedef void (__cdecl *fn_def_dir)(int, const void *, void *, const float *, int);
static uintptr_t g_granny_base, g_granny_size;
static intptr_t g_worker_delta[MAX_WORKERS];

/* In den Animationsdaten stehen Funktionszeiger (angelegt vom Original, also
 * mit Adressen im Original): die Tabelle je Bindung (+0Ch/+10h/+14h, Aufruf
 * ueber "jmp eax") und der Abtaster je Knochen-Spur ("call [edi+8]"). Laeuft
 * ein Arbeiter ueber diese Zeiger, landet er im Code des Originals und teilt
 * sich dessen Zwischenspeicher mit allen anderen -> gelegentlich falsche
 * Knochen. Deshalb wird an diesen vier Stellen der Kopie der Zeiger um den
 * Abstand Kopie - Original verschoben, bevor gesprungen wird. */
#define GR_RVA_DISP1   0x244Eu     /* ... jmp eax  (Tabelle +0Ch) */
#define GR_RVA_DISP2   0x246Eu     /* ... jmp eax  (Tabelle +10h) */
#define GR_RVA_DISP3   0x248Eu     /* ... jmp eax  (Tabelle +14h) */
#define GR_RVA_SAMPLER 0x1C9BCu    /* lea edx,[esp+40h]; push edx; call [edi+8] */
#define GR_RVA_SAMPLER_BACK 0x1C9C4u /* add esp,20h - ist auch Sprungziel anderer Zweige, bleibt unberuehrt */
static int g_copies_ok = 1;

static uint8_t *emit_rebase(uint8_t *p, uint32_t lo, uint32_t hi, intptr_t delta)
{
    /* cmp eax,lo; jb +12; cmp eax,hi; jae +5; add eax,delta */
    *p++ = 0x3D; memcpy(p, &lo, 4); p += 4;
    *p++ = 0x72; *p++ = 0x0C;
    *p++ = 0x3D; memcpy(p, &hi, 4); p += 4;
    *p++ = 0x73; *p++ = 0x05;
    uint32_t d = (uint32_t)delta;
    *p++ = 0x05; memcpy(p, &d, 4); p += 4;
    return p;
}

static int patch_granny_copy(uint8_t *copy, intptr_t delta)
{
    static const uint8_t d12[14] = { 0x8B, 0x54, 0x24, 0x14, 0x89, 0x54, 0x24, 0x14, 0x89, 0x4C, 0x24, 0x04, 0xFF, 0xE0 };
    static const uint8_t d3[22] = { 0x8B, 0x54, 0x24, 0x18, 0x89, 0x54, 0x24, 0x18, 0x8B, 0x54, 0x24, 0x08,
                                    0x89, 0x54, 0x24, 0x08, 0x89, 0x4C, 0x24, 0x04, 0xFF, 0xE0 };
    static const uint8_t smp[8] = { 0x8D, 0x54, 0x24, 0x40, 0x52, 0xFF, 0x57, 0x08 };
    if (memcmp(copy + GR_RVA_DISP1, d12, 14) || memcmp(copy + GR_RVA_DISP2, d12, 14) ||
        memcmp(copy + GR_RVA_DISP3, d3, 22) || memcmp(copy + GR_RVA_SAMPLER, smp, 8))
        return 0;
    uint8_t *t = VirtualAlloc(NULL, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE);
    if (!t)
        return 0;
    uint32_t lo = (uint32_t)g_granny_base, hi = lo + (uint32_t)g_granny_size;
    uint8_t *q = t;
    uint8_t *t1 = q;                 /* Ziel der drei "jmp eax"-Stellen */
    q = emit_rebase(q, lo, hi, delta);
    *q++ = 0xFF; *q++ = 0xE0;        /* jmp eax */
    uint8_t *t2 = q;                 /* Ersatz fuer "lea edx,[esp+40h]; push edx; call [edi+8]" */
    *q++ = 0x8D; *q++ = 0x54; *q++ = 0x24; *q++ = 0x40;   /* lea edx,[esp+40h] */
    *q++ = 0x52;                     /* push edx */
    *q++ = 0x8B; *q++ = 0x47; *q++ = 0x08;   /* mov eax,[edi+8] */
    q = emit_rebase(q, lo, hi, delta);
    *q++ = 0xFF; *q++ = 0xD0;        /* call eax */
    *q++ = 0xE9;                     /* jmp zurueck zum "add esp,20h" des Originals */
    put32(q, (uint32_t)((copy + GR_RVA_SAMPLER_BACK) - (q + 4))); q += 4;
    FlushInstructionCache(GetCurrentProcess(), t, 128);

    static const struct { uint32_t rva; uint8_t n; } disp[3] = {
        { GR_RVA_DISP1, 14 }, { GR_RVA_DISP2, 14 }, { GR_RVA_DISP3, 22 } };
    uint8_t buf[22];
    for (int i = 0; i < 3; i++) {
        uint8_t *site = copy + disp[i].rva;
        memset(buf, 0x90, sizeof(buf));
        buf[0] = 0xE9; put32(buf + 1, (uint32_t)(t1 - (site + 5)));
        if (!write_code(site, buf, disp[i].n))
            return 0;
    }
    uint8_t *site = copy + GR_RVA_SAMPLER;
    memset(buf, 0x90, sizeof(buf));
    buf[0] = 0xE9; put32(buf + 1, (uint32_t)(t2 - (site + 5)));
    return write_code(site, buf, 8);
}

static inline int in_granny(const void *p)
{
    return (uintptr_t)p - g_granny_base < g_granny_size;
}

static inline void run_job(const Job *j, intptr_t delta)
{
    if (!j->deformer) {              /* Index-Kopie mit der Originalfunktion des Spiels (reine Speicheroperation) */
        ((fn_idx_copy)P(VA_IDX_FUNC))(j->dst, j->src, (int)(intptr_t)j->indices, (uint32_t)j->count);
        return;
    }
    if (delta == 0) {
        g_deform(j->deformer, j->indices, j->matrices, j->count, j->src, j->dst);
        return;
    }
    if (j->count == 0)
        return;
    const uint8_t *d = j->deformer;
    int tail = *(const int *)(d + 0x14);
    if (j->indices) {
        uint8_t *f = *(uint8_t *const *)(d + 8);
        ((fn_def_idx)(f + delta))(j->count, j->src, j->dst, j->indices, j->matrices, tail);
    } else {
        uint8_t *f = *(uint8_t *const *)(d + 4);
        ((fn_def_dir)(f + delta))(j->count, j->src, j->dst, j->matrices, tail);
    }
}

/* Posen-Berechnung des Spiels: thiscall(model; matrix, clock, lod, flag), ret 10h */
typedef void (__fastcall *fn_pose_update)(void *model, void *edx, const float *matrix,
                                          uint32_t clock_bits, int lod, int flag);
#define GR(type, fn, delta) ((type)(void *)((uint8_t *)(void *)(fn) + (delta)))

/* Entspricht dem Rumpf von 0x78E4D0 ab 0x78E61F, fuer das Modell und danach
 * fuer jeden Anhang in derselben Reihenfolge. Rechen-Einstellungen (x87/SSE)
 * werden vom Haupt-Thread uebernommen, damit jedes Bit gleich herauskommt. */
static void run_pose_tree(const PoseTree *t, intptr_t delta)
{
    uint16_t cw_old, cw = t->cw;
    uint32_t mx_old = _mm_getcsr();
    __asm__ volatile("fnstcw %0" : "=m"(cw_old));
    __asm__ volatile("fldcw %0" : : "m"(cw));
    _mm_setcsr(t->mxcsr);

    float in[PT_NODES][16], m[16];
    const float *inp[PT_NODES];
    for (int k = 0; k < t->n; k++) {
        const PoseNode *nd = &t->node[k];
        if (k == 0) {
            inp[0] = t->matrix;
        } else {
            if (nd->bone >= 0)
                g_matmul(in[k], GR(fn_wp4x4, g_wp4x4, delta)(t->node[nd->parent].wp, nd->bone), nd->offset);
            else
                g_matmul(in[k], nd->offset, inp[nd->parent]);
            inp[k] = in[k];
        }
        if (nd->xform) {
            memset(m, 0, sizeof(m));
            m[0] = m[5] = m[10] = m[15] = 1.0f;
            GR(fn_build_xf, g_build_xf, delta)(nd->xform, m);
            g_matmul(m, m, inp[k]);
        } else {
            memcpy(m, inp[k], sizeof(m));
        }
        GR(fn_set_clock, g_set_clock, delta)(nd->inst, t->clock);
        GR(fn_sample, g_sample, delta)(nd->inst, nd->bones, m, nd->lp, nd->wp);
    }
    __asm__ volatile("fldcw %0" : : "m"(cw_old));
    _mm_setcsr(mx_old);
}

/* Einen Posen-Auftrag beanspruchen und rechnen.
 * Rueckgabe 1: es gab Arbeit (oder ein anderer Thread war schneller - gleich
 * noch einmal versuchen), 0: nichts offen.
 * who: -1 = Haupt-Thread, sonst Nummer des Arbeiters */
static inline int claim_pose(intptr_t delta, int who)
{
    LONG mode = g_pose_mode;
    if (mode) {
        if ((mode & G_PMAIN) ? who >= 0 : who != 0)
            return 0;
    }
    LONG i = g_pt_next;
    if (!PENDING(g_pt_count, i))
        return 0;
    if (InterlockedCompareExchange(&g_pt_next, (LONG)((uint32_t)i + 1u), i) != i)
        return 1;
    run_pose_tree(&g_pt[(uint32_t)i & PT_MASK], delta);
    InterlockedIncrement(&g_pt_done);
    return 1;
}

/* Dasselbe fuer einen Verformungs-Auftrag. */
static inline int claim_and_run(intptr_t delta)
{
    LONG i = g_job_next;
    if (!PENDING(g_job_count, i))
        return 0;
    if (InterlockedCompareExchange(&g_job_next, (LONG)((uint32_t)i + 1u), i) != i)
        return 1;
    run_job(&g_jobs[(uint32_t)i & JOB_MASK], delta);
    InterlockedIncrement(&g_job_done);
    return 1;
}

/* Arbeiter-Thread: schlaeft, bis der Haupt-Thread einen Abschnitt eroeffnet
 * (workers_wake), und holt dann Auftraege, bis der Abschnitt endet. Zwischen
 * zwei Auftraegen wird kurz aktiv gewartet (pause) statt geschlafen, weil ein
 * Abschnitt nur Millisekunden dauert und Aufwecken zu lange braeuchte. */
static DWORD WINAPI worker_main(LPVOID arg)
{
    int who = (int)(uintptr_t)arg;
    intptr_t delta = g_worker_delta[who];
    for (;;) {
        WaitForSingleObject(g_evt_pass, INFINITE);
        InterlockedIncrement(&g_in_loop);
        if (g_pass_active) {
            uint16_t cw = g_fpu_cw;
            __asm__ volatile("fldcw %0" : : "m"(cw));
            _mm_setcsr(g_mxcsr);
        }
        unsigned idle = 0;
        while (g_pass_active) {
            if (claim_pose(delta, who) || claim_and_run(delta)) { idle = 0; continue; }
            if (++idle < 2000) _mm_pause();
            else { SwitchToThread(); idle = 1000; }
        }
        InterlockedDecrement(&g_in_loop);
    }
    return 0;
}

/* Die Arbeiter laufen, solange die Figuren-Schleife oder ein Durchlauf der
 * Warteschlange aktiv ist (verschachtelt zaehlbar, nur Haupt-Thread). */
static int g_wake_depth;
static void workers_wake(void)
{
    if (g_wake_depth++ == 0) {
        uint16_t cw;
        __asm__ volatile("fnstcw %0" : "=m"(cw));
        g_fpu_cw = cw;
        g_mxcsr = _mm_getcsr();
        g_pass_active = 1;
        SetEvent(g_evt_pass);
    }
}
static void workers_sleep(void)
{
    if (--g_wake_depth == 0) {
        g_pass_active = 0;
        ResetEvent(g_evt_pass);
    }
}

/* Alle Verformungs-Auftraege abschliessen: den Rest bekanntgeben, selbst
 * mitrechnen und warten, bis die Arbeiter fertig sind. */
static void jobs_finish(void)
{
    InterlockedExchange(&g_job_count, (LONG)g_job_tail);
    while (claim_and_run(0)) { }
    while (g_job_done != g_job_count)
        _mm_pause();
    g_job_base = g_job_tail;
}

/* Pruefmodus VERIFY: die Auftraege [from, to) seriell mit dem Original
 * nachrechnen und mit dem parallelen Ergebnis vergleichen. */
static void verify_jobs(uint32_t from, uint32_t to)
{
    for (uint32_t i = from; i != to; i++) {
        const Job *j = &g_jobs[i & JOB_MASK];
        if (j->dst_size == 0)
            continue;
        /* Der Puffer muss ZWEI Vergleichslaeufe fassen (je dst_size + Ausrichtung
         * + Reserve); die Haelfte davon muss also groesser sein als ein Lauf. */
        uint32_t want_cap = (j->dst_size + 4096) * 4;
        if (want_cap > g_verify_cap) {
            if (g_verify_buf) VirtualFree(g_verify_buf, 0, MEM_RELEASE);
            g_verify_cap = want_cap;
            g_verify_buf = VirtualAlloc(NULL, g_verify_cap, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
            if (!g_verify_buf) { g_verify_cap = 0; return; }
        }
        if (!j->deformer) {
            ((fn_idx_copy)P(VA_IDX_FUNC))(g_verify_buf, j->src, (int)(intptr_t)j->indices, (uint32_t)j->count);
            InterlockedIncrement(&ctl->verify_jobs);
            if (memcmp(g_verify_buf, j->dst, j->dst_size) != 0) {
                memcpy(j->dst, g_verify_buf, j->dst_size);
                InterlockedIncrement(&ctl->verify_bad);
                InterlockedOr(&g_force_off, G_DEFORM);
            }
            continue;
        }
        /* Zwei serielle Vergleichslaeufe mit verschiedenen Fuellmustern: Bytes,
         * die die Routine gar nicht schreibt, unterscheiden sich und werden
         * beim Vergleich ausgelassen. Gleiche Ausrichtung wie das Ziel. */
        uint32_t half = g_verify_cap / 2;
        uint8_t *t1 = g_verify_buf + ((uintptr_t)j->dst & 63);
        uint8_t *t2 = g_verify_buf + half + ((uintptr_t)j->dst & 63);
        memset(t1, 0xCD, j->dst_size);
        memset(t2, 0x32, j->dst_size);
        g_deform(j->deformer, j->indices, j->matrices, j->count, j->src, t1);
        g_deform(j->deformer, j->indices, j->matrices, j->count, j->src, t2);
        InterlockedIncrement(&ctl->verify_jobs);
        const uint8_t *dst = j->dst;
        int bad = 0;
        for (uint32_t k = 0; k < j->dst_size; k++)
            if (t1[k] == t2[k] && t1[k] != dst[k]) { bad = 1; break; }
        if (bad) {
            /* Abweichung: Bild mit dem seriellen Ergebnis reparieren und die
             * Gruppe dauerhaft abschalten (wird im naechsten Bild wirksam). */
            uint8_t *fix = j->dst;
            for (uint32_t k = 0; k < j->dst_size; k++)
                if (t1[k] == t2[k]) fix[k] = t1[k];
            InterlockedIncrement(&ctl->verify_bad);
            InterlockedOr(&g_force_off, G_DEFORM);
        }
    }
}

static uint32_t g_verified_upto;
static uint32_t g_verify_skip;

/* Wartet, bis alle Auftraege fertig sind; im Pruefmodus wird danach jeder
 * 8. noch nicht gepruefte Stapel seriell nachgerechnet und verglichen
 * (das Zuruecklesen aus dem Grafikpuffer ist sehr langsam). */
static void jobs_finish_verified(void)
{
    jobs_finish();
    uint32_t upto = (uint32_t)g_job_count;
    if ((ctl->applied & G_VERIFY) && (g_verify_skip++ & 15) == 0) {
        /* Das Zuruecklesen aus dem Grafikspeicher ist extrem langsam: nur eine
         * kleine Stichprobe (die letzten 24 Auftraege jedes 16. Stapels), sonst
         * dauert ein Bild Sekunden und das Fenster gilt als abgestuerzt. */
        uint32_t from = g_verified_upto;
        if (upto - from > 24) from = upto - 24;
        verify_jobs(from, upto);
    }
    g_verified_upto = upto;
}

/* ================================================================ DEFORM ==== */
/* Original (0x76B210), pro Figur eines Stapels:
 *     Vertex-Puffer sperren -> Verformung rechnen -> Puffer freigeben
 *     Index-Puffer sperren  -> Indizes kopieren   -> Puffer freigeben
 * und wenn der Puffer voll ist: zeichnen (DrawIndexedPrimitive).
 * Mit DEFORM: Beim ersten Sperren eines Stapels wird der ganze Rest des Puffers
 * gesperrt und gehalten. Jede Verformung wird nur als Auftrag notiert; die
 * Arbeiter schreiben direkt in den gehaltenen Puffer. Erst unmittelbar vor dem
 * Zeichnen wird auf alle Auftraege gewartet und der Puffer freigegeben
 * (deform_flush_and_unlock). Geht irgendetwas nicht (Puffer zu klein, fremde
 * Verformungsroutine, Ring voll), rechnet das Original sofort wie immer.
 *
 * gehaltene Sperren von Vertex- und Index-Puffer: */
static void *g_held_vb;
static uint8_t *g_held_ptr;
static uint32_t g_held_off, g_held_size;
static uint32_t g_cur_item_size;
static void *g_held_ib;
static uint8_t *g_held_ib_ptr;
static uint32_t g_held_ib_off, g_held_ib_size;

static void deform_flush_and_unlock(void)
{
    jobs_finish_verified();
    if (g_held_vb) {
        ((fn_buf_unlock)VTBL(g_held_vb)[12])(g_held_vb);
        g_held_vb = NULL;
    }
    if (g_held_ib) {
        ((fn_buf_unlock)VTBL(g_held_ib)[12])(g_held_ib);
        g_held_ib = NULL;
    }
}

/* ersetzt den Aufruf "Vertex-Puffer sperren" (Lock) in 0x76B210 */
static HRESULT __stdcall my_vb_lock(void *vb, UINT off, UINT size, void **pp, DWORD flags)
{
    g_cur_item_size = size;
    if (g_held_vb) {
        if (vb == g_held_vb && !(flags & 0x2000) && off >= g_held_off &&
            off + size <= g_held_off + g_held_size) {
            *pp = g_held_ptr + (off - g_held_off);
            return S_OK;
        }
        deform_flush_and_unlock();
    }
    uint32_t desc[6];
    uint32_t total = 0;
    if (SUCCEEDED(((fn_buf_getdesc)VTBL(vb)[13])(vb, desc)))
        total = desc[4];
    ctl->vb_size = (LONG)total;
    void *p = NULL;
    if (total > off && off + size <= total) {
        HRESULT hr = ((fn_buf_lock)VTBL(vb)[11])(vb, off, total - off, &p, flags);
        if (SUCCEEDED(hr) && p) {
            g_held_vb = vb; g_held_ptr = p; g_held_off = off; g_held_size = total - off;
            g_lock_acc++;
            *pp = p;
            return hr;
        }
    }
    /* Rueckfall: genau wie das Original sperren, Verformung dann seriell */
    return ((fn_buf_lock)VTBL(vb)[11])(vb, off, size, pp, flags);
}

/* ersetzt den Aufruf "Vertex-Puffer freigeben" (Unlock) in 0x76B210 */
static HRESULT __stdcall my_vb_unlock(void *vb)
{
    if (g_held_vb && vb == g_held_vb)
        return S_OK;                 /* echte Freigabe erst vor dem Zeichenaufruf */
    return ((fn_buf_unlock)VTBL(vb)[12])(vb);
}

/* Index-Puffer: gleiche Idee, aber ohne Arbeiter - das Spiel kopiert die
 * Indizes weiterhin selbst, nur die 2 API-Aufrufe pro Figur entfallen. */
static HRESULT __stdcall my_ib_lock(void *ib, UINT off, UINT size, void **pp, DWORD flags)
{
    if (g_held_ib) {
        if (ib == g_held_ib && !(flags & 0x2000) && off >= g_held_ib_off &&
            off + size <= g_held_ib_off + g_held_ib_size) {
            *pp = g_held_ib_ptr + (off - g_held_ib_off);
            return S_OK;
        }
        jobs_finish_verified();      /* Arbeiter schreiben evtl. noch in diesen Puffer */
        ((fn_buf_unlock)VTBL(g_held_ib)[12])(g_held_ib);
        g_held_ib = NULL;
    }
    uint32_t desc[5];
    uint32_t total = 0;
    if (SUCCEEDED(((fn_buf_getdesc)VTBL(ib)[13])(ib, desc)))
        total = desc[4];
    void *p = NULL;
    if (total > off && off + size <= total) {
        HRESULT hr = ((fn_buf_lock)VTBL(ib)[11])(ib, off, total - off, &p, flags);
        if (SUCCEEDED(hr) && p) {
            g_held_ib = ib; g_held_ib_ptr = p; g_held_ib_off = off; g_held_ib_size = total - off;
            g_iblock_acc++;
            *pp = p;
            return hr;
        }
    }
    return ((fn_buf_lock)VTBL(ib)[11])(ib, off, size, pp, flags);
}

static HRESULT __stdcall my_ib_unlock(void *ib)
{
    if (g_held_ib && ib == g_held_ib)
        return S_OK;
    return ((fn_buf_unlock)VTBL(ib)[12])(ib);
}

/* ersetzt GrannyGetWorldPoseComposite4x4Array in 0x76B210: merkt sich nur, zu
 * welcher Pose die gleich folgende Verformung gehoert */
static float *__stdcall my_composite(void *world_pose)
{
    g_last_world_pose = world_pose;
    return g_composite(world_pose);
}

/* ersetzt GrannyDeformVertices in 0x76B210: statt sofort zu rechnen wird ein
 * Auftrag fuer die Arbeiter angelegt. Sofort (seriell) gerechnet wird nur, wenn
 * das Ziel nicht im gehaltenen Puffer liegt, der Ring halb voll ist, keine Pose
 * bekannt ist oder die Verformungsroutine nicht aus granny2.dll stammt. */
static void __stdcall my_deform(void *deformer, const int *indices, const float *matrices,
                                int count, const void *src, void *dst)
{
    uint8_t *d = dst;
    if (!g_held_vb || d < g_held_ptr || d >= g_held_ptr + g_held_size ||
        g_job_tail - g_job_base >= MAX_JOBS / 2 || !g_last_world_pose ||
        !in_granny(*(void *const *)((const uint8_t *)deformer + (indices ? 8 : 4)))) {
        g_sync_acc++;
        g_deform(deformer, indices, matrices, count, src, dst);
        return;
    }
    const float *mcopy = matrices;
    if (!g_pose_on) {
        /* Ohne POSE koennte das Spiel die Pose neu rechnen, bevor der Auftrag
         * gelaufen ist: Matrizen sichern. Mit POSE wartet jede Posen-Aenderung
         * erst auf die offenen Auftraege (pose_decide), die Kopie entfaellt. */
        int bones = g_bonecount(g_last_world_pose);
        uint32_t need = ((uint32_t)bones * 64u + 63u) & ~63u;
        if (bones <= 0 || need > ARENA_SIZE) {
            g_sync_acc++;
            g_deform(deformer, indices, matrices, count, src, dst);
            return;
        }
        if (g_arena_used + need > ARENA_SIZE) {
            jobs_finish_verified();  /* alle Auftraege fertig -> Matrizen-Speicher frei */
            g_arena_used = 0;
        }
        float *c = (float *)(g_arena + g_arena_used);
        g_arena_used += need;
        memcpy(c, matrices, (uint32_t)bones * 64u);
        mcopy = c;
    }

    Job *j = &g_jobs[g_job_tail & JOB_MASK];
    j->deformer = deformer; j->indices = indices; j->matrices = mcopy;
    j->count = count; j->src = src; j->dst = dst;
    j->dst_size = g_cur_item_size;
    g_jobs_acc++;
    if ((++g_job_tail & 15) == 0)
        InterlockedExchange(&g_job_count, (LONG)g_job_tail);   /* paketweise bekanntgeben */
}

/* ersetzt "call 0x76B0A0": Indizes eines Meshes in den (gehaltenen) Index-Puffer kopieren */
static void __cdecl my_index_copy(void *dst, const void *src, int base, uint32_t count)
{
    uint8_t *d = dst;
    if (!g_in_pass || !g_held_ib || d < g_held_ib_ptr || d + count * 2u > g_held_ib_ptr + g_held_ib_size ||
        g_job_tail - g_job_base >= MAX_JOBS / 2) {
        ((fn_idx_copy)P(VA_IDX_FUNC))(dst, src, base, count);
        return;
    }
    Job *j = &g_jobs[g_job_tail & JOB_MASK];
    j->deformer = NULL; j->indices = (const int *)(intptr_t)base; j->matrices = NULL;
    j->count = (int)count; j->src = src; j->dst = dst;
    j->dst_size = count * 2u;
    g_idx_acc++;
    if ((++g_job_tail & 15) == 0)
        InterlockedExchange(&g_job_count, (LONG)g_job_tail);
}

/* ersetzt DrawIndexedPrimitive in 0x76B210: erst alle Auftraege abschliessen
 * und die Puffer freigeben, dann zeichnen wie das Original */
static HRESULT __stdcall my_draw(void *dev, int type, int base, UINT minidx, UINT nverts,
                                 UINT start, UINT prims)
{
    deform_flush_and_unlock();
    return ((fn_draw)VTBL(dev)[82])(dev, type, base, minidx, nverts, start, prims);
}

/* ================================================================ POSE ====== */
/* Ablauf im Original, pro sichtbarer Figur (Render-Funktion 0x7965E0):
 *     Ueberblenden -> Matrix -> POSE (0x78E4D0) -> Meshes einreihen (0x76C220)
 * Die Pose (Animation abtasten, fuer das Modell und alles, was daran haengt)
 * kostet am meisten, ihr Ergebnis wird aber erst spaeter gebraucht:
 *   - verformte Meshes: beim Leeren der Warteschlange (0x76B210),
 *   - starre Anhaenge (Waffen): ihre Matrix wird beim Einreihen kopiert.
 *
 * Deshalb: An der Aufrufstelle wird alles sofort erledigt, was das Original
 * dort festlegt (Position, Detailstufe - das macht weiter der Originalcode,
 * der Eingriff sitzt erst dahinter bei 0x78E61F; dazu die Detailstufen und
 * Knochen der Anhaenge). Das eigentliche Abtasten geht als Auftrag an die
 * Arbeiter. Fuer starre Anhaenge wird statt der noch nicht berechneten Matrix
 * eine Marke eingereiht und vor dem Zeichnen durch die echte Matrix ersetzt.
 * Vor jedem Leeren einer Warteschlange und am Ende der Figuren-Schleife sind
 * alle Auftraege abgeschlossen. Fasst das Spiel ein Modell an, dessen Auftrag
 * noch offen ist, wird vorher alles abgeschlossen (kommt praktisch nicht vor).
 */

/* --- Menge der Modelle und Welt-Posen mit offenem Auftrag (nur Haupt-Thread) */
#define PM_BITS   13
#define PM_SIZE   (1u << PM_BITS)
typedef struct { const void *key; uint32_t gen; } PmSlot;
static PmSlot g_pm[PM_SIZE];
static uint32_t g_pm_gen = 1;
int g_pm_used;                      /* wird auch vom Maschinencode unten gelesen */

static inline uint32_t pm_hash(const void *k)
{
    return (uint32_t)(((uintptr_t)k >> 2) * 2654435761u) >> (32 - PM_BITS);
}

static int pm_find(const void *key)
{
    uint32_t s = pm_hash(key);
    for (;;) {
        const PmSlot *e = &g_pm[s];
        if (e->gen != g_pm_gen) return 0;
        if (e->key == key) return 1;
        s = (s + 1) & (PM_SIZE - 1);
    }
}

/* eintragen; Rueckgabe 1, wenn der Schluessel schon vorhanden war */
static int pm_put(const void *key)
{
    uint32_t s = pm_hash(key);
    for (;;) {
        PmSlot *e = &g_pm[s];
        if (e->gen != g_pm_gen) { e->gen = g_pm_gen; e->key = key; g_pm_used++; return 0; }
        if (e->key == key) return 1;
        s = (s + 1) & (PM_SIZE - 1);
    }
}

static volatile LONG g_loop_active;  /* Figuren-Schleife laeuft mit POSE */
static int g_armed;                  /* der naechste Posen-Aufruf kommt von der Figuren-Renderstelle */
static int g_in_drain;
static LONG g_pose_sync_acc, g_fix_acc;

/* --- Marken fuer die Matrizen starrer Anhaenge ----------------------------- */
#define FIX_RING 16384
#define FIX_MASK (FIX_RING - 1)
#define FIX_M1   0x7FA5C3E1u        /* Bitmuster, die in echten Matrizen nicht vorkommen */
#define FIX_M2   0xFFB61D2Cu
#define FIX_M3   0x5A5AA5A5u
typedef struct { uint32_t id; void *wp; int bone; } FixInfo;
static FixInfo g_fixinfo[FIX_RING];
static uint32_t g_fix_next = 1;
static uint32_t g_fix_tag[16];
/* Welt-Posen des zuletzt angelegten Auftrags: nur deren Matrizen koennen beim
 * Einreihen gefragt sein, solange der Auftrag offen ist (das Einreihen folgt
 * im Original unmittelbar auf die Pose desselben Modells). */
static void *g_last_wp[PT_NODES];
static int g_last_wp_n;

/* ersetzt GrannyGetWorldPoseComposite4x4 beim Einreihen eines starren Meshes */
static float *__stdcall my_composite1(void *wp, int bone)
{
    int pending = 0;
    for (int i = 0; i < g_last_wp_n; i++)
        if (g_last_wp[i] == wp) pending = 1;
    if (pending) {
        uint32_t id = g_fix_next++;
        FixInfo *f = &g_fixinfo[id & FIX_MASK];
        f->id = id; f->wp = wp; f->bone = bone;
        g_fix_tag[0] = FIX_M1; g_fix_tag[1] = id; g_fix_tag[2] = FIX_M2; g_fix_tag[3] = id ^ FIX_M3;
        g_fix_acc++;
        return (float *)(void *)g_fix_tag;   /* der Aufrufer kopiert die 64 Bytes sofort */
    }
    return g_composite1(wp, bone);
}

/* Marken in der Warteschlange der starren Meshes durch die echten Matrizen
 * ersetzen. Voraussetzung: alle Auftraege sind abgeschlossen. */
static void resolve_tags(uint8_t *renderer)
{
    uint32_t n = *(uint32_t *)(renderer + RQ_OFF);
    if (n > Q_MAX) n = Q_MAX;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t *m = (uint32_t *)(renderer + RQ_OFF + 4 + i * Q_ITEM + IT_MATRIX);
        if (m[0] != FIX_M1 || m[2] != FIX_M2 || m[3] != (m[1] ^ FIX_M3))
            continue;
        const FixInfo *f = &g_fixinfo[m[1] & FIX_MASK];
        if (f->id != m[1] || !f->wp) { InterlockedIncrement(&ctl->pose_fix_lost); continue; }
        memcpy(m, g_composite1(f->wp, f->bone), 64);
    }
}

/* --- Pruefmodus: mit der Originalfunktion nachrechnen und vergleichen ------- */
#define V_BONES 128
static uint8_t g_vsnap[PT_NODES][2][V_BONES * 64];

static int verify_tree(const PoseTree *t)
{
    int nb[PT_NODES];
    for (int k = 0; k < t->n; k++) {
        const PoseNode *nd = &t->node[k];
        int b = g_bonecount(nd->wp);
        if (b > nd->bones) b = nd->bones;
        if (b <= 0 || b > V_BONES)
            return 0;
        nb[k] = b;
        memcpy(g_vsnap[k][0], g_wp4x4(nd->wp, 0), (size_t)b * 64);
        const float *c = g_composite(nd->wp);
        if (c) memcpy(g_vsnap[k][1], c, (size_t)b * 64);
    }
    /* Original: rechnet alles neu (und gibt abgelaufene Steuerobjekte selbst frei) */
    ((fn_pose_update)P(VA_POSE_UPDATE))(t->model, NULL, t->matrix, t->clock, t->lod_arg, t->flag);
    int bad = 0;
    for (int k = 0; k < t->n; k++) {
        const PoseNode *nd = &t->node[k];
        const float *c = g_composite(nd->wp);
        if (memcmp(g_vsnap[k][0], g_wp4x4(nd->wp, 0), (size_t)nb[k] * 64) != 0) bad = 1;
        if (c && memcmp(g_vsnap[k][1], c, (size_t)nb[k] * 64) != 0) bad = 1;
        if (*(uint8_t **)(nd->model + 0x4C) != nd->entry) bad = 1;
    }
    InterlockedIncrement(&ctl->pose_verify);
    if (bad) {
        LONG r = InterlockedIncrement(&ctl->vrec_n) - 1;
        if (r < 8) {
            /* erstes abweichendes Teil suchen und beschreiben */
            volatile LONG *v = ctl->vrec[r];
            for (int i = 0; i < 16; i++) v[i] = -1;
            v[0] = t->n; v[9] = t->flag; v[10] = t->lod_arg; v[14] = t->node[0].bones;
            v[15] = ctl->frames;
            for (int k = 0; k < t->n; k++) {
                const PoseNode *nd = &t->node[k];
                const uint32_t *a = (const uint32_t *)(void *)g_vsnap[k][0];
                const uint32_t *b = (const uint32_t *)(void *)g_wp4x4(nd->wp, 0);
                const float *c = g_composite(nd->wp);
                int what = 0, first = -1, cnt = 0;
                for (int i = 0; i < nb[k] * 16; i++)
                    if (a[i] != b[i]) { if (first < 0) first = i; cnt++; }
                if (cnt) what |= 1;
                if (c && memcmp(g_vsnap[k][1], c, (size_t)nb[k] * 64) != 0) what |= 2;
                if (*(uint8_t **)(nd->model + 0x4C) != nd->entry) what |= 4;
                if (!what)
                    continue;
                v[1] = k; v[2] = what; v[3] = first;
                if (first >= 0) { v[4] = (LONG)a[first]; v[5] = (LONG)b[first]; }
                v[6] = cnt; v[7] = nd->bone; v[8] = nd->xform != NULL; v[11] = nb[k]; v[13] = nd->parent;
                break;
            }
            /* ist das Original selbst wiederholbar? (zweimal seriell, gleiche Eingaben) */
            int stable = 1;
            for (int k = 0; k < t->n; k++)
                memcpy(g_vsnap[k][0], g_wp4x4(t->node[k].wp, 0), (size_t)nb[k] * 64);
            ((fn_pose_update)P(VA_POSE_UPDATE))(t->model, NULL, t->matrix, t->clock, t->lod_arg, t->flag);
            for (int k = 0; k < t->n; k++)
                if (memcmp(g_vsnap[k][0], g_wp4x4(t->node[k].wp, 0), (size_t)nb[k] * 64) != 0) stable = 0;
            v[12] = stable;
        }
        InterlockedIncrement(&ctl->pose_bad);
        if (!(ctl->applied & G_KEEP))
            InterlockedOr(&g_force_off, G_POSE);
    }
    return 1;
}

/* --- Statistik (nur Testschalter G_PSTAT): aendert sich die Pose ueberhaupt? */
#define ST_BITS 15
typedef struct { const void *model; uint32_t clock, hash; } StSlot;
static StSlot g_st[1u << ST_BITS];

static void stat_tree(const PoseTree *t)
{
    uint32_t h = 2166136261u;
    for (int k = 0; k < t->n; k++) {
        const PoseNode *nd = &t->node[k];
        int b = g_bonecount(nd->wp);
        if (b > nd->bones) b = nd->bones;
        if (b <= 0 || b > V_BONES)
            return;
        const uint32_t *w = (const uint32_t *)(void *)g_wp4x4(nd->wp, 0);
        for (int i = 0; i < b * 16; i++)
            h = (h ^ w[i]) * 16777619u;
    }
    InterlockedIncrement(&ctl->st_total);
    uint32_t s = (uint32_t)(((uintptr_t)t->model >> 2) * 2654435761u) >> (32 - ST_BITS);
    for (uint32_t probe = 0; probe < 64; probe++, s = (s + 1) & ((1u << ST_BITS) - 1)) {
        StSlot *e = &g_st[s];
        if (e->model == t->model) {
            if (e->clock == t->clock) {
                InterlockedIncrement(&ctl->st_repeat);
                if (e->hash == h) InterlockedIncrement(&ctl->st_repeat_same);
            } else {
                InterlockedIncrement(&ctl->st_prev);
                if (e->hash == h) InterlockedIncrement(&ctl->st_prev_same);
                e->clock = t->clock;
            }
            e->hash = h;
            return;
        }
        if (!e->model) {
            e->model = t->model; e->clock = t->clock; e->hash = h;
            return;
        }
    }
}

/* Alle offenen Auftraege abschliessen (der Haupt-Thread rechnet mit), danach
 * die im Original direkt nach dem Abtasten faelligen Freigaben nachholen. */
static void pose_drain(void)
{
    uint32_t upto = g_pt_tail;
    if (g_pt_freed == upto || g_in_drain)
        return;
    g_in_drain = 1;
    InterlockedExchange(&g_pt_count, (LONG)upto);
    while (claim_pose(0, -1)) { }
    while (g_pt_done != g_pt_count)
        _mm_pause();
    int check = (ctl->applied & G_VPOSE) != 0;
    int stat = (ctl->applied & G_PSTAT) != 0;
    for (uint32_t i = g_pt_freed; i != upto; i++) {
        const PoseTree *t = &g_pt[i & PT_MASK];
        if (stat)
            stat_tree(t);
        if (check && verify_tree(t))
            continue;
        for (int k = 0; k < t->n; k++)
            g_free_completed(t->node[k].inst);
    }
    g_pt_freed = upto;
    if (g_pm_used) { g_pm_gen++; g_pm_used = 0; }
    g_last_wp_n = 0;
    g_in_drain = 0;
}

static void pose_sync_all(void)
{
    pose_drain();
    resolve_tags(P(VA_RENDERER));
}

/* --- Auftrag aufbauen ------------------------------------------------------ */
typedef uint32_t *(__fastcall *fn_map_lookup)(void *self, void *edx, void *key);

/* Legt fuer ein Modell und seine Anhaenge fest, was 0x78E4D0 ab 0x78E61F
 * festlegen wuerde. Schreibt nichts ins Spiel; 0 = Sonderfall, dann rechnet
 * das Original wie gewohnt sofort.
 *
 * Benutzte Felder des Spiels (aus dem Originalcode abgelesen):
 *   Modell   +0x18/+0x1C  Anfang/Ende der Tabelle der Detailstufen (20 Bytes je Stufe)
 *            +0x28        Liste der Anhaenge (Ringliste, Kopf zeigt auf sich selbst)
 *            +0x34        Bezugsnummer, mit der die Detailstufen von Eltern-Modell
 *                         und Anhang aufeinander abgestimmt werden
 *            +0x4C        aktuell gewaehlte Detailstufe (Zeiger in die Tabelle)
 *   Stufe    +0  Granny-Modell-Instanz   +4  Welt-Pose   +8  lokale Pose
 *            +0xC  Daten der Stufe: +0xC Zeiger auf die Grundstellung,
 *                  +0x3C/+0x44/+0x4C Knochen-Zuordnung,
 *                  +0x54 Schalter "Grundstellung voranstellen"
 *   Anhang   +8  Versatz-Matrix   +0x48  Knochen des Eltern-Modells (-1 = keiner)
 *            +0x4C  angehaengtes Modell
 * idx = Nummer der Detailstufe des Eltern-Modells; die Stufe des Anhangs wird
 * daraus so berechnet wie im Original. */
static int plan_node(PoseTree *t, uint8_t *model, uint8_t *entry, uint32_t idx, int parent,
                     int bone, const float *offset, int flag)
{
    if (t->n >= PT_NODES || !entry)
        return 0;
    int k = t->n++;
    PoseNode *nd = &t->node[k];
    uint8_t *data = *(uint8_t **)(entry + 0xC);
    nd->inst = *(void **)entry;
    nd->wp = *(void **)(entry + 4);
    nd->lp = *(void **)(entry + 8);
    if (!nd->inst || !nd->wp || !nd->lp || !data)
        return 0;
    nd->parent = parent;
    nd->bone = bone;
    nd->model = model;
    nd->entry = entry;
    if (offset)
        memcpy(nd->offset, offset, 64);
    nd->xform = NULL;
    if (data[0x54] && !flag) {
        const uint8_t *x = *(const uint8_t *const *)(data + 0xC);
        if (!x)
            return 0;
        nd->xform = x + 8;
    }
    uint8_t *skel = g_skeleton(nd->inst);
    if (!skel)
        return 0;
    uint32_t nbones = *(uint32_t *)(skel + 4);
    nd->bones = (int)nbones;

    uint8_t *head = *(uint8_t **)(model + 0x28);
    if (!head)
        return 0;
    uint32_t p34 = *(uint32_t *)(model + 0x34);
    int guard = 0;
    for (uint8_t *node = *(uint8_t **)head; node != head; node = *(uint8_t **)node) {
        if (!node || ++guard > 16)
            return 0;
        uint8_t *child = *(uint8_t **)(node + 0x4C);
        if (!child)
            return 0;
        uint8_t *cb = *(uint8_t **)(child + 0x18);
        int32_t cnt = (int32_t)(*(uint8_t **)(child + 0x1C) - cb) / 20;
        if (cnt == 0)
            continue;                /* Anhang ohne Detailstufen: das Original ueberspringt ihn */
        if (cnt < 0)
            return 0;
        uint32_t c34 = *(uint32_t *)(child + 0x34), ci;
        if (idx >= p34) {
            ci = c34 - p34 + idx;
            if (ci >= (uint32_t)cnt) ci = (uint32_t)cnt - 1;
        } else {
            ci = (c34 >= p34 - idx) ? idx - p34 + c34 : 0;
        }
        if (ci >= (uint32_t)cnt)
            return 0;                /* hier wuerde das Original die Detailstufe neu waehlen */
        int32_t b = *(int32_t *)(node + 0x48);
        if (b != -1) {
            uint32_t ub = (uint32_t)b;
            if (*(uint32_t *)(data + 0x44) != 0 && data[0x4C] != 0)
                ub = *((fn_map_lookup)P(VA_MAP_LOOKUP))(data + 0x3C, NULL, node + 0x48);
            if (ub >= nbones)
                ub = 0;
            b = (int32_t)ub;
            if (b < 0)
                return 0;
        }
        if (!plan_node(t, child, cb + ci * 20, ci, k, b, (const float *)(void *)(node + 8), 0))
            return 0;
    }
    return 1;
}

/* Aufgerufen aus 0x78E4D0 an der Stelle 0x78E61F (Position und Detailstufe des
 * Modells stehen fest). Rueckgabe 1: Auftrag angelegt, die Funktion kehrt
 * sofort zurueck. Rueckgabe 0: Original rechnet weiter wie immer.
 * frame = Stapelrahmen (ebp) von 0x78E4D0; dort liegen die Argumente der
 * Originalfunktion ([frame+0xC] Spielzeit, [frame+0x10] gewuenschte
 * Detailstufe, [frame+0x14] Schalter "flag") und in [frame-0x90] der Zeiger
 * auf die Matrix, mit der das Original an dieser Stelle weiterrechnen wuerde. */
__attribute__((used)) int __cdecl pose_decide(uint8_t *model, uint32_t idx, uint8_t *frame)
{
    if (g_in_drain || GetCurrentThreadId() != g_main_tid)
        return 0;
    if (g_in_pass && g_job_tail != g_job_base)
        jobs_finish_verified();      /* gleich aendert sich eine Pose: erst alle offenen Verformungen abschliessen */
    if (!g_armed) {
        /* Aufruf von anderer Stelle: nur sicherstellen, dass kein Auftrag
         * fuer dieses Modell mehr offen ist */
        if (g_pm_used && pm_find(model)) {
            g_pose_sync_acc++;
            pose_sync_all();
        }
        return 0;
    }
    g_armed = 0;
    g_last_wp_n = 0;
    if (*(volatile uint8_t *)P(VA_MIRROR_FLAG)) {
        g_pose_serial_acc++;
        return 0;
    }
    if (g_pt_tail - g_pt_freed >= PT_MAXPEND || (uint32_t)g_pm_used > PM_SIZE / 4)
        pose_drain();

    PoseTree *t = &g_pt[g_pt_tail & PT_MASK];
    const float *matrix = *(const float **)(frame - 0x90);
    t->n = 0;
    t->flag = *(uint8_t *)(frame + 0x14);
    if (!matrix || !plan_node(t, model, *(uint8_t **)(model + 0x4C), idx, -1, -1, NULL, t->flag)) {
        g_pose_serial_acc++;
        return 0;
    }
    int clash = 0;
    for (int k = 0; k < t->n; k++)
        clash |= pm_put(t->node[k].model);
    if (clash) {                     /* ein Modell hat schon einen offenen Auftrag: erst alles abschliessen */
        g_pose_sync_acc++;
        pose_sync_all();
        for (int k = 0; k < t->n; k++)
            pm_put(t->node[k].model);
    }
    t->model = model;
    t->clock = *(uint32_t *)(frame + 0x0C);
    t->lod_arg = *(int *)(frame + 0x10);
    memcpy(t->matrix, matrix, 64);
    uint16_t cw;
    __asm__ volatile("fnstcw %0" : "=m"(cw));
    t->cw = cw;
    t->mxcsr = _mm_getcsr();
    for (int k = 0; k < t->n; k++) {
        const PoseNode *nd = &t->node[k];
        if (k > 0)
            *(uint8_t **)(nd->model + 0x4C) = nd->entry;   /* Detailstufe des Anhangs, wie im Original */
        g_last_wp[k] = nd->wp;
    }
    g_last_wp_n = t->n;
    g_pose_acc++;
    ctl->pose_total++;
    if ((++g_pt_tail & 3) == 0)
        InterlockedExchange(&g_pt_count, (LONG)g_pt_tail);   /* paketweise fuer die Arbeiter sichtbar */
    return 1;
}

/* ersetzt "call 0x78E4D0" in der Render-Funktion der Figuren */
static void __fastcall pose_site_hook(void *model, void *edx_unused, const float *matrix,
                                      uint32_t clock_bits, int lod, int flag)
{
    (void)edx_unused;
    g_armed = g_loop_active;
    ((fn_pose_update)P(VA_POSE_UPDATE))(model, NULL, matrix, clock_bits, lod, flag);
    g_armed = 0;
}

/* vor der Render-Funktion einer Figur: ist fuer ihr Modell noch ein Auftrag
 * offen (dieselbe Figur zweimal in einem Durchgang), erst alles abschliessen */
__attribute__((used)) void __cdecl render_touch(uint8_t *obj)
{
    uint8_t *model = *(uint8_t **)(obj + 0x10);
    if (model && pm_find(model)) {
        g_pose_sync_acc++;
        pose_sync_all();
    }
}

uint8_t *g_va_pose_resume, *g_va_pose_skip, *g_va_model_render;

/* Sprungziel des Eingriffs bei 0x78E61F. ebx = Modell, esi = Detailstufe,
 * ebp = Rahmen der Funktion; auf dem x87-Stapel liegt genau ein Wert (0.0). */
__attribute__((naked)) void pose_detour(void)
{
    __asm__(
        "pushl %ebp\n\t"
        "pushl %esi\n\t"
        "pushl %ebx\n\t"
        "call _pose_decide\n\t"
        "addl $12, %esp\n\t"
        "testl %eax, %eax\n\t"
        "jnz 1f\n\t"
        "movl 0x4C(%ebx), %eax\n\t"      /* die beiden ersetzten Befehle */
        "movl 0x0C(%eax), %ecx\n\t"
        "jmp *_g_va_pose_resume\n"
        "1:\n\t"
        "fstp %st(0)\n\t"
        "jmp *_g_va_pose_skip\n"
    );
}

/* ersetzt "call 0x7965E0" (thiscall, Argumente bleiben unberuehrt) */
__attribute__((naked)) void render_wrapper(void)
{
    __asm__(
        "cmpl $0, _g_pm_used\n\t"
        "je 1f\n\t"
        "pushl %ecx\n\t"
        "pushl %ecx\n\t"
        "call _render_touch\n\t"
        "addl $4, %esp\n\t"
        "popl %ecx\n"
        "1:\n\t"
        "jmp *_g_va_model_render\n"
    );
}

/* ersetzt "call 0x76B8D0": Warteschlange der starren Meshes wird gezeichnet */
static int __fastcall rigid_pass_hook(void *self, void *edx_unused)
{
    (void)edx_unused;
    pose_drain();
    resolve_tags((uint8_t *)self);
    return ((int (__fastcall *)(void *, void *))P(VA_RIGID_PASS))(self, NULL);
}

/* ersetzt "call 0x40DE40": Schleife ueber alle sichtbaren Figuren */
static void __fastcall actor_loop_hook(void *self, void *edx_unused)
{
    (void)edx_unused;
    int on = (ctl->applied & G_POSE) && !g_loop_active && GetCurrentThreadId() == g_main_tid;
    if (on) {
        workers_wake();
        g_loop_active = 1;
    }
    ((void (__fastcall *)(void *, void *))P(VA_ACTOR_LOOP))(self, NULL);
    if (on) {
        g_loop_active = 0;
        g_armed = 0;
        pose_sync_all();
        workers_sleep();
    }
}

static int __fastcall skinned_pass_hook(void *self, void *edx_unused)
{
    (void)edx_unused;
    int nested = g_in_pass;
    if (!nested) {
        if (ctl->applied & G_POSE)
            pose_drain();            /* die Posen der eingereihten Figuren werden jetzt gelesen */
        g_in_pass = 1;
        workers_wake();
        g_arena_used = 0;            /* alle frueheren Auftraege sind abgeschlossen */
        g_last_world_pose = NULL;
    }
    int r = ((int (__fastcall *)(void *, void *))P(VA_SKINNED_PASS))(self, NULL);
    if (!nested) {
        deform_flush_and_unlock();
        workers_sleep();
        g_in_pass = 0;
        g_pass_acc++;
    }
    return r;
}

/* ================================================================ FX ======== */
/* Starre Meshes (Waffen, Schilde, Gebaeudeteile) werden in 0x76B8D0 einzeln
 * gezeichnet. Pro Stueck setzt 0x76AFD0 fuenf Matrizen ueber den Haupt-Effekt
 * [0x107FBC0], waehrend gerade der Effekt des Materials aktiv ist. Die
 * Matrizen sind gemeinsame ("shared") Parameter aller Effekte eines Pools.
 * D3DX sucht bei jedem Setzen ueber einen nicht aktiven Effekt in der Liste
 * aller Effekte nach dem aktiven, um dort den Parameter als geaendert zu
 * markieren - das ist die teure Stelle. Wird derselbe gemeinsame Parameter
 * direkt am aktiven Effekt gesetzt, entfaellt die Suche; gespeichert wird in
 * denselben gemeinsamen Speicher, markiert wird derselbe Parameter desselben
 * Effekts. Ob zwei Parameter wirklich denselben Speicher teilen, wird beim
 * ersten Mal mit einem Probewert geprueft; sonst bleibt es beim Originalweg. */
#define FXV(obj, off) ((*(void ***)(obj))[(off) / 4])
/* Benutzte Eintraege der Funktionstabelle von ID3DXEffect (Offset):
 *   0x08 Release   0x10 GetParameterDesc   0x24 GetParameterByName
 *   0x98 SetMatrix 0x9C GetMatrix
 * Matrix-Stapel (ID3DXMatrixStack): 0x44 GetTop.
 * Felder der Parameter-Beschreibung (D3DXPARAMETER_DESC) als Feld d[]:
 *   d[0] Name, d[2] Class, d[3] Type, d[4] Zeilen, d[5] Spalten, d[6] Elemente,
 *   d[9] Flags (Bit 0 = gemeinsamer "shared"-Parameter). */
typedef HRESULT (__stdcall *fn_fx_setm)(void *fx, const char *h, const float *m);
typedef HRESULT (__stdcall *fn_fx_getm)(void *fx, const char *h, float *m);
typedef HRESULT (__stdcall *fn_fx_pdesc)(void *fx, const char *h, uint32_t *desc);
typedef const char *(__stdcall *fn_fx_byname)(void *fx, const char *parent, const char *name);
typedef ULONG (__stdcall *fn_release)(void *obj);
typedef float *(__stdcall *fn_ms_top)(void *stack);
typedef float *(__stdcall *fn_matinv)(float *out, float *det, const float *m);
static fn_matinv g_matinv;

/* Wird irgendein Effekt zerstoert, sind alle gemerkten Zuordnungen ungueltig. */
static volatile LONG g_fx_epoch = 1;
static void **g_fx_vtbl;
static fn_release g_fx_release_orig;
static LONG g_fx_fast_acc, g_fx_slow_acc;

static ULONG __stdcall my_fx_release(void *fx)
{
    ULONG r = g_fx_release_orig(fx);
    if (r == 0)
        InterlockedIncrement(&g_fx_epoch);
    return r;
}

static int fx_usable(void *active, void *master)
{
    void **vt = *(void ***)active;
    if (*(void ***)master != vt)
        return 0;
    if (g_fx_vtbl == vt)
        return 1;
    if (g_fx_vtbl)
        return 0;                    /* unbekannte zweite Effekt-Klasse: Originalweg */
    DWORD old;
    if (!VirtualProtect(&vt[2], sizeof(void *), PAGE_READWRITE, &old))
        return 0;
    g_fx_release_orig = (fn_release)vt[2];
    vt[2] = (void *)my_fx_release;
    VirtualProtect(&vt[2], sizeof(void *), old, &old);
    g_fx_vtbl = vt;
    return 1;
}

/* Sucht im aktiven Effekt den Parameter, der mit Parameter h des Haupt-Effekts
 * denselben Speicher teilt. NULL = keiner (dann Originalweg). */
static const char *fx_translate(void *master, const char *h, void *active)
{
    uint32_t d1[11], d2[11];
    if (!h || FAILED(((fn_fx_pdesc)FXV(master, 0x10))(master, h, d1)))
        return NULL;
    const char *name = (const char *)(uintptr_t)d1[0];
    /* gemeinsamer 4x4-Gleitkomma-Matrixparameter? (Class 2/3 = Matrix, Type 3 = float, Flags Bit 0 = shared) */
    if (!name || !(d1[9] & 1) || (d1[2] != 2 && d1[2] != 3) || d1[3] != 3 || d1[4] != 4 || d1[5] != 4 || d1[6] != 0)
        return NULL;
    const char *t = ((fn_fx_byname)FXV(active, 0x24))(active, NULL, name);
    if (!t || FAILED(((fn_fx_pdesc)FXV(active, 0x10))(active, t, d2)))
        return NULL;
    if (!(d2[9] & 1) || d2[2] != d1[2] || d2[3] != 3 || d2[4] != 4 || d2[5] != 4 || d2[6] != 0)
        return NULL;
    /* Probe: Wert ueber den aktiven Effekt setzen, ueber den Haupt-Effekt lesen */
    float keep[16], probe[16], back[16];
    fn_fx_getm getm = (fn_fx_getm)FXV(master, 0x9C);
    fn_fx_setm setm = (fn_fx_setm)FXV(master, 0x98);
    if (FAILED(getm(master, h, keep)))
        return NULL;
    for (int i = 0; i < 16; i++)
        probe[i] = keep[i] + (float)(i + 1) * 0.37109375f + 3.0f;
    ((fn_fx_setm)FXV(active, 0x98))(active, t, probe);
    int ok = SUCCEEDED(getm(master, h, back)) && memcmp(back, probe, 64) == 0;
    setm(master, h, keep);           /* alten Wert auf dem Originalweg zuruecksetzen */
    return ok ? t : NULL;
}

typedef struct {
    void *fx, *master;
    LONG epoch;
    const char *h[5], *t[5];
} FxMap;
static FxMap g_fxmap[64];

/* Ersatz fuer 0x76AFD0(this; effect, world), zusaetzlich mit dem aktiven Effekt.
 * Wie das Original: Welt*Ansicht, Welt*Ansicht*Projektion und die Inverse der
 * Welt-Matrix berechnen und fuenf Parameter setzen. self+0/+8 = Matrix-Stapel
 * fuer Projektion/Ansicht; self+0x10, +0x14, +0x1C, +0x30, +0x28 = die fuenf
 * Parameter-Kennungen des Haupt-Effekts (in der Reihenfolge von val[]). */
__attribute__((used)) void __cdecl fx_set(uint8_t *self, void *master, const float *world, void *active)
{
    static const uint8_t hoff[5] = { 0x10, 0x14, 0x1C, 0x30, 0x28 };
    float wv[16], wvp[16], inv[16];
    void *sv = *(void **)(self + 8), *sp = *(void **)self;
    g_matmul(wv, world, ((fn_ms_top)FXV(sv, 0x44))(sv));
    g_matmul(wvp, wv, ((fn_ms_top)FXV(sp, 0x44))(sp));
    const float *val[5] = { wvp, wv, world, world, inv };
    const char *h[5];
    for (int i = 0; i < 5; i++)
        h[i] = *(const char **)(self + hoff[i]);

    FxMap *e = NULL;
    if (active && active != master && fx_usable(active, master)) {
        e = &g_fxmap[((uintptr_t)active >> 4) & 63];
        LONG epoch = g_fx_epoch;
        if (e->fx != active || e->master != master || e->epoch != epoch || memcmp(e->h, h, sizeof(h)) != 0) {
            for (int i = 0; i < 5; i++)
                e->t[i] = fx_translate(master, h[i], active);
            memcpy(e->h, h, sizeof(h));
            e->fx = active; e->master = master; e->epoch = epoch;
        }
    }
    fn_fx_setm setm = (fn_fx_setm)FXV(master, 0x98);
    int check = (ctl->applied & G_VFX) != 0;
    for (int i = 0; i < 5; i++) {
        if (i == 4)
            g_matinv(inv, NULL, world);
        if (e && e->t[i]) {
            ((fn_fx_setm)FXV(active, 0x98))(active, e->t[i], val[i]);
            if (check) {
                float back[16];
                if (FAILED(((fn_fx_getm)FXV(master, 0x9C))(master, h[i], back)) || memcmp(back, val[i], 64) != 0) {
                    InterlockedIncrement(&ctl->fx_bad);
                    e->t[i] = NULL;
                    setm(master, h[i], val[i]);
                }
            }
            g_fx_fast_acc++;
        } else {
            setm(master, h[i], val[i]);
            g_fx_slow_acc++;
        }
    }
}

/* ersetzt "call 0x76AFD0" in der Zeichenschleife; ebx = aktiver Effekt */
__attribute__((naked)) void fx_stub(void)
{
    __asm__(
        "pushl %ebx\n\t"
        "pushl 12(%esp)\n\t"             /* world */
        "pushl 12(%esp)\n\t"             /* Haupt-Effekt */
        "pushl %ecx\n\t"                 /* this */
        "call _fx_set\n\t"
        "addl $16, %esp\n\t"
        "ret $8\n"
    );
}

/* ================================================================ BATCH ===== */
/* Die Zeichenschleife der verformten Meshes (0x76B210) fuellt einen dynamischen
 * Vertex-Puffer (512 KB) und Index-Puffer (256 KB) und zeichnet, sobald einer
 * voll ist: etwa 110 Figuren pro Stapel, ~79 Stapel pro Durchlauf, und vor
 * jedem Zeichnen wird auf die Arbeiter gewartet. Puffer und Groessen stehen in
 * vier globalen Variablen, die bei jedem Aufruf neu gelesen werden. Hier werden
 * die Puffer gegen groessere getauscht (2 MB / 1 MB); die naechste Grenze sind
 * dann die 16-Bit-Indizes (65535 Ecken pro Stapel). Gezeichnet wird dasselbe
 * in derselben Reihenfolge, nur in weniger Zeichenaufrufen. Ausschalten setzt
 * nur die Groessenangaben zurueck; legt das Spiel die Puffer neu an (z. B.
 * nach einem Geraete-Reset), wird beim naechsten Bild wieder getauscht. */
#define VA_DYN_VB       0xAE545Cu
#define VA_DYN_VB_SIZE  0xAE5468u
#define VA_DYN_IB       0xAE546Cu
#define VA_DYN_IB_SIZE  0xAE5478u
#define BATCH_VB        0x200000u
#define BATCH_IB        0x100000u
typedef HRESULT (__stdcall *fn_create_buf)(void *dev, UINT len, DWORD usage, DWORD fmt_or_fvf, DWORD pool,
                                           void **out, HANDLE *shared);
static int g_batch_was_on;

static void batch_apply(int on)
{
    void **pvb = (void **)(void *)P(VA_DYN_VB), **pib = (void **)(void *)P(VA_DYN_IB);
    uint32_t *svb = (uint32_t *)(void *)P(VA_DYN_VB_SIZE), *sib = (uint32_t *)(void *)P(VA_DYN_IB_SIZE);
    if (!*pvb || !*pib || g_held_vb || g_held_ib)
        return;
    /* Aus = Originalgroessen. Auch die Puffer selbst werden zurueckgetauscht:
     * bleibt der grosse Puffer liegen, wird bei jedem Stapel der ganze gesperrte
     * Bereich uebertragen, und das Zeichnen wird langsamer als vorher. */
    uint32_t want_vb = on ? BATCH_VB : 0x80000u, want_ib = on ? BATCH_IB : 0x40000u;
    void *dev = *(void **)(P(VA_RENDERER) + 0x2583C);
    uint32_t dv[6], di[5];
    if (!dev || FAILED(((fn_buf_getdesc)VTBL(*pvb)[13])(*pvb, dv)) || FAILED(((fn_buf_getdesc)VTBL(*pib)[13])(*pib, di)))
        return;
    if (dv[4] == want_vb && di[4] == want_ib && *svb == want_vb && *sib == want_ib)
        return;
    if (dv[4] != want_vb) {
        void *nb = NULL;                 /* CreateVertexBuffer(Laenge, Usage, FVF, Pool) */
        if (FAILED(((fn_create_buf)VTBL(dev)[26])(dev, want_vb, dv[2], dv[5], dv[3], &nb, NULL)) || !nb) {
            ctl->last_error = 107;
            return;
        }
        void *old = *pvb;
        *pvb = nb;
        ((fn_buf_unlock)VTBL(old)[2])(old);  /* Release: die Referenz des Spiels geht auf den neuen Puffer ueber */
    }
    if (di[4] != want_ib) {
        void *nb = NULL;                 /* CreateIndexBuffer(Laenge, Usage, Format, Pool) */
        if (FAILED(((fn_create_buf)VTBL(dev)[27])(dev, want_ib, di[2], di[0], di[3], &nb, NULL)) || !nb) {
            ctl->last_error = 107;
            return;
        }
        void *old = *pib;
        *pib = nb;
        ((fn_buf_unlock)VTBL(old)[2])(old);
    }
    *svb = want_vb;
    *sib = want_ib;
    ctl->batch_vb = (LONG)want_vb;
}

/* ================================================================ SCAN ====== */
/* Zielsuche der Fernkaempfer (0x513750): fuer 25 Felder des Einheitenrasters
 * (0xBA8EEC, 16x16 Felder, je Feld eine verkettete Liste Knoten = {Einheit,
 * naechster}) wird jede Einheit geprueft; die erste Pruefung ist
 * Beziehung[Besitzer der Einheit] == 3 (Feind). Stehen tausende eigene
 * Einheiten in den Feldern, besteht die Suche fast nur aus diesem Durchlaufen.
 * Hier wird pro Feld gemerkt, welche Besitzer darin vorkommen (Bitmaske). Hat
 * keiner davon die Beziehung 3 zum Suchenden, wuerde das Original jede Einheit
 * des Feldes an der ersten Pruefung verwerfen - das Feld wird uebersprungen.
 * Die Beziehungstabelle wird bei jeder Suche frisch gelesen. Eine gemerkte
 * Maske verfaellt, sobald die Liste des Feldes angefasst wird (die fuenf
 * Stellen, an denen der Spielcode die Feldadresse zum Aendern bildet) und zu
 * Beginn jedes Simulationsschritts.
 * Restrisiko: wechselt eine Einheit INNERHALB eines Simulationsschritts den
 * Besitzer, ohne dass ihr Feld angefasst wird, kann eine Suche im selben
 * Schritt sie uebersehen. Beobachtet wurde das nie (Pruefmodus VSCAN: 1,3 Mio.
 * uebersprungene Felder nachgeprueft, keine Abweichung). Trotzdem gilt die
 * Gruppe als Eingriff in die Spiellogik: im Mehrspieler nur verwenden, wenn
 * alle Mitspieler sie benutzen (sonst Stronghold2_fast_performance_only.bat). */
#define VA_GRID        0xBA8EECu
#define VA_SCAN_SITE1  0x5138EFu   /* mov eax,[ebx*4+Raster] */
#define VA_SCAN_SITE2  0x513AA1u
#define VA_TICK_CALL   0x42C79Du   /* call 0x77EF30: einmal pro Simulationsschritt, vor den Einheiten */
#define VA_TICK_FUNC   0x77EF30u
#define N_SCAN         8
static const uint32_t g_grid_writer_va[5] = { 0x788BFAu, 0x788E89u, 0x789029u, 0x78919Cu, 0x789EC5u };

uint8_t g_cell_ok[65536];           /* 1 = gemerkte Maske des Feldes gilt (Index: untere 16 Bit) */
static uint32_t g_cell_mask[256];
uint8_t *g_grid_base, *g_va_tick_orig;
static LONG g_scan_skip_acc, g_scan_walk_acc;

__attribute__((used)) void __cdecl scan_tick(void)
{
    memset(g_cell_ok, 0, 256);
}

/* head = erster Knoten des Feldes (nicht NULL), frame = Rahmen von 0x513750.
 * Rueckgabe NULL: Feld ueberspringen. */
__attribute__((used)) uint32_t *__cdecl scan_cell(uint32_t *head, uint32_t cell, uint8_t *frame)
{
    if (cell >= 256)
        return head;
    uint32_t m;
    if (g_cell_ok[cell]) {
        m = g_cell_mask[cell];
    } else {
        m = 0;
        for (const uint32_t *n = head; n; n = (const uint32_t *)(uintptr_t)n[1]) {
            uint32_t owner = *(const uint32_t *)((const uint8_t *)(uintptr_t)n[0] + 0x58);
            if (owner >= 32) { m = 0xFFFFFFFFu; break; }
            m |= 1u << owner;
        }
        g_cell_mask[cell] = m;
        g_cell_ok[cell] = 1;
    }
    const uint32_t *rel = *(const uint32_t *const *)(frame - 0xC);
    if (m == 0xFFFFFFFFu) {
        g_scan_walk_acc++;
        return head;
    }
    for (uint32_t b = m; b; b &= b - 1)
        if (rel[__builtin_ctz(b)] == 3) {
            g_scan_walk_acc++;
            return head;
        }
    if (ctl->applied & G_VSCAN) {
        /* Pruefmodus: das Feld trotzdem durchgehen - es darf kein Feind darin sein */
        for (const uint32_t *n = head; n; n = (const uint32_t *)(uintptr_t)n[1]) {
            uint32_t owner = *(const uint32_t *)((const uint8_t *)(uintptr_t)n[0] + 0x58);
            if (rel[owner] == 3) {
                InterlockedIncrement(&ctl->scan_bad);
                InterlockedOr(&g_force_off, G_SCAN);
                return head;
            }
        }
        InterlockedIncrement(&ctl->scan_checked);
    }
    g_scan_skip_acc++;
    return NULL;
}

/* ersetzt "mov eax,[ebx*4+Raster]" in der Zielsuche (ebx = Feld, ebp = Rahmen) */
__attribute__((naked)) void scan_stub(void)
{
    __asm__(
        "movl _g_grid_base, %eax\n\t"
        "movl (%eax,%ebx,4), %eax\n\t"
        "testl %eax, %eax\n\t"
        "jz 1f\n\t"
        "pushl %ecx\n\t"
        "pushl %edx\n\t"
        "pushl %ebp\n\t"
        "pushl %ebx\n\t"
        "pushl %eax\n\t"
        "call _scan_cell\n\t"
        "addl $12, %esp\n\t"
        "popl %edx\n\t"
        "popl %ecx\n"
        "1:\n\t"
        "ret\n"
    );
}

/* ersetzt "lea edi,[ecx*4+Raster]" an den Stellen, die eine Feldliste aendern
 * (ecx = Feld). Veraendert keine Flags. */
__attribute__((naked)) void grid_stub(void)
{
    __asm__(
        "pushl %eax\n\t"
        "movzwl %cx, %eax\n\t"
        "movb $0, _g_cell_ok(%eax)\n\t"
        "popl %eax\n\t"
        "movl _g_grid_base, %edi\n\t"
        "leal (%edi,%ecx,4), %edi\n\t"
        "ret\n"
    );
}

/* ersetzt "call 0x77EF30" im Simulationsschritt */
__attribute__((naked)) void tick_stub(void)
{
    __asm__(
        "pushal\n\t"
        "pushfl\n\t"
        "call _scan_tick\n\t"
        "popfl\n\t"
        "popal\n\t"
        "jmp *_g_va_tick_orig\n"
    );
}

/* ================================================================ FBAUTO ==== */
/* Feuerballiste (Klasse FireBallista, Aktualisierung 0x580C30): der Abschnitt
 * "steht still und hat keinen Befehl -> alle 60 Schritte Ziel suchen
 * (0x57F8C0) und angreifen (virtuelle Funktion +19Ch)" laeuft im Original nur,
 * wenn 0x415F20(Spieler) wahr ist, also fuer Computerspieler. Der Aufruf dieser
 * Abfrage wird hier ersetzt: fuer Computerspieler bleibt alles gleich; fuer
 * menschliche Spieler wird derselbe Such-und-Angriffs-Schritt ausgefuehrt und
 * danach wie bisher mit dem normalen Ablauf fortgefahren. Unterschiede zum
 * Computergegner: Gebaeude werden nicht von selbst angegriffen, und es wird
 * nur gesucht, wenn die Ballista noch kein Ziel hat (ein vom Spieler
 * befohlenes Ziel wird nie ueberschrieben).
 * Aendert die Spiellogik: im Mehrspieler nur, wenn alle Mitspieler es nutzen. */
#define VA_FB_GATE_CALL 0x580C6Au   /* call 0x415F20 */
#define VA_FB_IS_AI     0x415F20u
#define VA_FB_FIND      0x57F8C0u   /* thiscall(this; out*) -> Zeiger auf {Objekt, Kennung} */
#define VA_FB_VALID     0x40DC70u   /* thiscall({Objekt, Kennung}) -> gueltig? */
#define VA_FB_STILL     0x9A0878u   /* float 0.001: darunter gilt die Ballista als stehend */
uint8_t *g_va_fb_is_ai;

/* self = die Feuerballiste. Benutzte Felder (aus 0x580C30 abgelesen):
 *   +0x44   Zaehler der Simulationsschritte dieser Einheit
 *   +0xB4   laufender Befehl (0 = keiner)
 *   +0xE0   Bewegungswert (unter 0.001 = die Ballista steht)
 *   +0x198  Kennung des aktuellen Ziels (0 = kein Ziel)
 *   +0x352  Merker "steht und hat schon einmal gesucht" (wie im Original)
 *   Funktionstabelle +0x19C = Ziel zuweisen (0x57F750)
 * Ablauf wie im Original fuer Computerspieler: steht die Ballista still und hat
 * keinen Befehl, wird sofort und danach alle 60 Schritte ein Ziel gesucht -
 * hier aber nur, solange sie noch kein Ziel hat. */
__attribute__((used)) void __cdecl fb_human(uint8_t *self)
{
    ctl->fb_calls++;
    if (*(uint32_t *)(self + 0x198) != 0)
        return;                          /* hat ein Ziel */
    if (!(*(float *)(self + 0xE0) < *(float *)(void *)P(VA_FB_STILL)) || *(uint32_t *)(self + 0xB4) != 0) {
        self[0x352] = 0;                 /* bewegt sich oder hat einen Befehl */
        return;
    }
    if (*(uint32_t *)(self + 0x44) % 60u != 0 && self[0x352] != 0)
        return;
    uint32_t out[2], pair[2];
    const uint32_t *r = ((uint32_t *(__fastcall *)(void *, void *, uint32_t *))P(VA_FB_FIND))(self, NULL, out);
    pair[0] = r[0]; pair[1] = r[1];
    if (((uint8_t (__fastcall *)(void *, void *))P(VA_FB_VALID))(pair, NULL)) {
        void **vt = *(void ***)self;
        ((void (__fastcall *)(void *, void *, uint32_t, uint32_t))vt[0x19C / 4])(self, NULL, pair[0], pair[1]);
        ctl->fb_targets++;
    }
    self[0x352] = 1;
}

/* ersetzt "call 0x415F20" in 0x580C30; ecx = Spieler, esi = Ballista */
__attribute__((naked)) void fb_stub(void)
{
    __asm__(
        "call *_g_va_fb_is_ai\n\t"
        "testb %al, %al\n\t"
        "jnz 1f\n\t"
        "pushl %esi\n\t"
        "call _fb_human\n\t"
        "addl $4, %esp\n\t"
        "xorl %eax, %eax\n"
        "1:\n\t"
        "ret\n"
    );
}

/* ================================================================ EDGE ====== */
/* Das Spiel schlaegt mit der gepackten Feldnummer (Zeile*256 + Spalte) in
 * Tabellen mit 65536 Eintraegen nach, ohne die Nummer zu pruefen. Liegt eine
 * Platzierungsposition eine Zeile ueber dem oberen Kartenrand (Zeile -1,
 * Nummer 0xFFFFxx), wird ~16 MB hinter der Tabelle gelesen -> Absturz.
 * Beobachtet an zwei Stellen:
 *   0x46D3BE  mov al,[eax+0x1D712C4]        Gebiet des Feldes beim Platzieren
 *   0x77DD6B  test byte [ecx+0x1D6124C],3Fh  Punkte entlang einer Linie pruefen
 * In beiden Faellen bedeutet "0" im Original bereits "ungueltig" (die Funktion
 * gibt dann falsch zurueck). Fuer Nummern ausserhalb der Karte wird deshalb 0
 * geliefert. Gueltige Felder verhalten sich unveraendert. */
#define VA_EDGE_SITE1 0x46D3BEu
#define VA_EDGE_SITE2 0x77DD6Bu
#define VA_AREA_MAP   0x1D712C4u
#define VA_TILE_FLAGS 0x1D6124Cu
uint8_t *g_area_map, *g_tile_flags;

__attribute__((used)) void __cdecl edge_hit(void)
{
    InterlockedIncrement(&ctl->edge_hits);
}

/* ersetzt "mov al,[eax+Gebietskarte]" (eax = Feldnummer); danach folgt "and al,7Fh" */
__attribute__((naked)) void edge_stub1(void)
{
    __asm__(
        "cmpl $0x10000, %eax\n\t"
        "jae 1f\n\t"
        "pushl %edx\n\t"
        "movl _g_area_map, %edx\n\t"
        "movb (%edx,%eax), %al\n\t"
        "popl %edx\n\t"
        "ret\n"
        "1:\n\t"
        "pushal\n\t"
        "call _edge_hit\n\t"
        "popal\n\t"
        "movb $0, %al\n\t"
        "ret\n"
    );
}

/* ersetzt "test byte [ecx+Feldtabelle],3Fh" (ecx = Feldnummer); danach folgt "je" */
__attribute__((naked)) void edge_stub2(void)
{
    __asm__(
        "cmpl $0x10000, %ecx\n\t"
        "jae 1f\n\t"
        "pushl %eax\n\t"
        "movl _g_tile_flags, %eax\n\t"
        "testb $0x3F, (%eax,%ecx)\n\t"
        "popl %eax\n\t"
        "ret\n"
        "1:\n\t"
        "pushal\n\t"
        "call _edge_hit\n\t"
        "popal\n\t"
        "cmpl %ecx, %ecx\n\t"            /* Null-Flag setzen: wie "kein Bit gesetzt" */
        "ret\n"
    );
}

/* ================================================================ Schalten == */
/* g_requested = zuletzt vom Steuerblock uebernommener Wunsch (Steuer-Thread);
 * umgesetzt wird er vom Haupt-Thread in frame_hook() ueber apply_groups(). */
static volatile LONG g_requested;
static LONG g_blocked;              /* nach einer Abweichung im Pruefmodus gesperrte Gruppen */

/* Eine Gruppe umschalten, falls Wunsch und Ist-Zustand abweichen. Geschrieben
 * wird nur, wenn an allen Stellen der erwartete Gegen-Zustand steht; sonst
 * bleibt alles, wie es ist, und die Gruppe wird als nicht verfuegbar markiert. */
static LONG toggle(LONG cur, LONG want, LONG bit, const Patch *p, int n, LONG err)
{
    if (!((want ^ cur) & bit))
        return cur;
    int on = (want & bit) != 0;
    if (patches_match(p, n, !on) && patches_write(p, n, on))
        return on ? (cur | bit) : (cur & ~bit);
    ctl->last_error = err;
    ctl->available &= ~bit;
    return cur;
}

/* Wunsch-Maske umsetzen. Abhaengigkeiten: POSE, IBLOCK und IDX brauchen DEFORM
 * (IDX zusaetzlich IBLOCK); Pruefmodi gelten nur, solange ihre Gruppe aktiv ist. */
static void apply_groups(LONG want)
{
    LONG cur = ctl->applied;
    want &= (ctl->available | G_CHECKS | G_TESTS | G_VFX | G_VSCAN);
    if (!(want & G_DEFORM))
        want &= ~G_NEEDS_DEFORM;

    cur = toggle(cur, want, G_SORT, g_sort_patches, 1, 101);
    cur = toggle(cur, want, G_FX, g_fx_patches, 1, 105);
    cur = toggle(cur, want, G_SCAN, g_scan_patches, N_SCAN, 108);
    cur = toggle(cur, want, G_FBAUTO, g_fb_patches, 1, 109);
    cur = toggle(cur, want, G_EDGE, g_edge_patches, 2, 110);
    cur = (cur & ~G_BATCH) | (want & G_BATCH);     /* ohne Code-Eingriff, wirkt in frame_hook */
    /* abhaengige Gruppen vor DEFORM ausschalten, nach DEFORM einschalten */
    if (!(want & G_IBLOCK)) want &= ~G_IDX;
    if (!(want & G_IDX))    cur = toggle(cur, want, G_IDX, g_idx_patches, 1, 106);
    if (!(want & G_POSE))   cur = toggle(cur, want, G_POSE, g_pose_patches, N_POSE, 103);
    if (!(want & G_IBLOCK)) cur = toggle(cur, want, G_IBLOCK, g_ib_patches, N_IB, 104);
    cur = toggle(cur, want, G_DEFORM, g_deform_patches, N_DEFORM, 102);
    if (cur & G_DEFORM) {
        cur = toggle(cur, want, G_POSE, g_pose_patches, N_POSE, 103);
        cur = toggle(cur, want, G_IBLOCK, g_ib_patches, N_IB, 104);
        if (cur & G_IBLOCK)
            cur = toggle(cur, want, G_IDX, g_idx_patches, 1, 106);
    }
    cur = (cur & ~(G_CHECKS | G_TESTS | G_VFX | G_VSCAN))
          | ((cur & G_DEFORM) ? (want & G_VERIFY) : 0)
          | ((cur & G_POSE) ? (want & (G_VPOSE | G_TESTS)) : 0)
          | ((cur & G_FX) ? (want & G_VFX) : 0)
          | ((cur & G_SCAN) ? (want & G_VSCAN) : 0);
    g_pose_mode = cur & (G_PMAIN | G_PONE);
    g_pose_on = (cur & G_POSE) != 0;
    ctl->applied = cur;
}

/* Wird einmal pro Bild vom Haupt-Thread aufgerufen: nach der Schleife ueber
 * alle sichtbaren Figuren, vor dem Leeren der Render-Warteschlange. Das ist
 * der sichere Punkt zum Sortieren und zum Umschalten der Gruppen. */
static void __fastcall frame_hook(void *self, void *edx_unused)
{
    (void)edx_unused;
    g_main_tid = GetCurrentThreadId();
    InterlockedIncrement(&ctl->frames);
    if (ctl->applied & G_POSE)
        pose_sync_all();                   /* alle Posen fertig, bevor geleert oder umgeschaltet wird */
    if (ctl->applied & G_SORT)
        sort_visible_actors();

    ctl->jobs_frame = g_jobs_acc;          g_jobs_acc = 0;
    ctl->sync_frame = g_sync_acc;          g_sync_acc = 0;
    ctl->passes_frame = g_pass_acc;        g_pass_acc = 0;
    ctl->locks_frame = g_lock_acc;         g_lock_acc = 0;
    ctl->ib_locks_frame = g_iblock_acc;    g_iblock_acc = 0;
    ctl->workers_wanted = g_idx_acc;       g_idx_acc = 0;   /* Index-Kopien auf den Arbeitern im letzten Bild */
    ctl->pose_frame = g_pose_acc;          g_pose_acc = 0;
    ctl->pose_serial_total += g_pose_serial_acc;
    ctl->pose_sync_total += g_pose_sync_acc;
    ctl->pose_serial = g_pose_serial_acc;  g_pose_serial_acc = 0;
    ctl->pose_sync = g_pose_sync_acc;      g_pose_sync_acc = 0;
    ctl->pose_fix = g_fix_acc;             g_fix_acc = 0;
    ctl->fx_fast = g_fx_fast_acc;          g_fx_fast_acc = 0;
    ctl->fx_slow = g_fx_slow_acc;          g_fx_slow_acc = 0;
    ctl->scan_skip = g_scan_skip_acc;      g_scan_skip_acc = 0;
    ctl->scan_walk = g_scan_walk_acc;      g_scan_walk_acc = 0;

    LONG want = g_requested;
    LONG off = InterlockedExchange(&g_force_off, 0);
    if (off) {
        /* bleibt bis zum Neustart des Spiels gesperrt */
        if (off & G_DEFORM) g_blocked |= G_DEFORM | G_NEEDS_DEFORM;
        if (off & G_POSE)   g_blocked |= G_POSE | G_VPOSE | G_TESTS;
        if (off & G_SCAN)   g_blocked |= G_SCAN | G_VSCAN;
        ctl->last_error = 200 + (off & 0xFF);
    }
    want &= ~g_blocked;
    if (want != ctl->applied)
        apply_groups(want);
    if (ctl->applied & G_BATCH) {
        batch_apply(1);
        g_batch_was_on = 1;
    } else if (g_batch_was_on) {
        batch_apply(0);
        g_batch_was_on = 0;
    }

    ((void (__fastcall *)(void *, void *))P(VA_FLUSH_QUEUE))(self, NULL);
}

/* ================================================================ Diagnose == */
/* Zeichnet schwere Ausnahmen auf (Zugriffsfehler usw.), bevor das Spiel daran
 * stirbt. Der Steuerblock bleibt fuer das Messprogramm lesbar. Aendert nichts
 * am Ablauf: die Ausnahme wird unveraendert weitergereicht. */
static DWORD g_worker_tid[MAX_WORKERS];

static LONG CALLBACK crash_veh(EXCEPTION_POINTERS *x)
{
    DWORD code = x->ExceptionRecord->ExceptionCode;
    if (code < 0x80000000u || code == 0xE06D7363u)
        return EXCEPTION_CONTINUE_SEARCH;
    LONG n = InterlockedIncrement(&ctl->exc_n) - 1;
    volatile LONG *v = ctl->exc[n & 3];
    const CONTEXT *c = x->ContextRecord;
    DWORD tid = GetCurrentThreadId();
    v[0] = (LONG)code;
    v[1] = (LONG)(uintptr_t)x->ExceptionRecord->ExceptionAddress;
    v[2] = x->ExceptionRecord->NumberParameters > 0 ? (LONG)x->ExceptionRecord->ExceptionInformation[0] : -1;
    v[3] = x->ExceptionRecord->NumberParameters > 1 ? (LONG)x->ExceptionRecord->ExceptionInformation[1] : -1;
    v[4] = tid == g_main_tid;
    v[5] = -1;
    for (int i = 0; i < MAX_WORKERS; i++)
        if (g_worker_tid[i] == tid) v[5] = i;
    v[6] = (LONG)c->Eax; v[7] = (LONG)c->Ebx; v[8] = (LONG)c->Ecx; v[9] = (LONG)c->Edx;
    v[10] = (LONG)c->Esi; v[11] = (LONG)c->Edi; v[12] = (LONG)c->Ebp; v[13] = (LONG)c->Esp;
    v[14] = (LONG)c->Eip;
    v[15] = (LONG)tid;
    uint32_t stack[24];
    SIZE_T got = 0;
    memset(stack, 0, sizeof(stack));
    ReadProcessMemory(GetCurrentProcess(), (LPCVOID)(uintptr_t)c->Esp, stack, sizeof(stack), &got);
    for (int i = 0; i < 24; i++)
        v[16 + i] = (LONG)stack[i];
    return EXCEPTION_CONTINUE_SEARCH;
}

/* ================================================================ Start ===== */
/* "call alte_funktion" (5 Bytes) -> "call neue_funktion" */
static void patch_call_rel32(Patch *p, uint32_t va, uint32_t orig_target_va, void *new_target)
{
    p->va = va; p->n = 5;
    p->orig[0] = 0xE8; put32(p->orig + 1, (uint32_t)(P(orig_target_va) - (P(va) + 5)));
    p->patch[0] = 0xE8; put32(p->patch + 1, (uint32_t)((uint8_t *)new_target - (P(va) + 5)));
}

/* call dword ptr [IAT] (6 Bytes) -> call rel32; nop */
static void patch_call_iat(Patch *p, uint32_t va, uint32_t iat_va, void *new_target)
{
    p->va = va; p->n = 6;
    p->orig[0] = 0xFF; p->orig[1] = 0x15; put32(p->orig + 2, (uint32_t)(uintptr_t)P(iat_va));
    p->patch[0] = 0xE8; put32(p->patch + 1, (uint32_t)((uint8_t *)new_target - (P(va) + 5)));
    p->patch[5] = 0x90;
}

/* Baut die Tabelle aller Eingriffe auf (noch ohne etwas zu schreiben). Der
 * Kommentar an jedem Eintrag nennt Originalbefehl -> Ersatz. */
static void build_patches(void)
{
    Patch *p;

    patch_call_rel32(&g_frame_patch, VA_FRAME_CALL, VA_FLUSH_QUEUE, frame_hook);

    p = &g_sort_patches[0];
    p->va = VA_SORT_JE; p->n = 2;
    p->orig[0] = 0x74; p->orig[1] = 0x17;
    p->patch[0] = 0xEB; p->patch[1] = 0x17;

    p = &g_deform_patches[0];         /* Lock: mov edx,imm32 */
    p->va = VA_D_LOCK; p->n = 5;
    memcpy(p->orig, "\x8B\x10\x8B\x52\x2C", 5);
    p->patch[0] = 0xBA; put32(p->patch + 1, (uint32_t)(uintptr_t)my_vb_lock);

    p = &g_deform_patches[1];         /* Unlock: mov edx,imm32 */
    p->va = VA_D_UNLOCK; p->n = 5;
    memcpy(p->orig, "\x8B\x08\x8B\x51\x30", 5);
    p->patch[0] = 0xBA; put32(p->patch + 1, (uint32_t)(uintptr_t)my_vb_unlock);

    patch_call_iat(&g_deform_patches[2], VA_D_COMPOSITE, VA_IAT_COMPOSITE, my_composite);
    patch_call_iat(&g_deform_patches[3], VA_D_DEFORM, VA_IAT_DEFORM, my_deform);

    p = &g_deform_patches[4];         /* mov eax,[ecx+148h] -> mov eax,imm32; nop */
    p->va = VA_D_DRAW1; p->n = 6;
    memcpy(p->orig, "\x8B\x81\x48\x01\x00\x00", 6);
    p->patch[0] = 0xB8; put32(p->patch + 1, (uint32_t)(uintptr_t)my_draw); p->patch[5] = 0x90;

    p = &g_deform_patches[5];         /* mov edx,[eax+148h] -> mov edx,imm32; nop */
    p->va = VA_D_DRAW2; p->n = 6;
    memcpy(p->orig, "\x8B\x90\x48\x01\x00\x00", 6);
    p->patch[0] = 0xBA; put32(p->patch + 1, (uint32_t)(uintptr_t)my_draw); p->patch[5] = 0x90;

    patch_call_rel32(&g_deform_patches[6], VA_D_PASS1, VA_SKINNED_PASS, skinned_pass_hook);
    patch_call_rel32(&g_deform_patches[7], VA_D_PASS2, VA_SKINNED_PASS, skinned_pass_hook);
    patch_call_rel32(&g_deform_patches[8], VA_D_PASS3, VA_SKINNED_PASS, skinned_pass_hook);

    patch_call_rel32(&g_pose_patches[0], VA_LOOP_CALL, VA_ACTOR_LOOP, actor_loop_hook);
    patch_call_rel32(&g_pose_patches[1], VA_POSE_SITE, VA_POSE_UPDATE, pose_site_hook);
    p = &g_pose_patches[2];           /* mov eax,[ebx+4Ch]; mov ecx,[eax+0Ch] -> jmp rel32; nop */
    p->va = VA_POSE_DETOUR; p->n = 6;
    memcpy(p->orig, "\x8B\x43\x4C\x8B\x48\x0C", 6);
    p->patch[0] = 0xE9;
    put32(p->patch + 1, (uint32_t)((uint8_t *)(void *)pose_detour - (P(VA_POSE_DETOUR) + 5)));
    p->patch[5] = 0x90;
    patch_call_iat(&g_pose_patches[3], VA_RIGID_COMP, VA_IAT_COMPOSITE1, my_composite1);
    patch_call_rel32(&g_pose_patches[4], VA_R_PASS1, VA_RIGID_PASS, rigid_pass_hook);
    patch_call_rel32(&g_pose_patches[5], VA_R_PASS2, VA_RIGID_PASS, rigid_pass_hook);
    patch_call_rel32(&g_pose_patches[6], VA_R_PASS3, VA_RIGID_PASS, rigid_pass_hook);
    patch_call_rel32(&g_pose_patches[7], VA_RENDER_CALL1, VA_MODEL_RENDER, render_wrapper);
    patch_call_rel32(&g_pose_patches[8], VA_RENDER_CALL2, VA_MODEL_RENDER, render_wrapper);
    patch_call_rel32(&g_pose_patches[9], VA_RENDER_CALL3, VA_MODEL_RENDER, render_wrapper);
    patch_call_rel32(&g_fx_patches[0], VA_FX_CALL, VA_FX_FUNC, fx_stub);
    patch_call_rel32(&g_idx_patches[0], VA_IDX_CALL, VA_IDX_FUNC, my_index_copy);
    /* SCAN: 2x "mov eax,[ebx*4+Raster]", 5x "lea edi,[ecx*4+Raster]" (je 7 Bytes -> call rel32; nop; nop), 1x call */
    g_grid_base = P(VA_GRID);
    g_va_tick_orig = P(VA_TICK_FUNC);
    for (int i = 0; i < 7; i++) {
        p = &g_scan_patches[i];
        p->va = i == 0 ? VA_SCAN_SITE1 : i == 1 ? VA_SCAN_SITE2 : g_grid_writer_va[i - 2];
        p->n = 7;
        if (i < 2) { p->orig[0] = 0x8B; p->orig[1] = 0x04; p->orig[2] = 0x9D; }
        else       { p->orig[0] = 0x8D; p->orig[1] = 0x3C; p->orig[2] = 0x8D; }
        put32(p->orig + 3, (uint32_t)(uintptr_t)P(VA_GRID));
        void *target = i < 2 ? (void *)scan_stub : (void *)grid_stub;
        p->patch[0] = 0xE8;
        put32(p->patch + 1, (uint32_t)((uint8_t *)target - (P(p->va) + 5)));
        p->patch[5] = 0x90; p->patch[6] = 0x90;
    }
    patch_call_rel32(&g_scan_patches[7], VA_TICK_CALL, VA_TICK_FUNC, tick_stub);
    g_va_fb_is_ai = P(VA_FB_IS_AI);
    patch_call_rel32(&g_fb_patches[0], VA_FB_GATE_CALL, VA_FB_IS_AI, fb_stub);
    g_area_map = P(VA_AREA_MAP);
    g_tile_flags = P(VA_TILE_FLAGS);
    p = &g_edge_patches[0];           /* 8A 80 adr32 -> call rel32; nop */
    p->va = VA_EDGE_SITE1; p->n = 6;
    p->orig[0] = 0x8A; p->orig[1] = 0x80; put32(p->orig + 2, (uint32_t)(uintptr_t)P(VA_AREA_MAP));
    p->patch[0] = 0xE8; put32(p->patch + 1, (uint32_t)((uint8_t *)(void *)edge_stub1 - (P(VA_EDGE_SITE1) + 5)));
    p->patch[5] = 0x90;
    p = &g_edge_patches[1];           /* F6 81 adr32 3F -> call rel32; nop; nop */
    p->va = VA_EDGE_SITE2; p->n = 7;
    p->orig[0] = 0xF6; p->orig[1] = 0x81; put32(p->orig + 2, (uint32_t)(uintptr_t)P(VA_TILE_FLAGS)); p->orig[6] = 0x3F;
    p->patch[0] = 0xE8; put32(p->patch + 1, (uint32_t)((uint8_t *)(void *)edge_stub2 - (P(VA_EDGE_SITE2) + 5)));
    p->patch[5] = 0x90; p->patch[6] = 0x90;
    g_va_pose_resume = P(VA_POSE_RESUME);
    g_va_pose_skip = P(VA_POSE_SKIP);
    g_va_model_render = P(VA_MODEL_RENDER);

    p = &g_ib_patches[0];             /* mov eax,[ecx+2Ch]; call eax -> call rel32 */
    p->va = VA_I_LOCK; p->n = 5;
    memcpy(p->orig, "\x8B\x41\x2C\xFF\xD0", 5);
    p->patch[0] = 0xE8; put32(p->patch + 1, (uint32_t)((uint8_t *)my_ib_lock - (P(VA_I_LOCK) + 5)));

    p = &g_ib_patches[1];             /* mov eax,[edx+30h]; call eax -> call rel32 */
    p->va = VA_I_UNLOCK; p->n = 5;
    memcpy(p->orig, "\x8B\x42\x30\xFF\xD0", 5);
    p->patch[0] = 0xE8; put32(p->patch + 1, (uint32_t)((uint8_t *)my_ib_unlock - (P(VA_I_UNLOCK) + 5)));
}

/* Den einen Eingriff, der von einem fremden Thread aus gesetzt wird, nur
 * schreiben, wenn kein anderer Thread gerade genau dort ausfuehrt. */
static int install_frame_hook(void)
{
    uint8_t *site = P(VA_FRAME_CALL);
    DWORD me = GetCurrentThreadId(), pid = GetCurrentProcessId();
    for (int attempt = 0; attempt < 200; attempt++) {
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        if (snap == INVALID_HANDLE_VALUE)
            return 0;
        HANDLE held[256];
        int nheld = 0, busy = 0;
        THREADENTRY32 te;
        te.dwSize = sizeof(te);
        if (Thread32First(snap, &te)) {
            do {
                if (te.th32OwnerProcessID != pid || te.th32ThreadID == me || nheld >= 256)
                    continue;
                HANDLE h = OpenThread(THREAD_SUSPEND_RESUME | THREAD_GET_CONTEXT, FALSE, te.th32ThreadID);
                if (!h)
                    continue;
                if (SuspendThread(h) == (DWORD)-1) { CloseHandle(h); continue; }
                CONTEXT c;
                c.ContextFlags = CONTEXT_CONTROL;
                if (GetThreadContext(h, &c) && c.Eip >= (DWORD)(uintptr_t)site &&
                    c.Eip < (DWORD)(uintptr_t)site + 5)
                    busy = 1;
                held[nheld++] = h;
            } while (Thread32Next(snap, &te));
        }
        CloseHandle(snap);
        int ok = 0;
        if (!busy)
            ok = write_code(site, g_frame_patch.patch, 5);
        for (int i = 0; i < nheld; i++) { ResumeThread(held[i]); CloseHandle(held[i]); }
        if (ok)
            return 1;
        Sleep(2);
    }
    return 0;
}

/* Steuer-Thread, gestartet beim Laden der Bibliothek:
 *   1. Steuerblock anlegen, Funktionen von granny2.dll und D3DX nachschlagen
 *   2. Tabelle der Eingriffe aufbauen und pruefen, welche Gruppen zu dieser
 *      Spielversion passen ("available")
 *   3. Arbeiter-Threads starten, jeder mit eigener Kopie von granny2.dll
 *   4. den einen festen Eingriff setzen (frame_hook)
 *   5. danach nur noch alle 50 ms den Wunsch aus dem Steuerblock uebernehmen */
static DWORD WINAPI control_main(LPVOID arg)
{
    (void)arg;
    g_base = (uintptr_t)GetModuleHandleW(NULL);

    HANDLE map = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, 4096, L"Local\\SH2PerfCtl");
    if (map) {
        Ctl *c = MapViewOfFile(map, FILE_MAP_ALL_ACCESS, 0, 0, 4096);
        if (c) ctl = c;
    }
    memset(ctl, 0, sizeof(*ctl));
    ctl->magic = 0x50324853; /* 'SH2P' */
    ctl->bases[0] = (LONG)g_base;
    ctl->bases[2] = (LONG)(uintptr_t)g_self;
    AddVectoredExceptionHandler(1, crash_veh);
    ctl->version = 16;

    HMODULE gr = GetModuleHandleW(L"granny2.dll");
    if (gr) {
        g_deform = (fn_deform)GetProcAddress(gr, "_GrannyDeformVertices@24");
        g_composite = (fn_composite)GetProcAddress(gr, "_GrannyGetWorldPoseComposite4x4Array@4");
        g_bonecount = (fn_bonecount)GetProcAddress(gr, "_GrannyGetWorldPoseBoneCount@4");
        g_free_completed = (fn_free_completed)GetProcAddress(gr, "_GrannyFreeCompletedModelControls@4");
        g_set_clock = (fn_set_clock)(void *)GetProcAddress(gr, "_GrannySetModelClock@8");
        g_sample = (fn_sample)(void *)GetProcAddress(gr, "_GrannySampleModelAnimationsAccelerated@20");
        g_build_xf = (fn_build_xf)(void *)GetProcAddress(gr, "_GrannyBuildCompositeTransform4x4@8");
        g_wp4x4 = (fn_wp4x4)(void *)GetProcAddress(gr, "_GrannyGetWorldPose4x4@8");
        g_composite1 = (fn_wp4x4)(void *)GetProcAddress(gr, "_GrannyGetWorldPoseComposite4x4@8");
        g_skeleton = (fn_skeleton)(void *)GetProcAddress(gr, "_GrannyGetSourceSkeleton@4");
    }
    g_matmul = *(fn_matmul *)(void *)P(VA_IAT_MATMUL);
    g_matinv = *(fn_matinv *)(void *)P(VA_IAT_MATINV);

    build_patches();

    LONG avail = 0;
    if (!patches_match(&g_frame_patch, 1, 0)) { ctl->last_error = 1; return 0; }
    if (patches_match(g_sort_patches, 1, 0))
        avail |= G_SORT;
    if (g_matmul && g_matinv && patches_match(g_fx_patches, 1, 0))
        avail |= G_FX;
    if (patches_match(g_scan_patches, N_SCAN, 0))
        avail |= G_SCAN;
    if (patches_match(g_fb_patches, 1, 0))
        avail |= G_FBAUTO;
    if (patches_match(g_edge_patches, 2, 0))
        avail |= G_EDGE;
    avail |= G_BATCH;
    if (g_deform && g_composite && g_bonecount && patches_match(g_deform_patches, N_DEFORM, 0)) {
        g_jobs = VirtualAlloc(NULL, MAX_JOBS * sizeof(Job), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        g_arena = VirtualAlloc(NULL, ARENA_SIZE, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        g_evt_pass = CreateEventW(NULL, TRUE, FALSE, NULL);
        if (g_jobs && g_arena && g_evt_pass) {
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            /* Standard: logische Prozessoren / 2 - 1, hoechstens 8. Gemessen auf einem
             * 12-Kerner (Testszene): 5 Arbeiter 53 ms, 8 Arbeiter 50 ms, 11 Arbeiter 53 ms,
             * 16 Arbeiter 56 ms pro Bild - mehr Arbeiter bremsen den Haupt-Thread aus.
             * Die Umgebungsvariable SH2PERF_WORKERS ueberschreibt das. */
            int n = (int)si.dwNumberOfProcessors / 2 - 1;
            if (n > 8) n = 8;
            wchar_t wenv[16];
            if (GetEnvironmentVariableW(L"SH2PERF_WORKERS", wenv, 16) > 0) {
                int v = 0;
                for (const wchar_t *q = wenv; *q >= L'0' && *q <= L'9'; q++) v = v * 10 + (*q - L'0');
                if (v > 0) n = v;
            }
            if (n < 1) n = 1;
            if (n > MAX_WORKERS) n = MAX_WORKERS;
            /* pro Arbeiter eine eigene Kopie von granny2.dll neben dieser DLL */
            wchar_t src[MAX_PATH], dir[MAX_PATH], dst[MAX_PATH];
            GetModuleFileNameW(gr, src, MAX_PATH);
            GetModuleFileNameW(g_self, dir, MAX_PATH);
            wchar_t *slash = wcsrchr(dir, L'\\');
            if (slash) slash[1] = 0;
            IMAGE_DOS_HEADER *dh = (IMAGE_DOS_HEADER *)gr;
            IMAGE_NT_HEADERS *nh = (IMAGE_NT_HEADERS *)((uint8_t *)gr + dh->e_lfanew);
            g_granny_base = (uintptr_t)gr;
            g_granny_size = nh->OptionalHeader.SizeOfImage;
            ctl->bases[1] = (LONG)g_granny_base;
            ctl->bases[3] = (LONG)g_granny_size;
            for (int i = 0; i < n && ctl->workers < MAX_WORKERS; i++) {
                wchar_t num[2] = { (wchar_t)(i < 10 ? L'0' + i : L'a' + (i - 10)), 0 };
                lstrcpyW(dst, dir);
                lstrcatW(dst, L"granny_w");
                lstrcatW(dst, num);
                lstrcatW(dst, L".dll");
                CopyFileW(src, dst, TRUE);           /* vorhandene Kopie bleibt */
                HMODULE copy = LoadLibraryW(dst);
                if (!copy || copy == gr)
                    continue;
                int w = ctl->workers;
                g_worker_delta[w] = (intptr_t)((uintptr_t)copy - (uintptr_t)gr);
                if (!patch_granny_copy((uint8_t *)copy, g_worker_delta[w]))
                    g_copies_ok = 0;         /* dann bleibt POSE aus */
                if (w < 24) ctl->bases[4 + w] = (LONG)(uintptr_t)copy;
                HANDLE t = CreateThread(NULL, 512 * 1024, worker_main, (LPVOID)(uintptr_t)w, 0, &g_worker_tid[w]);
                if (t) { CloseHandle(t); ctl->workers++; }
            }
            if (ctl->workers > 0) {
                avail |= G_DEFORM;
                g_pt = VirtualAlloc(NULL, PT_RING * sizeof(PoseTree), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
                if (g_pt && g_copies_ok && g_free_completed && g_set_clock && g_sample && g_build_xf && g_wp4x4 &&
                    g_composite1 && g_skeleton && g_matmul && patches_match(g_pose_patches, N_POSE, 0))
                    avail |= G_POSE;
                if (patches_match(g_ib_patches, N_IB, 0))
                    avail |= G_IBLOCK;
                if ((avail & G_IBLOCK) && patches_match(g_idx_patches, 1, 0))
                    avail |= G_IDX;
            }
        }
    }
    ctl->available = avail;

    if (!install_frame_hook()) { ctl->last_error = 2; return 0; }
    ctl->hook_installed = 1;

    for (;;) {
        g_requested = ctl->request;
        Sleep(50);
    }
    return 0;
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        g_self = inst;
        DisableThreadLibraryCalls(inst);
        HANDLE t = CreateThread(NULL, 0, control_main, NULL, 0, NULL);
        if (t) CloseHandle(t);
    }
    return TRUE;
}
