#!/usr/bin/env python3
"""vptv_meta: build VitaPlugTV info packs (artwork/<set>/) for recognised games.

    python3 tools/metadata/vptv_meta.py --drivers drivers/jakks_gkr.ini --out packs [--sets jak_spdm,jak_sith]
                                        [--rom path/to/dump.zip ...] [--offline] [--vptv-run build-desktop/vptv_run]

Then copy packs/<set>/ to ux0:data/vitaplugtv/artwork/<set>/ (or import the folder with the app's explorer:
START on the folder).

Sources, in order (each field keeps the first source that has it):
  1. MAME driver data (drivers/*.ini): title, publisher / developer, year, ROM, hardware. Offline, always.
  2. Your dump (--rom): identified by CRC, then run headless with the VitaPlugTV core to capture a
     title screen and an in-game screenshot (your own pictures, nothing downloaded).
  3. ScreenScraper.fr, only with YOUR credentials in the environment (SS_DEVID, SS_DEVPASSWORD, SS_USER,
     SS_PASSWORD): box art, screenshot, synopsis, genre, players. Not exercised by the test suite.
  4. Wikipedia / Wikimedia Commons (free licences): description of the product line and a freely licensed
     hardware photo when one exists, with author and licence written into the pack's credits.

Images are converted to PNG with macOS 'sips' or ImageMagick. Downloaded artwork stays in your packs: it is not
part of the VitaPlugTV repository or release.
"""
import argparse
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
import urllib.parse
import urllib.request
import zipfile
import zlib

UA = "VitaPlugTV-metadata/0.1 (homebrew emulator; info packs)"

# ------------------------------------------------------------------ helpers

def http_get(url, binary=False, tries=3):
    for i in range(tries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": UA})
            with urllib.request.urlopen(req, timeout=20) as r:
                data = r.read()
                return data if binary else data.decode("utf-8", "replace")
        except Exception as e:  # rate limits, timeouts
            if i == tries - 1:
                print("  ! %s: %s" % (url.split("?")[0], e), file=sys.stderr)
                return None
            time.sleep(1.5 * (i + 1))


def http_json(url):
    t = http_get(url)
    if not t:
        return None
    try:
        return json.loads(t)
    except ValueError:
        return None


def to_png(src, dst, max_side=None, square=None, fill=None):
    """convert / resize with sips (macOS) or ImageMagick; returns True on success"""
    if shutil.which("sips"):
        cmd = ["sips", "-s", "format", "png"]
        if max_side:
            cmd += ["-Z", str(max_side)]
        cmd += [src, "--out", dst]
        ok = subprocess.run(cmd, capture_output=True).returncode == 0
        if ok and square:
            ok = subprocess.run(["sips", "-Z", str(square), "-p", str(square), str(square), "--padColor", "0B1230", dst],
                                capture_output=True).returncode == 0
        if ok and fill:   # cover the box, then crop the centre (keeps the aspect ratio)
            w, h = fill
            ok = subprocess.run(["sips", "--resampleWidth", str(w), dst], capture_output=True).returncode == 0 and \
                 subprocess.run(["sips", "--cropToHeightWidth", str(h), str(w), dst], capture_output=True).returncode == 0
        return ok and os.path.exists(dst)
    im = shutil.which("magick") or shutil.which("convert")
    if im:
        cmd = [im, src]
        if max_side:
            cmd += ["-resize", "%dx%d>" % (max_side, max_side)]
        if square:
            cmd += ["-resize", "%dx%d" % (square, square), "-background", "#0B1230", "-gravity", "center", "-extent", "%dx%d" % (square, square)]
        if fill:
            cmd += ["-resize", "%dx%d^" % fill, "-gravity", "center", "-extent", "%dx%d" % fill]
        cmd += ["png32:" + dst]
        return subprocess.run(cmd, capture_output=True).returncode == 0
    if src.lower().endswith(".png") and not (max_side or square or fill):
        shutil.copy(src, dst)
        return True
    print("  ! no image converter (sips or ImageMagick)", file=sys.stderr)
    return False


def read_drivers(path):
    sets, cur = {}, None
    for line in open(path, encoding="utf-8"):
        line = line.strip()
        if line.startswith("["):
            cur = line.strip("[]")
            sets[cur] = {"set": cur}
        elif cur and "=" in line and not line.startswith(";"):
            k, v = line.split("=", 1)
            sets[cur][k] = v
    return sets


def rom_crc(path):
    if path.lower().endswith(".zip"):
        with zipfile.ZipFile(path) as z:
            e = max(z.infolist(), key=lambda i: i.file_size)
            return "%08x" % e.CRC, e.file_size
    data = open(path, "rb").read()
    return "%08x" % (zlib.crc32(data) & 0xffffffff), len(data)


def split_maker(maker):
    """'JAKKS Pacific, Inc. / Digital Eclipse' -> publisher, developer"""
    parts = [p.strip() for p in maker.split("/")]
    return parts[0], (parts[1] if len(parts) > 1 else "")


def clean_title(title):
    return re.sub(r"\s*\(.*\)\s*$", "", title).strip()

# ------------------------------------------------------------------ providers

def from_driver(info, d):
    pub, dev = split_maker(d.get("maker", ""))
    info.setdefault("title", clean_title(d.get("title", d["set"])))
    info.setdefault("mame_title", d.get("title", ""))
    info.setdefault("publisher", pub)
    if dev:
        info.setdefault("developer", dev)
    info.setdefault("year", d.get("year", ""))
    gk = "Game-Key" in d.get("title", "")
    info.setdefault("hardware", "JAKKS Pacific Plug It In & Play TV Games%s · SunPlus SPG24x" % (" · Game-Key Ready" if gk else ""))
    t, y = info["title"], info.get("year", "")
    by = (", d\u00e9velopp\u00e9e par %s" % dev) if dev else ""
    by_en = (", developed by %s" % dev) if dev else ""
    gk_fr = " Compatible avec les Game-Keys, des clés d'extension qui ajoutent des jeux." if gk else ""
    gk_en = " Compatible with GameKeys, expansion keys that add games." if gk else ""
    info.setdefault("description_fr", "%s est une console TV Plug & Play de %s (%s)%s. "
                    "La manette contient le jeu et se branche directement sur la télévision.%s" % (t, pub, y, by, gk_fr))
    info.setdefault("description", "%s is a %s Plug & Play TV game (%s)%s. "
                    "The controller holds the game and plugs straight into the TV.%s" % (t, pub, y, by_en, gk_en))
    info["credits"].append("Fiche : MAME (%s)" % d.get("source", "driver"))


def from_rom(info, d, rom, vptv_run, pack):
    """title screen + gameplay screenshot from the user's own dump"""
    if not vptv_run or not os.path.exists(vptv_run):
        print("  - no vptv_run binary: no screenshot from the dump", file=sys.stderr)
        return
    for name, key, frames in (("title", "title_screen", 300), ("screenshot", "screenshot", 1500)):
        out = os.path.join(pack, name + ".png")
        r = subprocess.run([vptv_run, "--rom", rom, "--machine", d["machine"], "--frames", str(frames),
                            "--png-last", out, "--quiet", "--input", "400-410:M,700-710:A,900-1400:R"], capture_output=True)
        if r.returncode == 0 and os.path.exists(out):
            info.setdefault(key, name + ".png")
    if "screenshot" in info:
        info["credits"].append("Captures : générées par VitaPlugTV depuis votre dump")


def from_screenscraper(info, d, crc, size, pack):
    env = {k: os.environ.get(k) for k in ("SS_DEVID", "SS_DEVPASSWORD", "SS_USER", "SS_PASSWORD")}
    if not all(env.values()):
        return
    q = {"devid": env["SS_DEVID"], "devpassword": env["SS_DEVPASSWORD"], "softname": "vitaplugtv",
         "ssid": env["SS_USER"], "sspassword": env["SS_PASSWORD"], "output": "json", "systemeid": "75",
         "romtype": "rom", "romnom": d["set"] + ".zip"}
    if crc:
        q["crc"] = crc
        q["romtaille"] = str(size)
    js = http_json("https://api.screenscraper.fr/api2/jeuInfos.php?" + urllib.parse.urlencode(q))
    jeu = (js or {}).get("response", {}).get("jeu")
    if not jeu:
        print("  - ScreenScraper: no entry", file=sys.stderr)
        return

    def pick(lst, langs=("fr", "en", "wor", "us", "eu")):
        for l in langs:
            for e in lst or []:
                if e.get("langue") == l or e.get("region") == l:
                    return e.get("text")
        return (lst or [{}])[0].get("text")
    syn_fr = next((s.get("text") for s in jeu.get("synopsis", []) if s.get("langue") == "fr"), None)
    syn_en = next((s.get("text") for s in jeu.get("synopsis", []) if s.get("langue") == "en"), None)
    if syn_fr:
        info["description_fr"] = syn_fr
    if syn_en:
        info["description"] = syn_en
    if jeu.get("developpeur", {}).get("text"):
        info["developer"] = jeu["developpeur"]["text"]
    if jeu.get("editeur", {}).get("text"):
        info["publisher"] = jeu["editeur"]["text"]
    if jeu.get("joueurs", {}).get("text"):
        info["players"] = jeu["joueurs"]["text"]
    genres = jeu.get("genres") or []
    if genres:
        info["genre"] = pick(genres[0].get("noms", []))
    wanted = {"box-2D": "cover", "ss": "screenshot", "sstitle": "title_screen", "wheel": "logo", "support-2D": "hardware_photo"}
    for m in jeu.get("medias", []):
        key = wanted.get(m.get("type"))
        if key and key not in info and m.get("url"):
            raw = http_get(m["url"], binary=True)
            if raw:
                tmp = os.path.join(pack, "_dl")
                open(tmp, "wb").write(raw)
                fname = {"title_screen": "title", "hardware_photo": "hardware"}.get(key, key) + ".png"
                if to_png(tmp, os.path.join(pack, fname), max_side=512):
                    info[key] = fname
                os.remove(tmp)
    info["credits"].append("Médias et textes : ScreenScraper.fr")


COMMONS_API = "https://commons.wikimedia.org/w/api.php"
# a freely licensed photo of the product line, used when no photo of the exact unit exists
SERIES_FALLBACK = {"Game-Key": "File:Nicktoons Gamekey.JPG"}


def commons_info(file_title):
    js = http_json(COMMONS_API + "?" + urllib.parse.urlencode({
        "action": "query", "titles": file_title, "prop": "imageinfo", "iiprop": "url|extmetadata",
        "iiurlwidth": "640", "format": "json"}))
    for p in ((js or {}).get("query", {}).get("pages", {}) or {}).values():
        ii = (p.get("imageinfo") or [{}])[0]
        meta = ii.get("extmetadata", {})
        lic = meta.get("LicenseShortName", {}).get("value", "")
        artist = re.sub(r"<[^>]+>", "", meta.get("Artist", {}).get("value", "")).strip()
        if ii.get("thumburl") and lic:
            return ii["thumburl"], lic, artist, ii.get("descriptionurl", "")
    return None


def from_wikimedia(info, d, pack):
    title = info["title"]
    franchise = re.split(r"[:(]", title)[0].strip()
    # 1) a free photo of this exact unit
    found = None
    js = http_json(COMMONS_API + "?" + urllib.parse.urlencode({
        "action": "query", "list": "search", "srnamespace": "6", "srlimit": "10", "format": "json",
        "srsearch": '"%s" Jakks' % franchise}))
    for r in ((js or {}).get("query", {}).get("search") or []):
        if franchise.lower().split()[0] in r["title"].lower() and "jakks" in (r.get("snippet", "") + r["title"]).lower():
            found = (r["title"], "unit")
            break
    if not found and "Game-Key" in info.get("mame_title", ""):
        found = (SERIES_FALLBACK["Game-Key"], "series")
    if found and "hardware_photo" not in info:
        ci = commons_info(found[0])
        if ci:
            url, lic, artist, page = ci
            raw = http_get(url, binary=True)
            if raw:
                tmp = os.path.join(pack, "_dl")
                open(tmp, "wb").write(raw)
                if to_png(tmp, os.path.join(pack, "hardware.png"), max_side=512):
                    info["hardware_photo"] = "hardware.png"
                    info["hardware_caption"] = ("Matériel de la gamme (GameKey)" if found[1] == "series" else "Matériel")
                    info["credits"].append("Photo : %s, %s, Wikimedia Commons" % (artist or "auteur inconnu", lic))
                os.remove(tmp)
    # 2) the product line text (CC BY-SA), appended to the descriptions
    js = http_json("https://en.wikipedia.org/api/rest_v1/page/summary/Plug-%26-Play_TV_Games")
    if js and js.get("extract") and "wiki_series" not in info:
        info["wiki_series"] = js["extract"]
        info["credits"].append("Texte de la gamme : Wikipedia « Plug-&-Play TV Games » (CC BY-SA 4.0)")

# ------------------------------------------------------------------ pack

def write_pack(info, pack):
    keys = ["set", "title", "mame_title", "developer", "publisher", "year", "genre", "players", "hardware",
            "description", "description_fr", "wiki_series", "cover", "title_screen", "screenshot", "hardware_photo",
            "hardware_caption", "logo", "icon", "background"]
    with open(os.path.join(pack, "info.ini"), "w", encoding="utf-8") as f:
        f.write("; VitaPlugTV info pack (tools/metadata/vptv_meta.py). Not part of the VitaPlugTV release.\n[game]\n")
        for k in keys:
            if info.get(k):
                f.write("%s=%s\n" % (k, str(info[k]).replace("\n", " ").strip()))
        f.write("credits=%s\n" % " · ".join(info["credits"]))


def build(d, out, roms_by_crc, offline, vptv_run):
    pack = os.path.join(out, d["set"])
    os.makedirs(pack, exist_ok=True)
    info = {"set": d["set"], "credits": []}
    rom = roms_by_crc.get(d.get("crc", "").lower())
    from_driver(info, d)
    if rom:
        crc, size = rom_crc(rom)
        from_rom(info, d, rom, vptv_run, pack)
    else:
        crc, size = d.get("crc"), int(d.get("size", "0"), 0)
    if not offline:
        from_screenscraper(info, d, crc, size, pack)
        from_wikimedia(info, d, pack)
    # derived images: icon from the cover / title screen, background from the screenshot
    src = next((os.path.join(pack, info[k]) for k in ("cover", "title_screen", "screenshot", "hardware_photo") if info.get(k)), None)
    if src and to_png(src, os.path.join(pack, "icon.png"), square=128):
        info["icon"] = "icon.png"
    bsrc = next((os.path.join(pack, info[k]) for k in ("screenshot", "title_screen", "cover") if info.get(k)), None)
    if bsrc and to_png(bsrc, os.path.join(pack, "background.png"), fill=(480, 272)):
        info["background"] = "background.png"
    write_pack(info, pack)
    return pack, info


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--drivers", required=True, action="append", help="driver .ini (repeatable)")
    ap.add_argument("--out", required=True)
    ap.add_argument("--sets", help="comma-separated MAME sets (default: the sets of the given dumps, else all)")
    ap.add_argument("--rom", action="append", default=[], help="your dump(s): identified by CRC, used for screenshots")
    ap.add_argument("--offline", action="store_true", help="MAME data and your dumps only (no network)")
    ap.add_argument("--vptv-run", default="build-host/vptv_run", help="desktop core runner (scripts/build_host_tools.sh)")
    a = ap.parse_args()
    sets = {}
    for p in a.drivers:
        sets.update(read_drivers(p))
    roms_by_crc = {}
    for r in a.rom:
        crc, _ = rom_crc(r)
        roms_by_crc[crc] = r
        match = [s for s in sets.values() if s.get("crc", "").lower() == crc]
        print("%s: crc %s -> %s" % (r, crc, match[0]["set"] if match else "not in the drivers"))
    if a.sets:
        wanted = a.sets.split(",")
    elif roms_by_crc:
        wanted = [s["set"] for s in sets.values() if s.get("crc", "").lower() in roms_by_crc]
    else:
        wanted = list(sets)
    for s in wanted:
        if s not in sets:
            print("%s: unknown set" % s, file=sys.stderr)
            continue
        pack, info = build(sets[s], a.out, roms_by_crc, a.offline, a.vptv_run)
        have = [k for k in ("cover", "title_screen", "screenshot", "hardware_photo", "icon", "background") if info.get(k)]
        print("%-10s %-45.45s %s" % (s, info["title"], ", ".join(have) or "text only"))


if __name__ == "__main__":
    main()
