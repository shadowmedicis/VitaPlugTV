#!/usr/bin/env python3
"""Writes assets/design/bg0.svg (LiveArea, 840x500) and pic0.svg (boot picture, 960x544):
rows of Plug & Play pictograms (TV consoles, joysticks, Game Keys, gamepads, paddles...)
behind the VitaPlugTV logo. Original drawings, no game artwork. Then: scripts/vita.sh scripts/make_assets.sh
"""
import os

ICONS = {
    "tv": '<path d="M10 2 L15 9 M26 2 L21 9" stroke-linecap="round"/><rect x="2" y="9" width="32" height="24" rx="7"/>'
          '<path d="M9 21 h8 M13 17 v8" stroke-linecap="round"/><circle cx="25" cy="18" r="1.8" fill="currentColor"/>'
          '<circle cx="28" cy="21" r="1.8" fill="currentColor"/><circle cx="25" cy="24" r="1.8" fill="currentColor"/>',
    "joystick": '<rect x="4" y="22" width="28" height="10" rx="3"/><path d="M18 22 V9" stroke-linecap="round" stroke-width="3"/>'
                '<circle cx="18" cy="7" r="4" fill="currentColor"/><circle cx="27" cy="27" r="2" fill="currentColor"/>',
    "gamekey": '<rect x="8" y="2" width="20" height="24" rx="3"/><rect x="12" y="6" width="12" height="9" rx="1.5"/>'
               '<rect x="12" y="26" width="12" height="6" fill="currentColor"/>',
    "pad": '<rect x="2" y="9" width="32" height="18" rx="8"/><path d="M9 18 h7 M12.5 14.5 v7" stroke-linecap="round"/>'
           '<circle cx="24" cy="18" r="2" fill="currentColor"/><circle cx="28" cy="18" r="2" fill="currentColor"/>',
    "star": '<path d="M18 3 L22 14 L33 14 L24 21 L27 32 L18 25 L9 32 L12 21 L3 14 L14 14 Z" stroke-linejoin="round"/>',
    "heart": '<path d="M6 8h4v-4h6v4h4v-4h6v4h4v8h-4v4h-4v4h-4v4h-4v-4h-4v-4h-4v-4h-4z" fill="currentColor" stroke="none"/>',
    "paddle": '<rect x="4" y="6" width="5" height="22" rx="2" fill="currentColor"/><circle cx="27" cy="12" r="4" fill="currentColor"/>'
              '<path d="M12 28 L22 17" stroke-dasharray="3 3"/>',
    "buttons": '<circle cx="18" cy="8" r="4.5"/><circle cx="28" cy="18" r="4.5"/><circle cx="18" cy="28" r="4.5"/><circle cx="8" cy="18" r="4.5"/>',
}
ORDER = ["tv", "joystick", "gamekey", "pad", "star", "heart", "paddle", "buttons"]


def svg(w, h, logo_x, logo_y, logo_size, text=True):
    defs = "".join('<symbol id="%s" viewBox="0 0 36 36"><g fill="none" stroke="currentColor" stroke-width="2.4">%s</g></symbol>' % (k, v)
                   for k, v in ICONS.items())
    uses = []
    step, row_h = 84, 74
    for row in range(int(h / row_h) + 2):
        off = (step / 2) if row % 2 else 0
        for col in range(-1, int(w / step) + 2):
            kind = ORDER[(row * 3 + col * 5 + 64) % 8]
            color = "#FF8A00" if (row + col) % 5 == 0 else "#3A4C9C"
            op = 0.55 if color == "#FF8A00" else 0.6
            uses.append('<use href="#%s" x="%d" y="%d" width="40" height="40" color="%s" opacity="%.2f"/>' % (
                kind, col * step + off + 8, row * row_h + 6, color, op))
    text_svg = f'''  <text x="{logo_x}" y="{logo_y}" font-family="'Exo 2'" font-weight="800" font-style="italic" font-size="{logo_size}"><tspan fill="#fff">Vita</tspan><tspan fill="#FF8A00">Plug</tspan><tspan fill="#fff">TV</tspan></text>
  <text x="{logo_x + 2}" y="{logo_y + logo_size * 0.62:.0f}" font-family="'Exo 2'" font-weight="500" font-style="italic" font-size="{logo_size * 0.36:.0f}" fill="#C9D2F0">Plug &amp; Play classics on PS Vita</text>
  <text x="{logo_x + 2}" y="{logo_y + logo_size * 1.05:.0f}" font-family="'Exo 2'" font-weight="600" font-size="{logo_size * 0.28:.0f}" fill="#FF8A00">by shadowmedicis</text>
''' if text else ""
    return f'''<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">
  <defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#0E1739"/><stop offset="1" stop-color="#070C22"/></linearGradient>
  <radialGradient id="v" cx="0.3" cy="0.3" r="0.8"><stop offset="0" stop-color="#0B1230" stop-opacity="0.92"/><stop offset="0.55" stop-color="#0B1230" stop-opacity="0.55"/><stop offset="1" stop-color="#0B1230" stop-opacity="0.15"/></radialGradient>
  {defs}</defs>
  <rect width="{w}" height="{h}" fill="url(#g)"/>
  {"".join(uses)}
  <rect width="{w}" height="{h}" fill="url(#v)"/>
  <path d="M-10 {h - 20} Q{w * 0.57:.0f} {h - 14} {w + 10} {h * 0.58:.0f}" fill="none" stroke="#1E43A6" stroke-width="3"/>
  <path d="M{w * 0.3:.0f} {h + 8} Q{w * 0.74:.0f} {h - 30} {w + 10} {h * 0.69:.0f}" fill="none" stroke="#FF8A00" stroke-width="4"/>
{text_svg}</svg>
'''


if __name__ == "__main__":
    d = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "assets", "design")
    open(os.path.join(d, "bg0.svg"), "w").write(svg(840, 500, 44, 100, 64))
    open(os.path.join(d, "pic0.svg"), "w").write(svg(960, 544, 60, 250, 84))
    # the app's own menu backdrop (drawn as one picture: no per-frame vector work on the console)
    open(os.path.join(d, "backdrop.svg"), "w").write(svg(960, 544, 0, 0, 10, text=False))
    print("bg0.svg, pic0.svg, backdrop.svg written")
