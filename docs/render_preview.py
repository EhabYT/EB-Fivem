#!/usr/bin/env python3
"""Regenerates the EBengin preview images: the menu shell with the Executor
tab open (docs/preview.png), the Config tab (docs/preview_config.png), the
Resources tab (docs/preview_resources.png), the Menus tab
(docs/preview_menus.png) or the Gameplay tab (docs/preview_gameplay.png) -
plus the first-open start card on its own (docs/preview_splash.png, --splash)
and the FPS HUD plate over a scene stand-in (docs/preview_hud.png, --hud),
and the session key card on its own (docs/preview_key.png, --key).

Self-contained on purpose: it needs only Pillow and the repository itself. The
sidebar/button glyphs come from the project's *own* embedded Font Awesome font
(font_awesome.cpp stores it as an stb-compressed blob, decompressed here with a
port of imgui_draw.cpp's stb_decompress), so the icons are the real ones.

Every colour, size and label is read from the repository's own constants, not
invented:

  menu_style.h   the two theme ramps and every ImGuiCol_* below
  menu.h         SidebarWidth (225), SidebarButtonHeight (46), ContentPadding (8), Accent
  menu.cpp       Begin(title###id, &IsMenuOpen, NoScrollbar|NoCollapse|NoResize), SidebarItems[]
                 labels, logo 76x87 centred at CursorPosX(74.5), bottom-anchored footer
  exec.cpp       editor size (avail.x-16, avail.y-52), Execute 116x30,
                 Load from File 180x30, toolbar save and revert icons,
                 resource combo,
                 status line (Ln/Col/lines) between editor and buttons
  gui.h          PrimaryButton fill (rest #3778B5, hover #5D9CD6, press #1D5188)
  toasts.cpp     card metrics: 320 max width, 3px kind bar, 8px inner padding
  menu.cpp       drop shadow (three stacked rects), brand rule under the title
                 bar, toast stack anchored 10px off the window's bottom-right
  TextEditor.cpp GetDarkPalette(), mLeftMargin (10), mLineSpacing (1.0)
  config.cpp       pane split (avail.x / 3), the two inert switch sections and
                   the Interface prefs (including the HUD-corner combo row,
                   whose label the pane draws itself - row 259), the About
                   block lines and both of its buttons - used by the
                   --config branch only
  default.cpp      landing layout: graph height Px(60), the Copy 50x20 /
                   Clear 60x20 pair sharing a line with the heading, log
                   newest first - used by the --default branch only
  menu.cpp       key card (row 155): 460x232 card, password field 280 wide,
                   Unlock 140x30, muted gate hint - used by the --key branch
  gameplay.cpp   the Gameplay tab: bridge status line (the connected state),
                   two half-width columns of rows (toggles, key-bind buttons,
                   combos, sliders, colour chips) that scroll past the pane -
                   used by the --gameplay branch only

Two things CANNOT be faithful and are substituted, exactly as the README caption
says: Bahnschrift.ttf is a Windows-only font (a horizontally condensed DejaVu
Sans stands in for its DIN advance widths), and ImGui's layout engine is not
running, so positions follow the constants above. This is a render, not a
screenshot.

Usage:  python docs/render_preview.py             -> docs/preview.png          (Executor tab)
        python docs/render_preview.py --config    -> docs/preview_config.png   (Config tab)
        python docs/render_preview.py --resources -> docs/preview_resources.png
        python docs/render_preview.py --menus     -> docs/preview_menus.png
        python docs/render_preview.py --gameplay  -> docs/preview_gameplay.png
        python docs/render_preview.py --default   -> docs/preview_default.png  (landing tab)
        python docs/render_preview.py --splash    -> docs/preview_splash.png
        python docs/render_preview.py --hud       -> docs/preview_hud.png
        python docs/render_preview.py --key       -> docs/preview_key.png    (key card)
        (requires Pillow)
"""
import math
import os
import re
import struct
import sys
import tempfile
import zlib

from PIL import Image, ImageDraw, ImageFilter, ImageFont

REPO = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
# Which tab the shell is rendered with.  "executor" is the product shot;
# "config" shows the Interface preferences and the two inert switches, i.e. the
# pane whose labels are narrow enough to be clipped without anyone noticing.
if "--config" in sys.argv[1:]:
    TAB = "config"
elif "--resources" in sys.argv[1:]:
    TAB = "resources"
elif "--menus" in sys.argv[1:]:
    TAB = "menus"
elif "--gameplay" in sys.argv[1:]:
    TAB = "gameplay"
elif "--splash" in sys.argv[1:]:
    TAB = "splash"
elif "--hud" in sys.argv[1:]:
    TAB = "hud"
elif "--default" in sys.argv[1:]:
    TAB = "default"
elif "--key" in sys.argv[1:]:
    TAB = "key"
else:
    TAB = "executor"
OUT = os.path.join(REPO, "docs", {"executor": "preview.png",
                                  "config": "preview_config.png",
                                  "resources": "preview_resources.png",
                                  "menus": "preview_menus.png",
                                  "gameplay": "preview_gameplay.png",
                                  "splash": "preview_splash.png",
                                  "hud": "preview_hud.png",
                                  "default": "preview_default.png",
                                  "key": "preview_key.png"}[TAB])

S = 2  # DPI scale: ImGui would render the same at 2x

# ---------------------------------------------------------------------------
# the project's embedded Font Awesome font (font_awesome.cpp, stb-compressed)
# ---------------------------------------------------------------------------
def _in2(d, x): return (d[x] << 8) + d[x + 1]
def _in3(d, x): return (d[x] << 16) + _in2(d, x + 1)
def _in4(d, x): return (d[x] << 24) + _in3(d, x + 1)


def extract_icon_font():
    """Decompress font_awesome.cpp's blob; returns a path to a real .ttf."""
    # UI: row 255 - close font_awesome.cpp deterministically so python -W error
    # emits no ResourceWarning on shutdown.
    with open(os.path.join(REPO, "font_awesome.cpp"), encoding="utf-8", errors="replace") as fh:
        src = fh.read()
    size = int(re.search(r"font_awesome_size\s*=\s*(\d+)", src).group(1))
    vals = [int(v, 16) for v in re.findall(r"0x([0-9a-fA-F]{8})", src[src.index("font_awesome_data"):])]
    blob = b"".join(struct.pack("<I", v) for v in vals)[:size]

    # stb_decompress, ported from imgui/imgui_draw.cpp
    assert _in4(blob, 0) == 0x57BC0000, "stb magic fehlt"
    assert _in4(blob, 4) == 0
    olen = (blob[8] << 24) + (blob[9] << 16) + (blob[10] << 8) + blob[11]

    def match(out, s, length):
        for k in range(length):
            out.append(out[s + k])

    out, p = bytearray(), 16
    while True:
        old, b0 = p, blob[p]
        if b0 >= 0x20:
            if b0 >= 0x80:
                match(out, len(out) - blob[p + 1] - 1, b0 - 0x80 + 1); p += 2
            elif b0 >= 0x40:
                match(out, len(out) - (_in2(blob, p) - 0x4000 + 1), blob[p + 2] + 1); p += 3
            else:
                L = b0 - 0x20 + 1; out.extend(blob[p + 1:p + 1 + L]); p += 1 + L
        else:
            if b0 >= 0x18:
                match(out, len(out) - (_in3(blob, p) - 0x180000 + 1), blob[p + 3] + 1); p += 4
            elif b0 >= 0x10:
                match(out, len(out) - (_in3(blob, p) - 0x100000 + 1), _in2(blob, p + 3) + 1); p += 5
            elif b0 >= 0x08:
                L = _in2(blob, p) - 0x0800 + 1; out.extend(blob[p + 2:p + 2 + L]); p += 2 + L
            elif b0 == 0x07:
                L = _in2(blob, p + 1) + 1; out.extend(blob[p + 3:p + 3 + L]); p += 3 + L
            elif b0 == 0x06:
                match(out, len(out) - (_in3(blob, p + 1) + 1), blob[p + 4] + 1); p += 5
            elif b0 == 0x04:
                match(out, len(out) - (_in3(blob, p + 1) + 1), _in2(blob, p + 4) + 1); p += 6
        if p == old:
            assert blob[p] == 0x05 and blob[p + 1] == 0xFA, "unerwarteter Terminator"
            assert len(out) == olen
            assert zlib.adler32(bytes(out), 1) == _in4(blob, p + 2), "Adler32 passt nicht"
            fd, path = tempfile.mkstemp(suffix=".ttf")
            os.write(fd, bytes(out)); os.close(fd)
            return path
        assert len(out) <= olen


# ---------------------------------------------------------------------------
# colours - menu_style.h, two ramps / six stops
#   interactive (light): #5D9CD6 accent -> #3778B5 hover -> #1D5188 pressed
#   surfaces   (navy)  : #2A4A7B title  -> #1F3A61 panel -> #14263F canvas
# ---------------------------------------------------------------------------
def RGBA(r, g, b, a=255): return (r, g, b, a)
def ABGR(v): return (v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF)
def blend(fg, bg):
    a = fg[3] / 255.0
    return tuple(int(round(fg[i] * a + bg[i] * (1 - a))) for i in range(3)) + (255,)

C_TITLE_BG   = RGBA(42, 74, 123)     # ImGuiCol_TitleBg / _Active   #2A4A7B
C_WINDOW_BG  = RGBA(20, 38, 63)      # ImGuiCol_WindowBg            #14263F
C_BUTTON     = RGBA(31, 58, 97)      # ImGuiCol_Button              #1F3A61
C_BUTTON_ACT = RGBA(29, 81, 136)     # ImGuiCol_ButtonActive        #1D5188
C_PRIMARY    = RGBA(55, 120, 181)     # Gui::PrimaryButton rest      #3778B5
C_ACCENT     = RGBA(93, 156, 214)    # Menu::Accent / SliderGrab    #5D9CD6
C_FRAME_BG   = RGBA(31, 58, 97)      # ImGuiCol_FrameBg             #1F3A61
C_BORDER     = RGBA(42, 74, 123)     # ImGuiCol_Border / _Separator #2A4A7B
C_TEXT       = RGBA(255, 255, 255)   # ImGuiCol_Text (default, not overridden)
C_MUTED_BRAND = RGBA(125, 175, 225)  # ColMuted token, row 147 (was accent@153)
C_RAIL     = RGBA(16, 31, 52)      # sidebar CellBg: WindowBg darkened 18%
C_SCROLL   = RGBA(42, 74, 123)     # ImGuiCol_ScrollbarGrab (raised navy)

# TextEditor.cpp GetDarkPalette(); Background/LineNumber are theme colours.
P = {
    "default":    RGBA(224, 224, 224),
    "keyword":    ABGR(0xFFD69C56),
    "number":     ABGR(0xFF00FF00),
    "string":     ABGR(0xFF7070E0),
    "charlit":    ABGR(0xFF70A0E0),
    "punct":      ABGR(0xFFFFFFFF),
    "preproc":    ABGR(0xFF408080),
    "ident":      ABGR(0xFFAAAAAA),
    "knownident": ABGR(0xFF9BC64D),
    "preprocid":  ABGR(0xFFC040A0),
    "comment":    ABGR(0xFF206020),
    "mlcomment":  ABGR(0xFF406020),
    "bg":         RGBA(31, 58, 97),      # #1F3A61
    "cursor":     ABGR(0xFFE0E0E0),
    "lineno":     RGBA(93, 156, 214),    # #5D9CD6
    "cline_inact": ABGR(0x40808080),
    "cline_edge":  ABGR(0x40A0A0A0),
}

# ---------------------------------------------------------------------------
# metrics from the source
# ---------------------------------------------------------------------------
FONT_SIZE, ICON_SIZE = 20, 19
FRAME_PAD_X, FRAME_PAD_Y = 8, 6
WIN_PAD, ITEM_SPACING_X, ITEM_SPACING_Y = 8, 8, 4

W, H = 900, 540                                  # style.WindowMinSize
TITLE_H = FONT_SIZE + FRAME_PAD_Y * 2            # 32
LINE_H = TITLE_H
LINE_ADV = LINE_H + ITEM_SPACING_Y               # 36
SIDEBAR_W, SIDEBAR_BTN = 225.0, 46.0
CONTENT_PAD = 8.0                                # Menu::ContentPadding

CY0, CY1 = TITLE_H + WIN_PAD, H - WIN_PAD
SX0, SX1 = WIN_PAD, int(WIN_PAD + SIDEBAR_W)
CX0, CX1 = SX1 + 1 + int(CONTENT_PAD), W - WIN_PAD

# Bahnschrift is DIN-narrow; condense the substitute text font to match its
# advance widths.  The real Font Awesome glyphs are NOT condensed.
CONDENSE = 0.86
TEXT_FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

# ---------------------------------------------------------------------------
# Lua tokeniser - TextEditor.cpp LanguageDefinition::Lua()
# ---------------------------------------------------------------------------
LUA_KEYWORDS = {"and","break","do","else","elseif","end","false","for","function",
                "if","in","local","nil","not","or","repeat","return","then","true",
                "until","while"}
TOKEN_RES = [
    (re.compile(r'L?"(\\.|[^"])*"'), "string"),
    (re.compile(r"'[^']*'"), "string"),
    (re.compile(r"0[xX][0-9a-fA-F]+[uU]?[lL]?[lL]?"), "number"),
    (re.compile(r"[+-]?([0-9]+([.][0-9]*)?|[.][0-9]+)([eE][+-]?[0-9]+)?[fF]?"), "number"),
    (re.compile(r"[+-]?[0-9]+[Uu]?[lL]?[lL]?"), "number"),
    (re.compile(r"[a-zA-Z_][a-zA-Z0-9_]*"), "ident"),
    (re.compile(r"[{}!%^&*()+=~|<>?/;,.:#[\]\-]"), "punct"),
]
# LanguageDefinition::Lua() has its mIdentifiers loop commented out, so nothing
# is ever coloured KnownIdentifier - print/ipairs/tostring stay plain grey.


def colorize(lines):
    out, in_ml = [], False
    for line in lines:
        runs, i, n = [], 0, len(line)
        while i < n:
            if in_ml:
                e = line.find("]]", i)
                if e == -1: runs.append((line[i:], "mlcomment")); i = n
                else: runs.append((line[i:e+2], "mlcomment")); i = e+2; in_ml = False
                continue
            if line.startswith("--[[", i):
                e = line.find("]]", i+4)
                if e == -1: runs.append((line[i:], "mlcomment")); i = n; in_ml = True
                else: runs.append((line[i:e+2], "mlcomment")); i = e+2
                continue
            if line.startswith("--", i): runs.append((line[i:], "comment")); i = n; continue
            if line[i].isspace():
                j = i
                while j < n and line[j].isspace(): j += 1
                runs.append((line[i:j], "default")); i = j; continue
            for rx, key in TOKEN_RES:
                m = rx.match(line, i)
                if m and m.end() > i:
                    txt = m.group(0)
                    if key == "ident" and txt in LUA_KEYWORDS: key = "keyword"
                    runs.append((txt, key)); i = m.end(); break
            else:
                runs.append((line[i], "default")); i += 1
        out.append(runs)
    return out


SAMPLE = [
    '-- EBengin | Lua executor',
    'local players = GetActivePlayers()',
    '',
    'for _, id in ipairs(players) do',
    '    local ped = GetPlayerPed(id)',
    '    if DoesEntityExist(ped) then',
    '        print("player " .. tostring(id))',
    '    end',
    'end',
    '',
    'TriggerServerEvent("EB:sync", 0x1F, 3.14)',
]

# ---------------------------------------------------------------------------
# canvas
# ---------------------------------------------------------------------------
fa_path = extract_icon_font()
f_ui = ImageFont.truetype(TEXT_FONT, int(FONT_SIZE * S))
f_icon = ImageFont.truetype(fa_path, int(ICON_SIZE * S))

img = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
d = ImageDraw.Draw(img)
SURF = img          # alpha-composite target of T(); the splash branch swaps it


def R(x0, y0, x1, y1, fill):
    d.rectangle([x0*S, y0*S, x1*S-1, y1*S-1], fill=fill)


def _run(s, font, fill, condense):
    bb = font.getbbox(s, anchor="la")
    adv = int(font.getlength(s))
    h = bb[3] + 2
    tmp = Image.new("RGBA", (adv + 2, h), (0, 0, 0, 0))
    ImageDraw.Draw(tmp).text((0, 0), s, font=font, fill=fill, anchor="la")
    cw = int(adv * condense)
    return tmp.resize((cw + 2, h), Image.LANCZOS), cw


def T(x, y, s, fill, font=f_ui, condense=CONDENSE):
    tmp, _ = _run(s, font, fill, condense)
    SURF.alpha_composite(tmp, (int(round(x*S)), int(round(y*S))))


def TW(s, font=f_ui, condense=CONDENSE):
    return font.getlength(s) * condense / S


def wrap_text(s, w):
    """ImGui's word wrap (TextWrapped / CalcTextSize with wrap_width)."""
    lines, cur = [], ""
    for wd in s.split():
        cand = (cur + " " + wd).strip()
        if cur == "" or TW(cand) <= w:
            cur = cand
        else:
            lines.append(cur)
            cur = wd
    lines.append(cur)
    return lines


if TAB == "hud":
    # ------------------------------------------------------------------
    # main.cpp: while the overlay is closed and Settings::Current.Hud is
    # on, Menu::RenderHud() draws the sidebar's FPS line plus the Remade : by EB
    # credit line on the background
    # draw list - over the game scene, under any window.  The scene is
    # arbitrary in game, so this render uses a mid-tone stand-in that lets
    # the 63%-alpha plate read the way it does over a bright frame.
    # ------------------------------------------------------------------
    SCENE = RGBA(34, 44, 58)
    FW, FH = W + 2 * 28, H + 2 * 28
    canvas = Image.new("RGBA", (FW * S, FH * S), SCENE)
    d = ImageDraw.Draw(canvas)
    SURF = canvas

    HUD = "FPS 144  |  6.9 ms"
    CREDIT = "Remade : by EB"      # menu.cpp: second plate line, muted brand
    UPDATED = "Fully updated since 2026"   # UI: row 252 - third plate line
    assert TW(HUD) <= FW - 40, "hud line clipped"
    assert TW(CREDIT) <= FW - 40, "hud credit clipped"
    assert TW(UPDATED) <= FW - 40, "hud updated clipped"
    ts_w = max(TW(HUD), TW(CREDIT), TW(UPDATED))
    adv = FONT_SIZE + ITEM_SPACING_Y      # GetTextLineHeightWithSpacing()
    plate_h = 2 * adv + FONT_SIZE         # three lines
    pad, pos = 6.0, (10.0, 10.0)
    plate = Image.new("RGBA", (FW * S, FH * S), (0, 0, 0, 0))
    ImageDraw.Draw(plate).rounded_rectangle(
        [(pos[0] - pad) * S, (pos[1] - pad) * S,
         (pos[0] + ts_w + pad) * S - 1, (pos[1] + plate_h + pad) * S - 1],
        radius=6 * S, fill=(12, 18, 28, 220))   # row 147: AA backing alpha
    canvas.alpha_composite(plate)
    d = ImageDraw.Draw(canvas)
    T(pos[0], pos[1], HUD, C_TEXT)             # row 147: FPS line white, not accent
    # credit + status ink: opaque AA muted token (row 147 / row 252)
    T(pos[0], pos[1] + adv, CREDIT, (125, 175, 225))
    T(pos[0], pos[1] + 2 * adv, UPDATED, (125, 175, 225))

    canvas.save(OUT, optimize=True)
    os.unlink(fa_path)
    print("geschrieben:", OUT, "(hud)", os.path.getsize(OUT), "Bytes", canvas.size)
    sys.exit(0)

if TAB == "splash":
    # ------------------------------------------------------------------
    # menu.cpp RenderSplash(): on the first open after inject the branded
    # start card replaces the shell.  Standalone canvas: desktop background
    # plus one centred, rounded card - no sidebar, no title bar.
    # ------------------------------------------------------------------
    MC, RADc = 28, 10
    HINT1 = "Interface-level: no game state is read or written."
    HINT2 = "INSERT toggles this overlay at any time."  # code formats
    # KeyName(bound key); the preview depicts the default binding, INSERT.
    # A printable binding (hand-edited ini only, row 210) gets the qualified
    # variant "(not while typing in a text field)" instead.
    def wrap(t, maxw):
        lines, cur = [], ""
        for w in t.split(" "):
            test = (cur + " " + w).strip()
            if cur and TW(test) > maxw:
                lines.append(cur); cur = w
            else:
                cur = test
        lines.append(cur)
        return lines
    HINT1L, HINT2L = wrap(HINT1, 460.0 - 16), wrap(HINT2, 460.0 - 16)
    HINT2P = wrap("0 toggles this overlay (not while typing in a text field).",
                  460.0 - 16)
    ADV = FONT_SIZE + ITEM_SPACING_Y
    CWc = 460.0
    # UI: row 228 / row 251 - 312 base height includes the "Fully updated since 2026" line
    CHc = 312.0 + (len(HINT1L) + len(HINT2L) - 2) * ADV
    CHw = 312.0 + (len(HINT1L) + len(HINT2P) - 2) * ADV   # worst-case height
    FW, FH = W + 2 * MC, H + 2 * MC
    canvas = Image.new("RGBA", (FW * S, FH * S), (12, 18, 28, 255))
    OX, OY = (FW - CWc) / 2, (FH - CHc) / 2

    # three-rect drop shadow, same recipe the shell chrome uses
    sh = Image.new("RGBA", (FW * S, FH * S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle(
        [OX * S, OY * S, (OX + CWc) * S - 1, (OY + CHc) * S - 1],
        radius=RADc * S, fill=(0, 0, 0, 150))
    sh = sh.filter(ImageFilter.GaussianBlur(9 * S))
    canvas.alpha_composite(sh, (0, int(12 * S)))

    # R()/T() below draw onto the canvas, not onto the (unused) shell surface
    d = ImageDraw.Draw(canvas)
    SURF = canvas
    d.rounded_rectangle([OX * S, OY * S, (OX + CWc) * S - 1, (OY + CHc) * S - 1],
                        radius=RADc * S, fill=C_WINDOW_BG)
    d.rounded_rectangle([OX * S, OY * S, (OX + CWc) * S - 1, (OY + CHc) * S - 1],
                        radius=RADc * S, outline=C_BORDER, width=S)

    CREDIT = "Remade : by EB"
    UPDATED = "Fully updated since 2026"
    BTN = "Continue"
    for t in (CREDIT, UPDATED, BTN):
        assert TW(t) <= CWc - 16, "splash line clipped: " + t
    # UI: row 228 - the code wraps the hints at word boundaries, centres each
    # line and grows the card per extra line; prove the worst case (qualified
    # printable sentence) fits both the card width and the grown height.
    for ln in HINT1L + HINT2L + HINT2P:
        assert TW(ln) <= CWc - 16, "splash wrapped line clipped: " + ln
    assert len(HINT2P) <= 2, "printable hint needs more than two lines"

    ly = OY + 18
    lg = Image.open(os.path.join(REPO, "EBengin.png")).convert("RGBA")
    lg = lg.resize((int(110 * S), int(127 * S)), Image.LANCZOS)
    canvas.alpha_composite(lg, (int((OX + (CWc - 110) / 2) * S), int(ly * S)))
    ly += 127 + ITEM_SPACING_Y
    T(OX + (CWc - TW(CREDIT)) / 2, ly, CREDIT, C_MUTED_BRAND)
    ly += FONT_SIZE + ITEM_SPACING_Y
    T(OX + (CWc - TW(UPDATED)) / 2, ly, UPDATED, C_MUTED_BRAND)
    ly += FONT_SIZE + ITEM_SPACING_Y
    ly += ITEM_SPACING_Y                              # ImGui::Spacing()
    R(OX + 8, ly, OX + CWc - 8, ly + 1, C_BORDER)     # Gui::Seperator
    ly += 1 + ITEM_SPACING_Y
    ly += ITEM_SPACING_Y                              # ImGui::Spacing()
    for ln in HINT1L:
        T(OX + (CWc - TW(ln)) / 2, ly, ln, C_TEXT)
        ly += FONT_SIZE + ITEM_SPACING_Y
    for ln in HINT2L:
        T(OX + (CWc - TW(ln)) / 2, ly, ln, C_TEXT)
        ly += FONT_SIZE + ITEM_SPACING_Y
    # worst-case height budget: with the qualified variant wrapped to two
    # lines the card grows to CHw, and the content must still end inside it
    assert ly + (len(HINT2P) - len(HINT2L)) * ADV + ITEM_SPACING_Y + 30 \
        <= OY + CHw - 8, "splash card too short for a wrapped hint"
    ly += ITEM_SPACING_Y                              # ImGui::Spacing()
    bx, BW, BH = OX + (CWc - 140) / 2, 140.0, 30.0
    d.rounded_rectangle([bx * S, ly * S, (bx + BW) * S - 1, (ly + BH) * S - 1],
                        radius=6 * S, fill=C_PRIMARY)
    d.rounded_rectangle([(bx + 1) * S, (ly + 1) * S, (bx + BW - 1) * S - 1,
                         (ly + BH / 2) * S - 1], radius=6 * S,
                        fill=blend((255, 255, 255, 26), C_PRIMARY))
    T(bx + (BW - TW(BTN)) / 2, ly + (BH - FONT_SIZE) / 2, BTN, C_TEXT)
    ly += BH
    assert ly <= OY + CHc - 8, "splash card overflows: %.1f" % ly

    canvas.save(OUT, optimize=True)
    os.unlink(fa_path)
    print("geschrieben:", OUT, "(splash)", os.path.getsize(OUT), "Bytes", canvas.size)
    sys.exit(0)

# ------------------------------------------------------------------
# menu.cpp RenderKey() (row 155): the session key card replaces splash
# and shell until the key matches.  Standalone canvas, same recipe as
# the splash card; the input is depicted empty (password field).
# ------------------------------------------------------------------
if TAB == "key":
    MC, RADk = 28, 10
    CWk, CHk = 460.0, 232.0
    FW, FH = W + 2 * MC, H + 2 * MC
    canvas = Image.new("RGBA", (FW * S, FH * S), (12, 18, 28, 255))
    OX, OY = (FW - CWk) / 2, (FH - CHk) / 2

    sh = Image.new("RGBA", (FW * S, FH * S), (0, 0, 0, 0))
    ImageDraw.Draw(sh).rounded_rectangle(
        [OX * S, OY * S, (OX + CWk) * S - 1, (OY + CHk) * S - 1],
        radius=RADk * S, fill=(0, 0, 0, 150))
    sh = sh.filter(ImageFilter.GaussianBlur(9 * S))
    canvas.alpha_composite(sh, (0, int(12 * S)))

    d = ImageDraw.Draw(canvas)
    SURF = canvas
    d.rounded_rectangle([OX * S, OY * S, (OX + CWk) * S - 1, (OY + CHk) * S - 1],
                        radius=RADk * S, fill=C_WINDOW_BG)
    d.rounded_rectangle([OX * S, OY * S, (OX + CWk) * S - 1, (OY + CHk) * S - 1],
                        radius=RADk * S, outline=C_BORDER, width=S)

    def C(text, col, cy):
        T(OX + (CWk - TW(text)) / 2, cy, text, col)
        return cy + LINE_ADV

    y = OY + 16
    y = C("EBengin", C_ACCENT, y)
    y = C("This overlay is key-protected.", C_TEXT, y)
    y += ITEM_SPACING_Y
    R(OX + 8, y, OX + CWk - 8, y + 1, C_BORDER)      # Gui::Seperator
    y += 1 + ITEM_SPACING_Y

    iw, fh = 280.0, FONT_SIZE + FRAME_PAD_Y * 2
    ix = OX + (CWk - iw) / 2
    R(ix, y, ix + iw, y + fh, C_FRAME_BG)
    d.rectangle([ix * S, y * S, (ix + iw) * S - 1, (y + fh) * S - 1],
                outline=C_BORDER, width=S)
    y += fh + ITEM_SPACING_Y

    bw = 140.0
    bx = OX + (CWk - bw) / 2
    d.rounded_rectangle([bx * S, y * S, (bx + bw) * S - 1, (y + 30) * S - 1],
                        radius=6 * S, fill=C_PRIMARY)
    d.rounded_rectangle([(bx + 1) * S, (y + 1) * S, (bx + bw - 1) * S - 1, (y + 15) * S - 1],
                        radius=6 * S, fill=blend((255, 255, 255, 26), C_PRIMARY))
    T(bx + (bw - TW("Unlock")) / 2, y + (30 - FONT_SIZE) / 2, "Unlock", C_TEXT)
    y += 30 + ITEM_SPACING_Y

    C("Local gate - no server is contacted.", C_MUTED_BRAND, y)

    canvas.save(OUT, optimize=True)
    os.unlink(fa_path)
    print("geschrieben:", OUT, "(key)", os.path.getsize(OUT), "Bytes", canvas.size)
    sys.exit(0)

# window + title bar (WindowTitleAlign 0,0.5; NoCollapse, p_open = &IsMenuOpen:
# row 144 added the close button, row 145 the tab name in the title)
R(0, 0, W, H, C_WINDOW_BG)
R(SX0, CY0, SX1 + 1, CY1, C_RAIL)          # nav rail: sidebar cell, TableSetBgColor
R(0, 0, W, TITLE_H, C_TITLE_BG)
TITLE = {"default": "EBengin", "executor": "EBengin - Executor",
         "resources": "EBengin - Resources", "menus": "EBengin - Menus",
         "gameplay": "EBengin - Gameplay", "config": "EBengin - Config"}[TAB]
T(WIN_PAD, (TITLE_H - FONT_SIZE) / 2, TITLE, C_TEXT)
# close button cross at the right end of the title bar (ImGui p_open glyph;
# drawn as two strokes - the renderer font has no multiplication sign)
_cx1, _cy1 = W - WIN_PAD - 9, (TITLE_H - 8) / 2
_cx2, _cy2 = W - WIN_PAD - 2, (TITLE_H + 8) / 2
d.line([(_cx1 * S, _cy1 * S), (_cx2 * S, _cy2 * S)], fill=C_TEXT, width=S)
d.line([(_cx1 * S, _cy2 * S), (_cx2 * S, _cy1 * S)], fill=C_TEXT, width=S)

# brand rule under the title bar (menu.cpp): accent -> pressed blue, left to right
for _x in range(W):
    _t = _x / (W - 1.0)
    R(_x, TITLE_H, _x + 1, TITLE_H + 2,
      tuple(int(round(C_ACCENT[i] + (C_BUTTON_ACT[i] - C_ACCENT[i]) * _t)) for i in range(3)) + (255,))

# 2-column table: BordersInnerV, SizingFixedFit, NoPadOuterX, CellPadding (0,0)
R(SX1, CY0, SX1 + 1, CY1, C_BORDER)

# sidebar: logo centred ((225-76)/2 = 74.5 since row 161) at CursorPosY + 9
logo = Image.open(os.path.join(REPO, "EBengin.png")).convert("RGBA")
logo = logo.resize((int(76*S), int(87*S)), Image.LANCZOS)
img.alpha_composite(logo, (int((SX0+74.5)*S), int((CY0+9)*S)))

SIDEBAR = [("\uf121", " Executor"), ("\uf019", " Resources"),
           ("\uf02d", " Menus"),    ("\uf140", " Gameplay"),
           ("\uf085", " Config")]
ACTIVE = {"executor": 0, "resources": 1, "menus": 2, "gameplay": 3, "config": 4,
          "default": -1}[TAB]   # the landing tab has no sidebar row

sep_y = 170
R(SX0, sep_y, SX1, sep_y + 1, C_BORDER)
by = sep_y + 1
for i, (glyph, label) in enumerate(SIDEBAR):
    R(SX0, by, SX1, by + SIDEBAR_BTN, C_BUTTON_ACT if i == ACTIVE else C_BUTTON)
    if i == ACTIVE:
        # accent wash left -> right over the pressed colour (menu.cpp, alpha 22->0)
        for _x in range(int(SIDEBAR_W)):
            a = 22 * (1 - _x / (SIDEBAR_W - 1)) / 255.0
            R(SX0 + _x, by, SX0 + _x + 1, by + SIDEBAR_BTN,
              tuple(int(round(C_BUTTON_ACT[k] + (C_ACCENT[k] - C_BUTTON_ACT[k]) * a))
                    for k in range(3)) + (255,))
    if i == ACTIVE:
        R(SX0, by, SX0 + 3, by + SIDEBAR_BTN, C_ACCENT)      # selected-tab marker
    ty = by + (SIDEBAR_BTN - FONT_SIZE) / 2
    ix = SX0 + FRAME_PAD_X
    T(ix, ty + (FONT_SIZE - ICON_SIZE) / 2, glyph, C_TEXT, f_icon, 1.0)
    T(ix + TW(glyph, f_icon, 1.0), ty, label, C_TEXT)
    by += SIDEBAR_BTN
    R(SX0, by, SX1, by + 1, C_BORDER)
    by += 1

# footer: bottom-anchored, each line centred in the sidebar column
# UI: row 251 - menu.cpp steps by GetTextLineHeightWithSpacing() (FONT_SIZE +
# ITEM_SPACING_Y) across 5 lines including "Fully updated since 2026".
FOOTER_ADV = FONT_SIZE + ITEM_SPACING_Y
FOOTER_TOP = H - WIN_PAD - 5 * FOOTER_ADV
FOOTER = [("FPS 144  |  6.9 ms", C_ACCENT),
          ("No license check.", C_TEXT),
          ("Build Date: Oct 22 2026", C_TEXT),
          ("Fully updated since 2026", C_MUTED_BRAND),
          ("Remade : by EB", C_MUTED_BRAND)]
for k, (line, col) in enumerate(FOOTER):
    assert TW(line) <= SIDEBAR_W, "Footer ueberlaeuft die Sidebar: %s" % line
    T(SX0 + (SIDEBAR_W - TW(line)) / 2, FOOTER_TOP + k * FOOTER_ADV, line, col)

if TAB == "executor":
    # content column: Executor::Render()
    T(CX0, CY0 + (LINE_H - FONT_SIZE) / 2, "Executor", C_TEXT)
    T(CX0 + 0.7, CY0 + (LINE_H - FONT_SIZE) / 2, "Executor", C_TEXT)  # row 151 faux bold
    y = CY0 + LINE_ADV
    R(CX0, y, CX1, y + 1, C_BORDER)
    y += 1 + ITEM_SPACING_Y

    # editor toolbar (exec.cpp): icon buttons for undo/redo/copy/paste/clear/save
    TB = 26
    # undo/redo/copy sit inside BeginDisabled on a fresh buffer (nothing to
    # undo, redo or copy): BeginDisabled multiplies style.Alpha by
    # DisabledAlpha (0.60, stock), so fill and glyph both blend 60% over what
    # is behind them.  paste/clear/save stay live; revert (last icon) is grey
    # without a file behind the buffer, which is what the preview depicts.
    for _k, _g in enumerate(["\uf0e2", "\uf01e", "\uf0c5", "\uf0ea", "\uf12d",
                             "\uf0c7", "\uf1da"]):
        _bx = CX0 + _k * (TB + ITEM_SPACING_X)
        if _k < 3 or _k == 6:
            _fill = blend(C_BUTTON + (153,), C_WINDOW_BG)
            _ink = blend((255, 255, 255, 153), _fill)
        else:
            _fill, _ink = C_BUTTON, C_TEXT
        R(_bx, y, _bx + TB, y + TB, _fill)
        T(_bx + (TB - TW(_g, f_icon, 1.0)) / 2, y + (TB - ICON_SIZE) / 2 + 1, _g, _ink, f_icon, 1.0)

    # whitespace toggle at the end of the toolbar (Gui::Toggle, off, persisted)
    _tkx = CX0 + 7 * (TB + ITEM_SPACING_X) + 6
    _tky = y + (TB - 20) / 2
    d.rounded_rectangle([_tkx*S, _tky*S, (_tkx+40)*S-1, (_tky+20)*S-1], radius=10*S, fill=C_FRAME_BG)
    d.ellipse([(_tkx+3)*S, (_tky+3)*S, (_tkx+17)*S-1, (_tky+17)*S-1], fill=C_TEXT)
    T(_tkx + 48, y + (TB - FONT_SIZE) / 2, "Whitespace", C_TEXT)

    y += TB + ITEM_SPACING_Y

    avail_w, avail_h = CX1 - CX0, CY1 - y
    ed_w, ed_h = int(avail_w - 16), int(avail_h - 52 - LINE_ADV)
    ex0, ey0, ex1, ey1 = CX0, y, CX0 + ed_w, y + ed_h

    R(ex0, ey0, ex1, ey1, P["bg"])
    d.rectangle([ex0*S, ey0*S, ex1*S-1, ey1*S-1], outline=C_BORDER, width=S)

    gutter = TW("0" * len(str(len(SAMPLE)))) + 10      # mTextStart = digits + mLeftMargin
    tx = ex0 + gutter + 4
    CURSOR_LINE = len(SAMPLE) - 1

    # the widget scrolls the cursor into view when the box is shorter than the
    # document, so only the last cap lines are visible
    _cols = colorize(SAMPLE)
    _cap = max(1, int((ed_h - 8) // LINE_ADV))
    _first = max(0, len(SAMPLE) - _cap)
    for ln in range(_first, len(SAMPLE)):
        runs = _cols[ln]
        ly = ey0 + 4 + (ln - _first) * LINE_ADV
        if ln == CURSOR_LINE:
            R(ex0+1, ly, ex1-1, ly+LINE_ADV, blend(P["cline_inact"], P["bg"]))
            R(ex0+1, ly, ex1-1, ly+1, blend(P["cline_edge"], P["bg"]))
            R(ex0+1, ly+LINE_ADV-1, ex1-1, ly+LINE_ADV, blend(P["cline_edge"], P["bg"]))
        num = str(ln + 1)
        T(ex0 + gutter - TW(num), ly + (LINE_ADV - FONT_SIZE) / 2, num, P["lineno"])
        cx, top = tx, ly + (LINE_ADV - FONT_SIZE) / 2
        for txt, key in runs:
            T(cx, top, txt, P[key]); cx += TW(txt)
        if ln == CURSOR_LINE:
            R(cx + 1, ly + 6, cx + 2, ly + LINE_ADV - 6, P["cursor"])

    # status line (exec.cpp): cursor + document size, muted accent
    # code appends "| file: <name>" once a load or save happened and
    # "| modified" while the buffer holds unsaved edits; the preview
    # depicts a buffer with no file behind it and nothing unsaved
    T(CX0, ey1 + 2, "Ln 11, Col 42  |  11 lines  |  Lua", (125, 175, 225, 255))

    # button row: Execute 116x30, Load 180x30, Recent 90x30, combo fills rest
    y = ey1 + LINE_ADV + ITEM_SPACING_Y
    bh = 30
    # Execute is a Gui::PrimaryButton: brand fill, soft top highlight, centred label
    d.rounded_rectangle([CX0*S, y*S, (CX0+116)*S-1, (y+bh)*S-1], radius=6*S, fill=C_PRIMARY)
    d.rounded_rectangle([(CX0+1)*S, (y+1)*S, (CX0+115)*S-1, (y+bh/2)*S-1], radius=6*S,
                        fill=blend((255, 255, 255, 26), C_PRIMARY))
    _exe_w = TW("\uf121", f_icon, 1.0) + TW(" Execute")
    _exe_x = CX0 + (116 - _exe_w) / 2
    T(_exe_x, y + (bh-FONT_SIZE)/2 + (FONT_SIZE-ICON_SIZE)/2, "\uf121", C_TEXT, f_icon, 1.0)
    T(_exe_x + TW("\uf121", f_icon, 1.0), y + (bh-FONT_SIZE)/2, " Execute", C_TEXT)

    x2 = CX0 + 116 + ITEM_SPACING_X
    R(x2, y, x2 + 180, y + bh, C_BUTTON)
    T(x2 + FRAME_PAD_X, y + (bh-FONT_SIZE)/2 + (FONT_SIZE-ICON_SIZE)/2, "\uf15b", C_TEXT, f_icon, 1.0)
    T(x2 + FRAME_PAD_X + TW("\uf15b", f_icon, 1.0), y + (bh-FONT_SIZE)/2, " Load from File", C_TEXT)

    x3 = x2 + 180 + ITEM_SPACING_X
    R(x3, y, x3 + 90, y + bh, C_BUTTON)          # Recent button (row 146)
    T(x3 + FRAME_PAD_X, y + (bh-FONT_SIZE)/2 + (FONT_SIZE-ICON_SIZE)/2, "\uf0ca", C_TEXT, f_icon, 1.0)
    T(x3 + FRAME_PAD_X + TW("\uf0ca", f_icon, 1.0), y + (bh-FONT_SIZE)/2, " Recent", C_TEXT)
    x4 = x3 + 90 + ITEM_SPACING_X
    fh = FONT_SIZE + FRAME_PAD_Y * 2
    R(x4, y, CX1, y + fh, C_FRAME_BG)
    d.rectangle([x4*S, y*S, CX1*S-1, (y+fh)*S-1], outline=C_BORDER, width=S)
    T(x4 + FRAME_PAD_X, y + (fh-FONT_SIZE)/2, "_cfx_internal", C_TEXT)
    aw, ax, ay = 9, CX1 - FRAME_PAD_X - 9, y + fh / 2
    d.polygon([(ax*S, (ay-3)*S), ((ax+aw)*S, (ay-3)*S), ((ax+aw/2)*S, (ay+3)*S)], fill=C_TEXT)


elif TAB == "config":
    # ------------------------------------------------------------------
    # content column: Config::Render()
    #   left pane  = avail.x / 3   the two inert switches + Interface prefs
    #   splitter   = Gui::Seperator("##splitter", 1, avail.y)
    #   right pane = the rest      "Server related stuff"
    # Text rows here use ImGui's real GetTextLineHeight() == g.FontSize
    # (imgui.cpp:11835), so the vertical budget below is the one config.cpp
    # actually has.  The Executor branch keeps its published calibration.
    # ------------------------------------------------------------------
    TEXT_LH = FONT_SIZE
    C_DIS = RGBA(64, 109, 154)                      # ImGuiCol_TextDisabled (muted accent)
    C_MUTED = RGBA(125, 175, 225)  # ColMuted token, row 147
    HINT = "Tab/arrows move, Enter/Space activates. Ctrl+Tab switches tabs."

    T(CX0, CY0 + (LINE_H - FONT_SIZE) / 2, "Config", C_TEXT)
    T(CX0 + 0.7, CY0 + (LINE_H - FONT_SIZE) / 2, "Config", C_TEXT)  # row 151 faux bold
    y = CY0 + LINE_ADV
    R(CX0, y, CX1, y + 1, C_BORDER)                 # Gui::Seperator under the title
    y += 1 + ITEM_SPACING_Y

    pane_w = (CX1 - CX0) / 3.0                      # config.cpp: avail.x / 3.0f
    lx0, lx1 = CX0, CX0 + pane_w
    spl = lx1 + ITEM_SPACING_X
    rx0, rx1 = spl + 1 + ITEM_SPACING_X, CX1
    top, bot = y, CY1
    R(spl, top, spl + 1, bot, C_BORDER)             # the vertical splitter

    def sep(x0, x1, sy):
        R(x0, sy, x1, sy + 1, C_BORDER)
        return sy + 1 + ITEM_SPACING_Y

    def toggle(x, ty, label, on):
        """Gui::Toggle: 40x20 track, knob radius 7, row height = GetFrameHeight()."""
        trk_w, trk_h, t = 40.0, 20.0, (1.0 if on else 0.0)
        col = tuple(int(round(C_FRAME_BG[i] + (C_PRIMARY[i] - C_FRAME_BG[i]) * t))
                    for i in range(3)) + (255,)
        ty0 = ty + (LINE_H - trk_h) / 2
        d.rounded_rectangle([x*S, ty0*S, (x+trk_w)*S-1, (ty0+trk_h)*S-1],
                            radius=(trk_h/2)*S, fill=col)
        kr = trk_h / 2 - 3
        kx = x + trk_h / 2 + (trk_w - trk_h) * t
        d.ellipse([(kx-kr)*S, (ty0+trk_h/2-kr)*S, (kx+kr)*S-1, (ty0+trk_h/2+kr)*S-1],
                  fill=C_TEXT)
        T(x + trk_w + ITEM_SPACING_X, ty + (LINE_H - FONT_SIZE) / 2, label, C_TEXT)
        return ty + LINE_H + ITEM_SPACING_Y

    def button(x, by, w, h, label, primary=False):
        if primary:
            d.rounded_rectangle([x*S, by*S, (x+w)*S-1, (by+h)*S-1], radius=6*S, fill=C_PRIMARY)
            d.rounded_rectangle([(x+1)*S, (by+1)*S, (x+w-1)*S-1, (by+h/2)*S-1], radius=6*S,
                                fill=blend((255, 255, 255, 26), C_PRIMARY))
            T(x + (w - TW(label)) / 2, by + (h - FONT_SIZE) / 2, label, C_TEXT)
        else:
            d.rounded_rectangle([x*S, by*S, (x+w)*S-1, (by+h)*S-1], radius=6*S, fill=C_BUTTON)
            T(x + FRAME_PAD_X, by + (h - FONT_SIZE) / 2, label, C_TEXT)
        return by + h + ITEM_SPACING_Y

    def slider(x, sy, w, label, t):
        """SliderInt: frame + border + GrabMinSize (12) grab + centred format text."""
        h, grab = LINE_H, 12.0
        d.rounded_rectangle([x*S, sy*S, (x+w)*S-1, (sy+h)*S-1], radius=6*S, fill=C_FRAME_BG)
        d.rectangle([x*S, sy*S, (x+w)*S-1, (sy+h)*S-1], outline=C_BORDER, width=S)
        gx = x + grab / 2 + t * (w - grab)
        d.rounded_rectangle([(gx-grab/2)*S, sy*S, (gx+grab/2)*S-1, (sy+h)*S-1],
                            radius=6*S, fill=C_ACCENT)   # GrabRounding 6: pill grab
        T(x + (w - TW(label)) / 2, sy + (h - FONT_SIZE) / 2, label, C_TEXT)
        return sy + h + ITEM_SPACING_Y

    def heading(x, hy, s, col, q=False):
        T(x, hy, s, col)
        if q:                                         # SameLine() -> ItemSpacing.x gap
            T(x + TW(s) + ITEM_SPACING_X, hy, "(?)", C_ACCENT)
        return hy + TEXT_LH + ITEM_SPACING_Y

    # --- left pane: the two inert switches, then the Interface prefs ----
    ly = top
    ly = heading(lx0, ly, "Safe Mode", C_DIS, q=True)
    ly += ITEM_SPACING_Y                              # the Spacing() after the "(?)"
    ly = sep(lx0, lx1, ly)
    ly = toggle(lx0, ly, "Enabled (no effect)", False)   # flipped off -> the warn toast
    ly = sep(lx0, lx1, ly)
    ly = heading(lx0, ly, "ScriptHook Bypass", C_DIS, q=True)
    ly += ITEM_SPACING_Y
    ly = sep(lx0, lx1, ly)
    ly = toggle(lx0, ly, "Enabled (no effect)", True)
    ly = sep(lx0, lx1, ly)
    ly = heading(lx0, ly, "Interface", C_TEXT)
    ly = sep(lx0, lx1, ly)
    ly = button(lx0, ly, pane_w, 30, "Toggle key:  INSERT")
    ly += ITEM_SPACING_Y                              # ImGui::Spacing()
    ly = toggle(lx0, ly, "Animations", True)
    ly = toggle(lx0, ly, "Toast notifications", True)
    ly = toggle(lx0, ly, "FPS HUD", True)          # Settings::Current.Hud
    # UI: row 148 - plate corner combo, greyed only with the HUD itself.
    # UI: row 259 - the Config pane draws the "Corner" label ITSELF and gives
    # the frame the rest of the row: ImGui 1.93 renders a combo's label
    # AFTER its frame (BeginCombo), so a full-width frame pushed the label
    # past the pane's clip rect and the row lost its name.  The runtime
    # measures the label and the widest value first and gives the label up
    # ("HUD") when the pane is too narrow for both; at the drawn metrics
    # "Corner" fits, which is what the assert below checks.
    fh_c = FONT_SIZE + FRAME_PAD_Y * 2
    T(lx0, ly + (fh_c-FONT_SIZE)/2, "Corner", C_TEXT)
    cbx = lx0 + TW("Corner") + ITEM_SPACING_X
    R(cbx, ly, lx1, ly + fh_c, C_FRAME_BG)
    d.rectangle([cbx*S, ly*S, lx1*S-1, (ly+fh_c)*S-1], outline=C_BORDER, width=S)
    T(cbx + FRAME_PAD_X, ly + (fh_c-FONT_SIZE)/2, "Top left", C_TEXT)
    aw, ax, ay = 9, lx1 - FRAME_PAD_X - 9, ly + fh_c / 2
    d.polygon([(ax*S, (ay-3)*S), ((ax+aw)*S, (ay-3)*S), ((ax+aw/2)*S, (ay+3)*S)], fill=C_TEXT)
    ly += fh_c + ITEM_SPACING_Y
    ly += ITEM_SPACING_Y
    ly = slider(lx0, ly, pane_w, "Interface scale 100%", (100 - 70) / 130.0)
    ly += ITEM_SPACING_Y
    ly = button(lx0, ly, pane_w, 30, "Reset interface settings", primary=True)

    # --- right pane ----------------------------------------------------
    ry = heading(rx0, top, "Server related stuff", C_TEXT)
    ry += ITEM_SPACING_Y                              # ImGui::Spacing()
    ry = sep(rx0, rx1, ry)
    ry = heading(rx0, ry, "Connects to no server; reads no server IP.", C_MUTED)
    ry = heading(rx0, ry, "The Dumps folder is its server artifact:", C_MUTED)
    ry = button(rx0, ry, rx1 - rx0, 26, "Open dumps folder")
    ry = sep(rx0, rx1, ry)

    # --- About block (config.cpp): visible brand name + credit ------------
    ry += ITEM_SPACING_Y                              # ImGui::Spacing()
    ry = heading(rx0, ry, "About", C_TEXT)
    ry += ITEM_SPACING_Y                              # ImGui::Spacing()
    ry = sep(rx0, rx1, ry)
    T(rx0, ry, "EBengin", C_ACCENT)
    ry += TEXT_LH + ITEM_SPACING_Y
    T(rx0, ry, "Remade : by EB", C_MUTED)
    ry += TEXT_LH + ITEM_SPACING_Y
    T(rx0, ry, "Fully updated since 2026", C_MUTED)
    ry += TEXT_LH + ITEM_SPACING_Y
    # code prints ImGui::GetVersion(); the preview pins the vendored tag
    T(rx0, ry, "Interface: ImGui 1.93.0 (ocornut)", C_MUTED)
    ry += TEXT_LH + ITEM_SPACING_Y
    # code prints this via #ifdef _DEBUG / _WIN64; previews depict Release x64
    T(rx0, ry, "Build: Release x64", C_MUTED)
    ry += TEXT_LH + ITEM_SPACING_Y
    # code formats DpiScale x ScalePercent; previews depict the 96-DPI default.
    # A red "Settings not writable" line can join this block when a
    # settings.ini write failed; the writable default draws nothing.
    T(rx0, ry, "Host: DPI 1.00, interface 100%", C_MUTED)
    ry += TEXT_LH + ITEM_SPACING_Y
    ry = sep(rx0, rx1, ry)
    ry = button(rx0, ry, rx1 - rx0, 26, "Copy diagnostics")
    ry = button(rx0, ry, rx1 - rx0, 26, "Open settings folder")
    ry += ITEM_SPACING_Y          # UI: row 148 - nav hint moved to this pane
    _hl = wrap_text(HINT, rx1 - rx0)
    for k, hl in enumerate(_hl):
        T(rx0, ry + k * TEXT_LH, hl, C_MUTED)
    ry += len(_hl) * TEXT_LH + ITEM_SPACING_Y

    # --- the pane is only a third of the column and ImGui::Text does not
    # wrap, so these asserts are what keeps a label from being clipped ---
    # TextWrapped wraps at the region width, so width cannot clip; the
    # vertical budget check below (ry <= bot) is what guards the hint.
    assert all(TW(hl) <= rx1 - rx0 for hl in wrap_text(HINT, rx1 - rx0)),\
        "nav hint wrap line clipped"
    for s in ("Safe Mode", "ScriptHook Bypass", "Interface"):
        assert TW(s) + TW("(?)") <= pane_w, "heading clipped: " + s
    for lab in ("Enabled (no effect)", "Animations", "Toast notifications", "FPS HUD"):
        assert 40 + ITEM_SPACING_X + TW(lab) <= pane_w, "switch clipped: " + lab
    for lab in ("Toggle key:  INSERT", "press any key... (ESC)"):
        assert TW(lab) + 2 * FRAME_PAD_X <= pane_w, "button label clipped: " + lab
    for lab in ("Reset interface settings", "Interface scale 100%"):
        assert TW(lab) <= pane_w, "label clipped: " + lab
    # The row is label + gap + frame, and inside the frame ImGui reserves
    # the arrow button (GetFrameHeight() wide) plus the frame padding for
    # the value.  The old assert used a 12px arrow, which is not what the
    # runtime reserves - the whole point of row 259 is that the row has to
    # fit with the REAL numbers.
    assert (TW("Corner") + ITEM_SPACING_X + TW("Bottom right")
            + FRAME_PAD_X + (FONT_SIZE + FRAME_PAD_Y * 2) <= pane_w),\
        "corner combo row clipped"
    for s in ("Server related stuff", "Connects to no server; reads no server IP.",
              "The Dumps folder is its server artifact:", "Open dumps folder",
              "About", "EBengin", "Remade : by EB", "Fully updated since 2026", "Interface: ImGui 1.93.0 (ocornut)",
              "Build: Release x64", "Build: Release Win32 (x86)",
              "Build: Debug x64 (asserts on, slower)",
              "Build: Debug Win32 (asserts on, slower)",
              "Host: DPI 1.00, interface 100%", "Copy diagnostics",
              "Open settings folder"):
        assert TW(s) <= rx1 - rx0, "right pane clipped: " + s
    assert ly <= bot + 0.5, "left Config pane overflows: %.1f > %.1f" % (ly, bot)
    assert ry <= bot + 0.5, "right Config pane overflows: %.1f > %.1f" % (ry, bot)


elif TAB == "resources":
    # ------------------------------------------------------------------
    # content column: Resources::Render(), File Browser sub-tab open.
    # The Triggers sub-tab is deliberately never rendered: its list is a
    # clipboard collection of server-event strings, and preview imagery does
    # not reproduce them.  Everything drawn here is repo data: the resource
    # names from exec.cpp, the dumper line format from resources.cpp, the
    # toast literal from the copy-dump-path branch.
    # ------------------------------------------------------------------
    C_DIS = RGBA(64, 109, 154)                      # ImGuiCol_TextDisabled (muted accent)
    T(CX0, CY0 + (LINE_H - FONT_SIZE) / 2, "Resources", C_TEXT)
    T(CX0 + 0.7, CY0 + (LINE_H - FONT_SIZE) / 2, "Resources", C_TEXT)  # row 151 faux bold
    y = CY0 + LINE_ADV
    R(CX0, y, CX1, y + 1, C_BORDER)
    y += 1 + ITEM_SPACING_Y
    # UI: row 230 - the tab's provenance line, muted brand token (row 147)
    T(CX0, y + (LINE_H - FONT_SIZE) / 2,
      "Compiled-in sample list - nothing here is read from a server.",
      C_MUTED_BRAND)
    y += LINE_ADV

    bw = (CX1 - CX0 - 2 * ITEM_SPACING_X) / 3.0        # resources.cpp buttonWidth
    SUBTABS = [("\uf07c", " File Browser"), ("\uf00e", " Triggers"), ("\uf02c", " Stopper")]
    for k, (glyph, lab) in enumerate(SUBTABS):
        bx = CX0 + k * (bw + ITEM_SPACING_X)
        d.rounded_rectangle([bx*S, y*S, (bx+bw)*S-1, (y+33)*S-1], radius=6*S, fill=C_BUTTON)
        lw = TW(glyph, f_icon, 1.0) + TW(lab)
        ix = bx + (bw - lw) / 2
        T(ix, y + (33-FONT_SIZE)/2 + (FONT_SIZE-ICON_SIZE)/2, glyph, C_TEXT, f_icon, 1.0)
        T(ix + TW(glyph, f_icon, 1.0), y + (33-FONT_SIZE)/2, lab, C_TEXT)
    y += 33 + ITEM_SPACING_Y
    R(CX0, y, CX1, y + 1, C_BORDER)                     # ##resources_seperator_3
    y += 1 + ITEM_SPACING_Y

    # filter input (InputTextWithHint, stock FrameBg, hint in TextDisabled grey)
    d.rounded_rectangle([CX0*S, y*S, CX1*S-1, (y+LINE_H)*S-1], radius=6*S, fill=C_FRAME_BG)
    d.rectangle([CX0*S, y*S, CX1*S-1, (y+LINE_H)*S-1], outline=C_BORDER, width=S)
    T(CX0 + FRAME_PAD_X, y + (LINE_H-FONT_SIZE)/2, "Filter resources...", C_DIS)
    y += LINE_H + ITEM_SPACING_Y

    # list box: pushed FrameBg #14263F == C_WINDOW_BG, child border, 14px scrollbar
    SAVE_BLOCK = 76.0                                   # see resources.cpp comment
    lh = (CY1 - y) - SAVE_BLOCK
    R(CX0, y, CX1, y + lh, C_WINDOW_BG)
    inner_x, inner_r = CX0 + 8, CX1 - 1 - 14
    names = ["_cfx_internal", "fivem", "hardcap", "anti-cheese", "esx_mafia",
             "esx_gopostal", "esx_jail", "mysql-async", "es_admin2", "async"]
    OPEN = "hardcap"
    row_h = LINE_H + ITEM_SPACING_Y
    ry = y + 8
    while ry < y + lh:
        name = names.pop(0) if names else None
        if name is None:
            break
        cy = ry + LINE_H / 2
        ax = inner_x + 2
        if name == OPEN:
            d.polygon([(ax*S, (cy-3)*S), ((ax+8)*S, (cy-3)*S), ((ax+4)*S, (cy+4)*S)], fill=C_TEXT)
            T(inner_x + 14, ry + (LINE_H-FONT_SIZE)/2, name, C_TEXT)
            ry += row_h
            # the read-only dumper editor, indented like tree content
            ex0, ew, eh = inner_x + 21, inner_r - (inner_x + 21), 200.0
            R(ex0, ry, ex0 + ew, ry + eh, P["bg"])
            d.rectangle([ex0*S, ry*S, (ex0+ew)*S-1, (ry+eh)*S-1], outline=C_BORDER, width=S)
            gut = TW("1") + 10                          # mLeftMargin
            T(ex0 + gut - TW("1"), ry + 4 + (LINE_ADV-FONT_SIZE)/2, "1", P["lineno"])
            cx = ex0 + gut + 4
            for txt, key in colorize(["--successfully dumped hardcap."])[0]:
                T(cx, ry + 4 + (LINE_ADV-FONT_SIZE)/2, txt, P[key])
                cx += TW(txt)
            ry += eh + ITEM_SPACING_Y
        else:
            d.polygon([(ax*S, (cy-4)*S), (ax*S, (cy+4)*S), ((ax+6)*S, cy*S)], fill=C_TEXT)
            T(inner_x + 14, ry + (LINE_H-FONT_SIZE)/2, name, C_TEXT)
            ry += row_h
    # rows past the list bottom are clipped by the child's clip rect
    if ry > y + lh:
        R(CX0, y + lh, CX1, y + lh + row_h + 4, C_WINDOW_BG)
    d.rectangle([CX0*S, y*S, CX1*S-1, (y+lh)*S-1], outline=C_BORDER, width=S)
    # scrollbar grab (overflowing child): thumb = track * visible/content
    vis, content = lh - 16, 37 * row_h + 204
    th = max(20.0, vis * vis / content)
    gx0, gx1 = CX1 - 1 - 14 + 3, CX1 - 1 - 3
    d.rounded_rectangle([gx0*S, (y+8)*S, gx1*S-1, (y+8+th)*S-1], radius=8*S, fill=C_SCROLL)
    y += lh

    # SaveResources(): separator, 33px primary, Spacing, 26px copy button = 76px
    R(CX0, y, CX1, y + 1, C_BORDER)
    y += 1 + ITEM_SPACING_Y
    d.rounded_rectangle([CX0*S, y*S, CX1*S-1, (y+33)*S-1], radius=6*S, fill=C_PRIMARY)
    d.rounded_rectangle([(CX0+1)*S, (y+1)*S, (CX1-1)*S-1, (y+16.5)*S-1], radius=6*S,
                        fill=blend((255, 255, 255, 26), C_PRIMARY))
    T(CX0 + (CX1-CX0-TW("Save All Resources"))/2, y + (33-FONT_SIZE)/2, "Save All Resources", C_TEXT)
    y += 33 + ITEM_SPACING_Y + ITEM_SPACING_Y
    d.rounded_rectangle([CX0*S, y*S, CX1*S-1, (y+26)*S-1], radius=6*S, fill=C_BUTTON)
    cl = TW("\uf0ea", f_icon, 1.0) + TW(" Copy dump path")
    cix = CX0 + (CX1-CX0-cl)/2
    T(cix, y + (26-FONT_SIZE)/2 + (FONT_SIZE-ICON_SIZE)/2, "\uf0ea", C_TEXT, f_icon, 1.0)
    T(cix + TW("\uf0ea", f_icon, 1.0), y + (26-FONT_SIZE)/2, " Copy dump path", C_TEXT)
    y += 26 + ITEM_SPACING_Y

    for glyph, lab in SUBTABS:
        assert TW(glyph, f_icon, 1.0) + TW(lab) + 2*FRAME_PAD_X <= bw, "sub-tab clipped: " + lab
    assert TW("Save All Resources") <= CX1 - CX0, "primary clipped"
    assert max(TW(nm) for nm in ["_cfx_internal", "mysql-async"]) + 14 <= inner_r - inner_x
    assert 1 + ITEM_SPACING_Y + 33 + ITEM_SPACING_Y + ITEM_SPACING_Y + 26 + ITEM_SPACING_Y == SAVE_BLOCK
    assert y <= CY1 + 0.5, "Resources column overflows: %.1f > %.1f" % (y, CY1)

    # UI: row 258 - the Triggers sub-tab is deliberately never rendered, but
    # its row layout is what the fix was about, so the numbers are checked
    # here.  The "Copy" button keeps a fixed column at the right edge of the
    # list and the trigger text wraps in the stretch column in front of it;
    # before the fix the button sat behind the text (SameLine) and left the
    # list for the longer triggers - a plain child has no horizontal
    # scrollbar, so the row's only action was unreachable.
    COPY_W, COPY_GAP = 55.0, 8.0                    # resources.cpp
    LIST_INNER = (CX1 - CX0) - 2 * FRAME_PAD_X - 14  # list box padding + scrollbar
    TEXT_COL = LIST_INNER - COPY_W - COPY_GAP
    assert COPY_W + COPY_GAP + 200.0 <= LIST_INNER, \
        "the Copy column does not fit the trigger list"
    assert TEXT_COL > 0.0, "no room left for the trigger text"


elif TAB == "menus":
    # ------------------------------------------------------------------
    # content column: Menus::Render() - two list panes around an unbordered
    # 1px splitter (invisible by design), stock-FrameBg list boxes, and the
    # honest "Run <name>" stubs.  The names are the repository's own lists.
    # Row 261: the lists are ordered by the user's run requests - most
    # requested first, equal counts keep the compiled order - and every row
    # shows its count.  The counts below are illustrative runtime values in
    # the landing-tab sense: the renderer guarantees the order rule, the
    # count column and the layout, not the numbers.  The selection sticks to
    # its name (HoaX_2.0 / Lux), so the highlight sits where the row moved.
    # ------------------------------------------------------------------
    row = FONT_SIZE + ITEM_SPACING_Y
    C_HEADER = RGBA(42, 74, 123)                    # ImGuiCol_Header since row 88
    T(CX0, CY0 + (LINE_H - FONT_SIZE) / 2, "Menus", C_TEXT)
    T(CX0 + 0.7, CY0 + (LINE_H - FONT_SIZE) / 2, "Menus", C_TEXT)  # row 151 faux bold
    y = CY0 + LINE_ADV
    R(CX0, y, CX1, y + 1, C_BORDER)
    y += 1 + ITEM_SPACING_Y
    # UI: row 232 - the tab's provenance line, muted brand token (row 147);
    # row 261 adds the ordering rule as a second muted line.  These are
    # plain ImGui::Text lines: they advance by the TEXT height (20+4), not by
    # the frame height - with LINE_ADV here the second line pushed the panes
    # past the window while the runtime still fits.
    T(CX0, y, "Compiled-in name list - nothing here is bundled or launched.",
      C_MUTED_BRAND)
    y += FONT_SIZE + ITEM_SPACING_Y
    T(CX0, y, "Ordered by your run requests - most requested first (counts in settings.ini).",
      C_MUTED_BRAND)
    y += FONT_SIZE + ITEM_SPACING_Y
    y += FONT_SIZE + ITEM_SPACING_Y                  # ImGui::NewLine()

    half = (CX1 - CX0) / 2.0
    PANES = [(CX0, CX0 + half - 2.0, "\uf015", " Free Menus ",
              [("Lynx_10.0", 3), ("TiagoMenu_4.1", 1), ("HoaX_2.0", 0), ("Lynx_8.1", 0),
               ("InSec_1.0", 0), ("SkidMenu_1.0", 0), ("TiagoMenu_3.0", 0),
               ("TiagoMenu_4.0", 0), ("Strata_1.0", 0), ("Lydia_Enterprise", 0)],
              "HoaX_2.0", "Run HoaX_2.0"),
             (CX0 + half + 7.0, CX1, "\uf005", " Premium Menus ",
              [("Lux", 2), ("Dopamine", 1), ("Absolute", 0), ("Reaper", 0), ("Fallout", 0)],
              "Lux", "Run Lux")]
    for px0, px1, glyph, title, entries, selname, run in PANES:
        ix, ir = px0 + 8, px1 - 8                   # child WindowPadding
        lw = ir - ix
        cy = y + 8
        T(ix, cy, glyph, C_TEXT, f_icon, 1.0)
        T(ix + TW(glyph, f_icon, 1.0), cy, title, C_TEXT)
        T(ix + TW(glyph, f_icon, 1.0) + TW(title), cy, glyph, C_TEXT, f_icon, 1.0)
        cy += row
        R(ix, cy, ir, cy + 1, C_BORDER)             # Gui::Seperator inside the child
        cy += 1 + ITEM_SPACING_Y
        R(ix, cy, ix + lw, cy + 300, C_FRAME_BG)    # BeginListBox, stock FrameBg
        d.rectangle([ix*S, cy*S, (ix+lw)*S-1, (cy+300)*S-1], outline=C_BORDER, width=S)
        ry = cy + 8
        for j, (nm, cnt) in enumerate(entries):
            if nm == selname:                       # selected == ImGuiCol_Header
                R(ix + 1, ry, ix + lw - 1, ry + FONT_SIZE, C_HEADER)
            T(ix + 8, ry, "%s (%d)" % (nm, cnt), C_TEXT)
            ry += row
        cy += 300 + ITEM_SPACING_Y
        d.rounded_rectangle([ix*S, cy*S, (ix+lw)*S-1, (cy+33)*S-1], radius=6*S, fill=C_PRIMARY)
        d.rounded_rectangle([(ix+1)*S, (cy+1)*S, (ix+lw-1)*S-1, (cy+16.5)*S-1], radius=6*S,
                            fill=blend((255, 255, 255, 26), C_PRIMARY))
        T(ix + (lw - TW(run)) / 2, cy + (33-FONT_SIZE)/2, run, C_TEXT)
        cy += 33 + ITEM_SPACING_Y

        tw = 2 * TW(glyph, f_icon, 1.0) + TW(title)
        assert tw <= lw, "menu title clipped: " + title
        assert TW(run) <= lw, "run label clipped: " + run
        labels = ["%s (%d)" % (nm, cnt) for nm, cnt in entries]
        assert max(TW(lb) for lb in labels) + 8 <= lw, "menu name clipped"
        assert len(entries) * row + 16 <= 300, "list needs a scrollbar: " + title
        # the scene must model the ordering rule it documents (row 261)
        counts = [cnt for _, cnt in entries]
        assert counts == sorted(counts, reverse=True), \
            "menus not shown most-requested first: " + title
        assert any(nm == selname for nm, _ in entries), "selected name not in list"
        assert run == "Run " + selname, "run label does not match the selection"
        assert cy <= CY1 + 0.5, "menu pane overflows: %.1f > %.1f" % (cy, CY1)


elif TAB == "gameplay":
    # ------------------------------------------------------------------
    # content column: Gameplay::Render()
    #   status line   the bridge state line.  This frame models the CONNECTED
    #                 case with the screen-projection backend named in it; a
    #                 bridge that resolved the raw game-to-screen projection
    #                 reads "(projection: raw)" instead, and when the bridge
    #                 is not connected the line turns grey ("Native bridge not
    #                 available."), the hint changes and every row below is
    #                 drawn through ImGui::BeginDisabled (colours dimmed).
    #   two children  BeginChild half width each: Aimbot + ESP on the left,
    #                 Combat / Player / Vehicle & Movement / World / Overlay
    #                 on the right.  Every column overflows the pane and
    #                 scrolls - the frame shows the top of each column with
    #                 a scrollbar.
    #   rows          ToggleInt = Gui::Toggle track+label, KeyBindRow = text
    #                 label + button carrying the key name, ComboRow = text
    #                 label + combo frame, SliderRow = text label + slider
    #                 frame with the value string centred, ColorRow = text
    #                 label + color chip, ActionRow = text label + full-width
    #                 one-shot button (row 263).
    # ------------------------------------------------------------------
    TEXT_LH = FONT_SIZE
    C_DIS = RGBA(64, 109, 154)                       # ImGuiCol_TextDisabled
    C_MUTED = RGBA(125, 175, 225)                    # ColMuted token, row 147
    C_OK = RGBA(120, 220, 130)                       # gameplay.cpp bridge green

    T(CX0, CY0 + (LINE_H - FONT_SIZE) / 2, "Gameplay", C_TEXT)
    T(CX0 + 0.7, CY0 + (LINE_H - FONT_SIZE) / 2, "Gameplay", C_TEXT)  # row 151 faux bold
    y = CY0 + LINE_ADV
    R(CX0, y, CX1, y + 1, C_BORDER)                  # Gui::Seperator under the title
    y += 1 + ITEM_SPACING_Y

    status = "Native bridge connected (screen projection: game)."
    hint2 = "Controls below drive live game state while a session is running."
    T(CX0, y, status, C_OK)
    y += TEXT_LH + ITEM_SPACING_Y
    T(CX0, y, hint2, C_DIS)
    y += TEXT_LH + ITEM_SPACING_Y

    # children: box borders, content inset by the child WindowPadding (8, 4)
    colw = (CX1 - CX0 - 12) / 2.0                    # gameplay.cpp Px(12) basis
    lh_box = (CX0, y, CX0 + colw, CY1)
    rh_box = (CX0 + colw + ITEM_SPACING_X, y, CX1, CY1)

    def child_box(box):
        d.rectangle([box[0]*S, box[1]*S, box[2]*S-1, box[3]*S-1],
                    outline=C_BORDER, width=S)       # BeginChild border

    def gsep(x0, x1, sy):
        R(x0, sy, x1, sy + 1, C_BORDER)              # Gui::SectionTitle separator
        return sy + 1 + ITEM_SPACING_Y

    def gheading(x, hy, s):
        T(x, hy, s, C_TEXT)                          # Gui::SectionTitle title
        return hy + TEXT_LH + ITEM_SPACING_Y

    def gtoggle(x, ty, label, on):
        """Gui::Toggle: 40x20 track, knob radius 7, label after the track."""
        trk_w, trk_h, t = 40.0, 20.0, (1.0 if on else 0.0)
        col = tuple(int(round(C_FRAME_BG[i] + (C_PRIMARY[i] - C_FRAME_BG[i]) * t))
                    for i in range(3)) + (255,)
        ty0 = ty + (LINE_H - trk_h) / 2
        d.rounded_rectangle([x*S, ty0*S, (x+trk_w)*S-1, (ty0+trk_h)*S-1],
                            radius=(trk_h/2)*S, fill=col)
        kr = trk_h / 2 - 3
        kx = x + trk_h / 2 + (trk_w - trk_h) * t
        d.ellipse([(kx-kr)*S, (ty0+trk_h/2-kr)*S, (kx+kr)*S-1, (ty0+trk_h/2+kr)*S-1],
                  fill=C_TEXT)
        T(x + trk_w + ITEM_SPACING_X, ty + (LINE_H - FONT_SIZE) / 2, label, C_TEXT)
        return ty + LINE_H + ITEM_SPACING_Y

    FH = FONT_SIZE + FRAME_PAD_Y * 2                 # frame rows: combo/slider/key

    def _frame(x0, x1, fy, h):
        R(x0, fy, x1, fy + h, C_FRAME_BG)
        d.rectangle([x0*S, fy*S, x1*S-1, (fy+h)*S-1], outline=C_BORDER, width=S)

    def gcombo(x0, x1, sy, label, value):
        """ComboRow: text label left, combo frame filling the rest."""
        T(x0, sy + (FH - FONT_SIZE) / 2, label, C_TEXT)
        fx = x0 + TW(label) + ITEM_SPACING_X
        _frame(fx, x1, sy, FH)
        T(fx + FRAME_PAD_X, sy + (FH - FONT_SIZE) / 2, value, C_TEXT)
        aw, ax, ay = 9, x1 - FRAME_PAD_X - 9, sy + FH / 2
        d.polygon([(ax*S, (ay-3)*S), ((ax+aw)*S, (ay-3)*S), ((ax+aw/2)*S, (ay+3)*S)],
                  fill=C_TEXT)
        return sy + FH + ITEM_SPACING_Y

    def gslider(x0, x1, sy, label, value, t):
        """SliderRow: text label left, slider frame right, value centred."""
        T(x0, sy + (FH - FONT_SIZE) / 2, label, C_TEXT)
        fx = x0 + TW(label) + ITEM_SPACING_X
        _frame(fx, x1, sy, FH)
        grab = 12.0
        gx = fx + grab / 2 + t * ((x1 - fx) - grab)
        d.rounded_rectangle([(gx-grab/2)*S, sy*S, (gx+grab/2)*S-1, (sy+FH)*S-1],
                            radius=6*S, fill=C_ACCENT)   # GrabRounding 6
        T(fx + ((x1 - fx) - TW(value)) / 2, sy + (FH - FONT_SIZE) / 2, value, C_TEXT)
        return sy + FH + ITEM_SPACING_Y

    def gkeyrow(x0, x1, sy, label, keytext):
        """KeyBindRow: text label left, button carrying the key name."""
        T(x0, sy + (30 - FONT_SIZE) / 2, label, C_TEXT)
        fx = x0 + TW(label) + ITEM_SPACING_X
        R(fx, sy, x1, sy + 30, C_BUTTON)
        T(fx + FRAME_PAD_X, sy + (30 - FONT_SIZE) / 2, keytext, C_TEXT)
        return sy + 30 + ITEM_SPACING_Y

    def gaction(x0, x1, sy, label, text):
        """ActionRow (row 263): same layout as KeyBindRow, one-shot button."""
        return gkeyrow(x0, x1, sy, label, text)

    def ginput(x0, x1, sy, label, text):
        """InputRow (row 268): text label left, input frame with the buffer."""
        T(x0, sy + (FH - FONT_SIZE) / 2, label, C_TEXT)
        fx = x0 + TW(label) + ITEM_SPACING_X
        _frame(fx, x1, sy, FH)
        T(fx + FRAME_PAD_X, sy + (FH - FONT_SIZE) / 2, text, C_TEXT)
        return sy + FH + ITEM_SPACING_Y

    def gcolor(x0, x1, sy, label, rgb):
        """ColorRow: text label left, ColorEdit3 chip at the row end."""
        T(x0, sy + (FH - FONT_SIZE) / 2, label, C_TEXT)
        cw = FH * 1.8
        cx = x1 - cw
        d.rectangle([cx*S, sy*S, x1*S-1, (sy+FH)*S-1], outline=C_BORDER, width=S)
        R(cx + 1, sy + 1, x1 - 1, sy + FH - 1, rgb + (255,))
        return sy + FH + ITEM_SPACING_Y

    def scrollbar(box, top, content_h):
        """Child scrollbar at the inner right edge; the column sits at scroll 0."""
        bx0, by0, bx1, by1 = box
        inner_h = by1 - (by0 + 4)
        R(bx1 - 8 - 14, by0 + 4, bx1 - 8, by1 - 4, (16, 31, 52))   # ScrollbarBg
        if content_h > inner_h:
            th = max(24.0, inner_h * inner_h / content_h)
            R(bx1 - 8 - 14, by0 + 4, bx1 - 8, by0 + 4 + th, C_SCROLL)  # ScrollbarGrab

    for box in (lh_box, rh_box):
        child_box(box)
    # content region: child WindowPadding left, and padding + scrollbar room
    # on the right (ImGui shrinks a scrolling child's content region)
    lx0, lx1 = lh_box[0] + WIN_PAD, lh_box[2] - WIN_PAD - 16
    rx0, rx1 = rh_box[0] + WIN_PAD, rh_box[2] - WIN_PAD - 16
    clip_bot = CY1 - WIN_PAD

    # --- left column: Aimbot + ESP (gameplay.cpp order) -----------------
    ly = y + 4
    ly = gheading(lx0, ly, "Aimbot")
    ly = gsep(lx0, lx1, ly)
    ly = gtoggle(lx0, ly, "Enabled", True)
    ly = gkeyrow(lx0, lx1, ly, "Activation key", "RButton")
    ly = gcombo(lx0, lx1, ly, "Steering", "Camera write")
    ly = gcombo(lx0, lx1, ly, "Target bone", "Head")
    ly = gslider(lx0, lx1, ly, "Aim FOV", "12% of screen", (12 - 1) / 49.0)
    ly = gslider(lx0, lx1, ly, "Smoothing", "6", (6 - 1) / 19.0)
    ly = gslider(lx0, lx1, ly, "Max distance", "300 m", (300 - 25) / 1975.0)
    ly = gtoggle(lx0, ly, "Visible only", True)
    ly += ITEM_SPACING_Y
    ly = gheading(lx0, ly, "ESP")
    ly = gsep(lx0, lx1, ly)
    ly = gtoggle(lx0, ly, "Enabled", True)
    ly = gtoggle(lx0, ly, "Boxes", True)
    ly = gtoggle(lx0, ly, "Skeletons", True)
    ly = gtoggle(lx0, ly, "Names", True)
    ly = gtoggle(lx0, ly, "Health bars", True)
    ly = gtoggle(lx0, ly, "Distances", True)
    ly = gtoggle(lx0, ly, "Vehicle tags", True)
    ly = gslider(lx0, lx1, ly, "Max distance", "300 m", (300 - 25) / 1975.0)
    ly = gslider(lx0, lx1, ly, "Opacity", "100%", 1.0)
    ly = gcolor(lx0, lx1, ly, "Visible colour", (120, 220, 130))
    ly = gcolor(lx0, lx1, ly, "Hidden colour", (230, 90, 90))

    # --- right column: Combat / Player / Vehicle & Movement / World / Overlay
    ry = y + 4
    ry = gheading(rx0, ry, "Combat")
    ry = gsep(rx0, rx1, ry)
    ry = gtoggle(rx0, ry, "Triggerbot", True)
    ry = gtoggle(rx0, ry, "Triggerbot: visible only", True)
    ry = gslider(rx0, rx1, ry, "Triggerbot: shot delay", "120 ms", 120 / 2000.0)
    ry = gtoggle(rx0, ry, "Godmode", False)
    ry = gtoggle(rx0, ry, "Vehicle invincibility", False)
    ry = gslider(rx0, rx1, ry, "Weapon damage", "100%", 0.0)
    ry = gtoggle(rx0, ry, "Infinite ammo", True)
    ry = gtoggle(rx0, ry, "Infinite clip", True)
    ry = gtoggle(rx0, ry, "Explosive ammo", False)
    ry = gtoggle(rx0, ry, "Fire ammo", False)
    ry = gtoggle(rx0, ry, "Explosive melee", False)
    ry = gslider(rx0, rx1, ry, "Melee damage", "300%", (300 - 100) / 900.0)
    ry = gslider(rx0, rx1, ry, "Incoming damage", "50%", 50 / 200.0)
    ry = gslider(rx0, rx1, ry, "Vehicle damage", "250%", (250 - 100) / 900.0)
    ry = gslider(rx0, rx1, ry, "Incoming vehicle damage", "80%", 80 / 200.0)
    ry += ITEM_SPACING_Y
    ry = gheading(rx0, ry, "Player")
    ry = gsep(rx0, rx1, ry)
    ry = gtoggle(rx0, ry, "Never wanted", True)
    ry = gslider(rx0, rx1, ry, "Wanted level", "2", 2 / 5.0)
    ry = gtoggle(rx0, ry, "Police ignore", False)
    ry = gtoggle(rx0, ry, "Everyone ignore", False)
    ry = gtoggle(rx0, ry, "Invisibility", False)
    ry = gtoggle(rx0, ry, "No ragdoll", False)
    ry = gtoggle(rx0, ry, "Never drown", False)
    ry = gtoggle(rx0, ry, "Bullet proof", True)
    ry = gtoggle(rx0, ry, "Fire proof", True)
    ry = gtoggle(rx0, ry, "Explosion proof", True)
    ry = gtoggle(rx0, ry, "Collision proof", False)
    ry = gtoggle(rx0, ry, "Melee proof", True)
    ry = gtoggle(rx0, ry, "Steam proof", False)
    ry = gtoggle(rx0, ry, "Water proof", True)
    ry = gtoggle(rx0, ry, "No critical hits", True)
    ry = gtoggle(rx0, ry, "Only player damage", False)
    ry = gslider(rx0, rx1, ry, "Transparency", "80", 80 / 255.0)
    ry = gtoggle(rx0, ry, "No collision", False)
    ry = gtoggle(rx0, ry, "Freeze position", False)
    ry = gtoggle(rx0, ry, "Keep weapons on death", True)
    ry = gslider(rx0, rx1, ry, "Walk speed", "120%", (120 - 10) / 990.0)
    ry = gaction(rx0, rx1, ry, "Clean ped", "Clean")
    ry = gtoggle(rx0, ry, "Zero gravity", True)
    ry = gslider(rx0, rx1, ry, "Run speed", "150%", (150 - 100) / 200.0)
    ry = gslider(rx0, rx1, ry, "Fast swim", "200%", (200 - 100) / 200.0)
    ry = gslider(rx0, rx1, ry, "Health regen", "150%", 150 / 200.0)
    ry = gslider(rx0, rx1, ry, "Health regen limit", "80%", 80 / 100.0)
    ry = gslider(rx0, rx1, ry, "Noise level", "25%", 25 / 200.0)
    ry = gslider(rx0, rx1, ry, "Sneaking noise", "35%", 35 / 200.0)
    ry = gtoggle(rx0, ry, "Infinite stamina", True)
    ry = gtoggle(rx0, ry, "Auto revive", False)
    ry = gcombo(rx0, rx1, ry, "Model", "Freemode Male")
    ry = gaction(rx0, rx1, ry, "Change model", "Apply")
    ry = gaction(rx0, rx1, ry, "Restore health", "Heal")
    ry = gaction(rx0, rx1, ry, "Restore armor", "Fill")
    ry = gaction(rx0, rx1, ry, "Extinguish", "Out")
    ry = gaction(rx0, rx1, ry, "Reset ped", "Reset")
    ry = gaction(rx0, rx1, ry, "Teleport forward", "Go")
    ry = gaction(rx0, rx1, ry, "Set waypoint here", "Mark")
    ry = gaction(rx0, rx1, ry, "Teleport to waypoint", "Teleport")
    ry += ITEM_SPACING_Y
    ry = gheading(rx0, ry, "Vehicle & Movement")
    ry = gsep(rx0, rx1, ry)
    ry = gkeyrow(rx0, rx1, ry, "Speed boost key", "Off")
    ry = gslider(rx0, rx1, ry, "Boost speed", "120 km/h", (120 - 20) / 380.0)
    ry = gkeyrow(rx0, rx1, ry, "Fly key", "F")
    ry = gslider(rx0, rx1, ry, "Fly speed", "150 km/h", (150 - 10) / 490.0)
    ry = gslider(rx0, rx1, ry, "Engine power", "0%", 0.0)
    ry = gtoggle(rx0, ry, "Super jump", False)
    ry = gtoggle(rx0, ry, "Seatbelt", False)
    ry = gtoggle(rx0, ry, "Bulletproof tires", True)
    ry = gtoggle(rx0, ry, "Invisible vehicle", False)
    ry = gtoggle(rx0, ry, "Drift mode", True)
    ry = gtoggle(rx0, ry, "No vehicle explosion", True)
    ry = gaction(rx0, rx1, ry, "Repair vehicle", "Repair")
    ry = gaction(rx0, rx1, ry, "Clean vehicle", "Clean")
    ry = gaction(rx0, rx1, ry, "Enter closest vehicle", "Enter")
    ry = gaction(rx0, rx1, ry, "Bring closest vehicle", "Bring")
    ry = gaction(rx0, rx1, ry, "Delete vehicle", "Delete")
    ry = gaction(rx0, rx1, ry, "Upright vehicle", "Upright")
    ry = gaction(rx0, rx1, ry, "Max upgrades", "Upgrade")
    ry = gaction(rx0, rx1, ry, "Explode closest vehicle", "Explode")
    ry = ginput(rx0, rx1, ry, "Plate text", "EBENGIN")
    ry = gaction(rx0, rx1, ry, "Set plate", "Apply")
    ry = gcombo(rx0, rx1, ry, "Primary paint", "Metallic Silver")
    ry = gcombo(rx0, rx1, ry, "Secondary paint", "Matte Black")
    ry = gslider(rx0, rx1, ry, "Custom primary red", "255", 1.0)
    ry = gslider(rx0, rx1, ry, "Custom primary green", "0", 0.0)
    ry = gslider(rx0, rx1, ry, "Custom primary blue", "128", 128 / 255.0)
    ry = gslider(rx0, rx1, ry, "Custom secondary red", "30", 30 / 255.0)
    ry = gslider(rx0, rx1, ry, "Custom secondary green", "30", 30 / 255.0)
    ry = gslider(rx0, rx1, ry, "Custom secondary blue", "30", 30 / 255.0)
    ry = gaction(rx0, rx1, ry, "Clear custom colours", "Clear")
    ry = gtoggle(rx0, ry, "Neon lights", True)
    ry = gslider(rx0, rx1, ry, "Neon colour red", "255", 1.0)
    ry = gslider(rx0, rx1, ry, "Neon colour green", "0", 0.0)
    ry = gslider(rx0, rx1, ry, "Neon colour blue", "255", 1.0)
    ry = gslider(rx0, rx1, ry, "Tyre smoke red", "255", 1.0)
    ry = gslider(rx0, rx1, ry, "Tyre smoke green", "255", 1.0)
    ry = gslider(rx0, rx1, ry, "Tyre smoke blue", "255", 1.0)
    ry = gslider(rx0, rx1, ry, "Xenon colour", "5", 5 / 12.0)
    ry = gcombo(rx0, rx1, ry, "Window tint", "Dark Smoke")
    ry = gcombo(rx0, rx1, ry, "Wheel type", "High End")
    ry = gcombo(rx0, rx1, ry, "Plate style", "San Andreas Blue")
    ry = gslider(rx0, rx1, ry, "Livery", "2", 2 / 9.0)
    ry = gcombo(rx0, rx1, ry, "Door lock", "Locked")
    ry = gslider(rx0, rx1, ry, "Dirt level", "4", 4 / 15.0)
    ry = gcombo(rx0, rx1, ry, "Spawn model", "Zentorno")
    ry = gaction(rx0, rx1, ry, "Spawn vehicle", "Spawn")
    ry += ITEM_SPACING_Y
    ry = gheading(rx0, ry, "World")
    ry = gsep(rx0, rx1, ry)
    ry = gslider(rx0, rx1, ry, "Time of day", "14 h", 14 / 23.0)
    ry = gtoggle(rx0, ry, "Freeze time", True)
    ry = gslider(rx0, rx1, ry, "Slow motion", "50%", 50 / 100.0)
    ry = gslider(rx0, rx1, ry, "Traffic density", "150%", 150 / 200.0)
    ry = gslider(rx0, rx1, ry, "Ped density", "50%", 50 / 200.0)
    ry = gslider(rx0, rx1, ry, "Parked vehicle density", "120%", 120 / 200.0)
    ry = gcombo(rx0, rx1, ry, "Weather", "Rain")
    ry = gaction(rx0, rx1, ry, "Random weather", "Roll")
    ry = gtoggle(rx0, ry, "Hide police blips", True)
    ry = gtoggle(rx0, ry, "No random cops", False)
    ry = gslider(rx0, rx1, ry, "Clear radius", "100 m", (100 - 10) / 490.0)
    ry = gaction(rx0, rx1, ry, "Clear peds in radius", "Clear")
    ry = gaction(rx0, rx1, ry, "Clear cops in radius", "Clear")
    ry = gaction(rx0, rx1, ry, "Clear vehicles in radius", "Clear")
    ry += ITEM_SPACING_Y
    ry = gheading(rx0, ry, "Overlay")
    ry = gsep(rx0, rx1, ry)
    ry = gtoggle(rx0, ry, "Crosshair", False)
    ry = gcombo(rx0, rx1, ry, "Crosshair style", "Dot")
    ry = gslider(rx0, rx1, ry, "Crosshair size", "6 px", (6 - 2) / 22.0)
    ry = gtoggle(rx0, ry, "Aim FOV circle", True)
    ry = gtoggle(rx0, ry, "Night vision", False)
    ry = gtoggle(rx0, ry, "Thermal vision", False)
    ry = gtoggle(rx0, ry, "Hide HUD", False)
    ry = gtoggle(rx0, ry, "Hide radar", True)
    ry = gtoggle(rx0, ry, "Big map", True)

    # BeginChild clips its content at the pane edge; the rows run past it on
    # both columns, which is what the scrollbars below stand for.
    R(lh_box[0] + 1, clip_bot, lh_box[2] - 1, CY1 - 1, C_WINDOW_BG)
    R(rh_box[0] + 1, clip_bot, rh_box[2] - 1, CY1 - 1, C_WINDOW_BG)
    scrollbar(lh_box, y, ly - y)
    scrollbar(rh_box, y, ry - y)

    # rows run past the pane on both sides - the columns scroll.  What has
    # to fit is the row LABELS next to their widgets at half-column width.
    assert ly > clip_bot, "left column should overflow (it scrolls in-game)"
    assert ry > clip_bot, "right column should overflow (it scrolls in-game)"
    for s in (status, hint2):
        assert TW(s) <= CX1 - CX0, "status line clipped: " + s
    for s in ("Aimbot", "ESP", "Combat", "Vehicle & Movement", "Overlay",
              "Enabled", "Activation key", "Steering", "Target bone", "Aim FOV",
              "Smoothing", "Max distance", "Visible only", "Boxes", "Skeletons",
              "Names", "Health bars", "Distances", "Vehicle tags", "Opacity",
              "Visible colour", "Hidden colour"):
        assert TW(s) + ITEM_SPACING_X + 40 <= lx1 - lx0, "left row clipped: " + s
    for s in ("Triggerbot", "Triggerbot: visible only", "Triggerbot: shot delay",
              "Godmode", "Vehicle invincibility", "Weapon damage", "Infinite ammo",
              "Infinite clip", "Explosive ammo", "Fire ammo", "Explosive melee",
              "Melee damage", "Incoming damage", "Vehicle damage",
              "Incoming vehicle damage",
              "Player", "Never wanted", "Wanted level", "Police ignore",
              "Everyone ignore", "Invisibility", "No ragdoll", "Never drown",
              "Bullet proof", "Fire proof", "Explosion proof", "Collision proof",
              "Melee proof", "Steam proof", "Water proof", "No critical hits",
              "Only player damage", "Transparency", "No collision",
              "Freeze position", "Keep weapons on death", "Walk speed", "Clean ped",
              "Zero gravity", "Run speed", "Fast swim", "Health regen",
              "Health regen limit", "Noise level", "Sneaking noise",
              "Infinite stamina",
              "Auto revive", "Model", "Change model",
              "Restore health", "Restore armor", "Extinguish", "Reset ped",
              "Teleport forward", "Set waypoint here", "Teleport to waypoint",
              "Speed boost key", "Boost speed", "Fly key", "Fly speed",
              "Engine power", "Super jump",
              "Seatbelt", "Bulletproof tires", "Invisible vehicle", "Drift mode",
              "No vehicle explosion", "Repair vehicle", "Clean vehicle",
              "Enter closest vehicle", "Bring closest vehicle",
              "Delete vehicle", "Upright vehicle", "Max upgrades",
              "Explode closest vehicle", "Plate text", "Set plate",
              "Primary paint", "Secondary paint",
              "Custom primary red", "Custom primary green", "Custom primary blue",
              "Custom secondary red", "Custom secondary green", "Custom secondary blue",
              "Clear custom colours", "Neon lights",
              "Neon colour red", "Neon colour green", "Neon colour blue",
              "Tyre smoke red", "Tyre smoke green", "Tyre smoke blue",
              "Xenon colour", "Window tint", "Wheel type", "Plate style",
              "Livery", "Door lock", "Dirt level",
              "Spawn model", "Spawn vehicle",
              "World", "Time of day", "Freeze time", "Slow motion",
              "Traffic density", "Ped density", "Parked vehicle density",
              "Weather", "Random weather",
              "Hide police blips", "No random cops", "Clear radius",
              "Clear peds in radius", "Clear cops in radius",
              "Clear vehicles in radius",
              "Crosshair", "Crosshair style",
              "Crosshair size", "Aim FOV circle", "Night vision",
              "Thermal vision", "Hide HUD", "Hide radar", "Big map"):
        assert TW(s) + ITEM_SPACING_X + 40 <= rx1 - rx0, "right row clipped: " + s


# toast stack (toasts.cpp): one card, 10px off the window's bottom-right corner.
# Card metrics straight from the source: 320px max width, 3px kind bar, 8px inner
# padding, text wrapped at maxW - barW - inner*3, height = text height + 2*inner.
def draw_toast(text, bar):
    inner, bar_w, max_w = 8.0, 3.0, 320.0
    lines = wrap_text(text, max_w - bar_w - inner * 3)
    tw = min(max_w, max(TW(l) for l in lines) + bar_w + inner * 3)
    th = len(lines) * FONT_SIZE + inner * 2      # CalcTextSize height == lines * GetTextLineHeight()
    x1, y1 = W - 10, H - 10
    x0, y0 = x1 - tw, y1 - th
    d.rounded_rectangle([x0*S, y0*S, x1*S-1, y1*S-1], radius=6*S, fill=(31, 58, 97, 242))
    d.rounded_rectangle([x0*S, y0*S, x1*S-1, y1*S-1], radius=6*S,
                        outline=(93, 156, 214, 110), width=S)
    d.rounded_rectangle([x0*S, y0*S, (x0+bar_w)*S-1, y1*S-1], radius=6*S, fill=bar,
                        corners=(True, False, False, True))
    for k, tl in enumerate(lines):
        T(x0 + bar_w + inner, y0 + inner + k * FONT_SIZE, tl, C_TEXT)


# standalone if, not an elif: the tab chain above is already closed by the
# top-level draw_toast() def, and TAB can only hold one value anyway.
if TAB == "default":
    # Landing tab (default.cpp): title, hint line, Diagnostics block (sparkline
    # panel plus the uptime/actions/FPS line), then Session activity with the
    # Copy/Clear pair and three log entries, newest first.
    C_MUT = RGBA(125, 175, 225)  # ColMuted token, row 147
    TEXT_LH = FONT_SIZE          # ImGui::GetTextLineHeight(), as in config

    def dsep(x0, x1, sy):
        R(x0, sy, x1, sy + 1, C_BORDER)
        return sy + 1 + ITEM_SPACING_Y

    T(CX0, CY0 + (LINE_H - FONT_SIZE) / 2, "Default", C_TEXT)
    T(CX0 + 0.7, CY0 + (LINE_H - FONT_SIZE) / 2, "Default", C_TEXT)  # row 151 faux bold
    y = CY0 + LINE_ADV
    R(CX0, y, CX1, y + 1, C_BORDER)
    y += 1 + ITEM_SPACING_Y
    hint = "No section has been selected. Click a button on the left navbar."
    T(CX0, y, hint, C_TEXT)
    y += TEXT_LH + ITEM_SPACING_Y
    y = dsep(CX0, CX1, y)
    T(CX0, y, "Diagnostics", C_TEXT)
    y += TEXT_LH + ITEM_SPACING_Y
    # Perf::DrawGraph: 60 px of frame-time history on a dark panel
    gh = 60
    R(CX0, y, CX1, y + gh, (16, 31, 52))
    R(CX0, y, CX1, y + 1, C_BORDER)
    R(CX0, y + gh - 1, CX1, y + gh, C_BORDER)
    pts = []
    for k in range(60):
        px = CX0 + 2 + (CX1 - CX0 - 4) * k / 59.0
        v = 0.35 + 0.22 * math.sin(k * 0.55) + 0.10 * math.sin(k * 1.7 + 1.0)
        pts.append((px, y + gh - 4 - v * (gh - 10)))
    d.line([(px * S, py * S) for px, py in pts], fill=C_ACCENT, width=S,
           joint="curve")
    y += gh + ITEM_SPACING_Y
    diag = "Menu open 00:12:34  |  87 actions  |  144 FPS now"
    T(CX0, y, diag, C_MUT)
    y += TEXT_LH + ITEM_SPACING_Y
    y = dsep(CX0, CX1, y)
    T(CX0, y, "Session activity", C_TEXT)
    bh, bw_copy, bw_clear = 20, 50, 60
    x_clear = CX1 - bw_clear
    x_copy = x_clear - 4 - bw_copy
    by = y + (TEXT_LH - bh) / 2 - 1
    for bx, bw, bl in ((x_copy, bw_copy, "Copy"), (x_clear, bw_clear, "Clear")):
        R(bx, by, bx + bw, by + bh, C_BUTTON)
        T(bx + (bw - TW(bl)) / 2, by + (bh - FONT_SIZE) / 2, bl, C_TEXT)
    y += TEXT_LH + ITEM_SPACING_Y
    for ent in ("[12:00:09] Diagnostics copied to the clipboard.",
                "[12:00:04] Execute requested for esx_extended (not implemented).",
                "[12:00:01] Loaded C:\\scripts\\sync.lua (412 bytes) into the editor."):
        T(CX0, y, ent, C_TEXT)
        y += TEXT_LH + ITEM_SPACING_Y   # TextWrapped line advance

    # --- the landing column is the widest in the shell, but the hint and the
    # uptime line are single ImGui::Text calls, and the Copy/Clear pair shares
    # its line with the heading: assert all of it fits ---
    cw = CX1 - CX0
    for t in (hint, diag, "Session activity"):
        assert TW(t) <= cw, "landing line clipped: " + t
    assert x_copy >= CX0 + TW("Session activity") + ITEM_SPACING_X, \
        "Copy/Clear row collides with the heading"
    assert y <= CY1 + 0.5, "landing overflows: %.1f > %.1f" % (y, CY1)


if TAB == "config":
    # Warn card (KindColor -> red bar): the honest answer to flipping one of the
    # two inert switches.  Safemode is drawn off above, because this is the frame
    # right after that flip.
    # row 202: the warn bar joined the project's ramp red (255,107,107).
    draw_toast("Safe Mode is not implemented; the switch has no effect.", RGBA(255, 107, 107))
elif TAB in ("resources", "menus", "gameplay", "default"):
    # No toast here: the frame shows the tab right after opening it, and a card
    # anchored 10px off the bottom-right would cover content these views exist
    # to show (the dump button block, row 86 / the Run stubs / the gameplay
    # rows).
    pass
else:
    draw_toast("Dump saved to Dumps", C_ACCENT)      # Success card


# window chrome (menu_style.h + menu.cpp): rounded corners on a desktop
# background, three-rect drop shadow behind, exactly as the DLL draws it
M, RAD = 28, 10
_mask = Image.new("L", (W * S, H * S), 0)
ImageDraw.Draw(_mask).rounded_rectangle([0, 0, W * S - 1, H * S - 1], radius=RAD * S, fill=255)
canvas = Image.new("RGBA", ((W + 2 * M) * S, (H + 2 * M) * S), (12, 18, 28, 255))
_shadow = Image.new("RGBA", (W * S, H * S), (0, 0, 0, 0))
ImageDraw.Draw(_shadow).rounded_rectangle([0, 0, W * S - 1, H * S - 1], radius=RAD * S,
                                          fill=(0, 0, 0, 150))
_shadow = _shadow.filter(ImageFilter.GaussianBlur(9 * S))
canvas.alpha_composite(_shadow, (M * S, (M + 12) * S))
canvas.paste(img, (M * S, M * S), _mask)

canvas.save(OUT, optimize=True)
os.unlink(fa_path)
print("geschrieben:", OUT, "(%s-Tab)" % TAB, os.path.getsize(OUT), "Bytes", canvas.size)
