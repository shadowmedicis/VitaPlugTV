#!/usr/bin/env python3
"""mame2driver: turn a MAME SPG24x JAKKS driver source into a VitaPlugTV driver file.

    python3 tools/mame2driver/mame2driver.py path/to/mame/src/mame/tvgames/spg2xx_jakks_gkr.cpp > jakks_gkr.ini
    python3 tools/mame2driver/mame2driver.py path/to/mame/src/mame/tvgames/spg2xx_jakks.cpp > jakks.ini
    python3 tools/mame2driver/mame2driver.py --spg110 path/to/mame/src/mame/tvgames/spg110.cpp > spg110.ini
    python3 tools/mame2driver/mame2driver.py --unsupported SOC path/to/other.cpp > other.ini   (known, not emulated)

Only sets wired like the boards the core emulates are written (SPG24x, inputs on port A,
I2C 24C16 / 24C04 EEPROM on port C, ADC sticks, mem_map_1m/2m/4m); the others are listed as skipped.

Then install the .ini with the app's importer (home > "Importer un jeu") or copy it to
ux0:data/vitaplugtv/drivers/. Format: docs/DRIVERS.md.

Read from MAME: ROM_START blocks (ROM file, size, CRC), CONS lines (year, set, machine config,
input ports, maker, title), the machine configurations (memory map 1m/2m/4m, I2C_24C16,
adc_in bindings) and INPUT_PORTS (P1 bits, P3 default). Sets whose ROM is not loaded with
ROM_LOAD16_WORD_SWAP, or whose configuration cannot be resolved, are skipped with a comment.
The generated data is factual metadata from MAME (BSD-3-Clause); no ROM content.
"""
import os
import re
import sys


def blocks(src, start_re, end_token):
    out = {}
    for m in re.finditer(start_re, src):
        end = src.index(end_token, m.end())
        out[m.group(1)] = src[m.end():end]
    return out


# port handlers the VitaPlugTV board reproduces exactly (anything else: the set is skipped)
PORT_IN_OK = {
    "a": {("io", "P1"): "plain", ("fn", "jakks_state", "base_porta_r"): "plain",
          ("fn", "spg2xx_game_state", "base_porta_r"): "plain", ("fn", "jakks_gkr_state", "jakks_porta_key_io_r"): "key",
          ("fn", "spg2xx_game_lpetshop_state", "porta_r"): "sda",                  # I2C SDA on bit 0, nothing else
          ("fn", "spg2xx_game_hasbro_93lc66_state", "whacmole_porta_r"): "e93"},   # 93C66 DO on bit 3, nothing else
    "b": {None: "", ("io", "P2"): "p2", ("fn", "spg2xx_game_state", "base_portb_r"): "p2",
          ("fn", "spg2xx_game_lpetshop_state", "base_portb_r"): "p2", ("fn", "spg2xx_game_hasbro_93lc66_state", "base_portb_r"): "p2"},
    "c": {None: "", ("io", "P3"): "p3", ("fn", "spg2xx_game_state", "base_portc_r"): "p3",
          ("fn", "spg2xx_game_lpetshop_state", "base_portc_r"): "p3", ("fn", "spg2xx_game_hasbro_93lc66_state", "base_portc_r"): "p3"},
}
PORT_OUT_OK = {   # writes the board ignores (MAME only logs them) or emulates (I2C on port C, GKR key mode)
    "a": {None, ("spg2xx_game_state", "porta_w"), ("jakks_gkr_state", "jakks_porta_key_io_w"),
          ("spg2xx_game_lpetshop_state", "porta_w"),                 # I2C SCL bit 1 / SDA bit 0
          ("spg2xx_game_hasbro_93lc66_state", "whacmole_porta_w")},  # 93C66 CS bit 0, CLK bit 1, DI bit 2
    "b": {None, ("spg2xx_game_state", "portb_w"), ("jakks_gkr_state", "jakks_portb_w"),
          ("spg2xx_game_lpetshop_state", "portb_w")},                # inherited: logs only
    "c": {None, ("spg2xx_game_state", "portc_w"), ("jakks_state", "portc_w"), ("jakks_gkr_state", "gkr_portc_w"),
          ("spg2xx_game_lpetshop_state", "portc_w")},
}


def parse_configs(src):
    """machine config name -> dict(map, eeprom, adc[4], porta, bad)"""
    funcs = {}
    for m in re.finditer(r"void\s+\w+::(\w+)\s*\(\s*machine_config\s*&\s*config\s*\)\s*\{", src):
        depth, i = 1, m.end()
        while depth:
            depth += {"{": 1, "}": -1}.get(src[i], 0)
            i += 1
        funcs[m.group(1)] = src[m.end():i - 1]

    def resolve(name, seen=()):
        if name not in funcs or name in seen:
            return None
        body = funcs[name]
        cfg = {"map": None, "eeprom": 0, "adc": ["-"] * 4, "bad": "", "soc": False, "xram": 0, "pal": False, "spg28x": False,
               "in": {"a": None, "b": None, "c": None}, "out": {"a": None, "b": None, "c": None}}
        for base in re.finditer(r"\b(\w+)\s*\(\s*config\s*\)", body):
            parent = resolve(base.group(1), seen + (name,)) if base.group(1) in funcs else None
            if parent:
                cfg = {"map": parent["map"], "eeprom": parent["eeprom"], "adc": list(parent["adc"]), "bad": parent["bad"],
                       "soc": parent["soc"], "in": dict(parent["in"]), "out": dict(parent["out"]), "xram": parent["xram"],
                       "pal": parent["pal"], "spg28x": parent["spg28x"]}
        if re.search(r"\bSPG24X\s*\(", body):
            cfg["soc"] = True
        if re.search(r"\bSPG28X\s*\(", body):   # an SPG24x limited to 64 sprites
            cfg["soc"] = True
            cfg["spg28x"] = True
        if re.search(r"\b(SPG110|SPG2\w*_PAL|GPL\w*|GCM394\w*|GENERIC_CARTSLOT)\s*\(", body):
            cfg["bad"] = "other SoC or cartridge slot"
        if "set_pal(true)" in body:   # 50 Hz unit (spg2xx_pal): the core runs it at 50 Hz with the PAL flag
            cfg["pal"] = True
        mm = re.search(r"set_addrmap\([^;]*&\w+::(\w+)\s*\)", body)
        if mm:
            m2 = re.fullmatch(r"mem_map_(\dm)", mm.group(1))
            cfg["map"] = m2.group(1) if m2 else None
            cfg["xram"] = 0
            if mm.group(1) == "mem_map_2m_mkram":   # 2M ROM + battery RAM at 0x3e0000-0x3fffff (jak_mk)
                cfg["map"], cfg["xram"] = "2m", 0x3e0000
            elif not m2:
                cfg["bad"] = "memory map " + mm.group(1)
        if "I2C_24C16" in body:
            cfg["eeprom"] = 1
        elif "I2C_24C04" in body:
            cfg["eeprom"] = 4
        elif "I2C_24C08" in body:   # wired by the board's port handlers ("sda" kind), checked below
            cfg["eeprom"] = 8
        elif "I2C_24C02" in body:
            cfg["eeprom"] = 2
        elif "EEPROM_93C66_16BIT" in body:
            cfg["eeprom"] = 66
        elif re.search(r"I2C_24C\w+|EEPROM_\w+", body):
            cfg["bad"] = "EEPROM type"
        for port in "abc":
            mi = re.search(r"port%s_in\(\)\.set(?:_ioport)?\(\s*(?:\"(\w+)\"|FUNC\((\w+)::(\w+)\))" % port, body)
            if mi:
                cfg["in"][port] = ("io", mi.group(1)) if mi.group(1) else ("fn", mi.group(2), mi.group(3))
            mo = re.search(r"port%s_out\(\)\.set\(\s*FUNC\((\w+)::(\w+)\)" % port, body)
            if mo:
                cfg["out"][port] = (mo.group(1), mo.group(2))
        for a in re.finditer(r"adc_in<(\d)>\(\)\.set(?:_ioport)?\(\s*(?:\"(\w+)\"|FUNC\(\w+::(\w+)\))", body):
            ch, port, func = int(a.group(1)), a.group(2), a.group(3)
            what = (port or func or "").lower()
            if func and func not in ("joy_x_read", "joy_y_read"):   # GKR stick handlers: emulated by the core
                cfg["bad"] = "ADC handler " + func
            cfg["adc"][ch] = "y" if ("y" in what.replace("joy", "") or what.endswith("y")) else "x"
        return cfg

    out = {}
    for n in funcs:
        cfg = resolve(n)
        if not cfg:
            continue
        if not cfg["bad"] and not cfg["soc"]:
            cfg["bad"] = "SoC (not SPG24X)"
        for port in "abc":
            if not cfg["bad"] and cfg["in"][port] not in PORT_IN_OK[port]:
                cfg["bad"] = "port %s input %s" % (port.upper(), "::".join(cfg["in"][port][1:]) if cfg["in"][port] else "none")
            if not cfg["bad"] and cfg["out"][port] not in PORT_OUT_OK[port]:
                cfg["bad"] = "port %s output %s" % (port.upper(), "::".join(cfg["out"][port]))
        cfg["porta"] = PORT_IN_OK["a"].get(cfg["in"]["a"], "")
        if not cfg["bad"] and cfg["eeprom"] in (8, 2) and cfg["porta"] != "sda":
            cfg["bad"] = "EEPROM wiring"
        if not cfg["bad"] and (cfg["eeprom"] == 66) != (cfg["porta"] == "e93"):
            cfg["bad"] = "EEPROM wiring"
        out[n] = cfg
    return out


def parse_inputs(src):
    """INPUT_PORTS name -> {'P1': {bit fields}, 'P3': default, 'center': adc default}"""
    raw = blocks(src, r"static\s+INPUT_PORTS_START\(\s*(\w+)\s*\)", "INPUT_PORTS_END")
    cache = {}

    def build(name):
        if name in cache:
            return cache[name]
        body = raw[name]
        ports = {}
        inc = re.search(r"PORT_INCLUDE\(\s*(\w+)\s*\)", body)
        if inc:
            base = build(inc.group(1))
            ports = {k: [dict(e) for e in v] for k, v in base.items()}
        cur = None
        for line in body.splitlines():
            m = re.search(r"PORT_(START|MODIFY)\(\s*\"(\w+)\"\s*\)", line)
            if m:
                cur = m.group(2)
                ports.setdefault(cur, [])
                continue
            if cur is None:
                continue
            b = re.search(r"PORT_BIT\(\s*(0x[0-9a-fA-F]+)\s*,\s*(IP_ACTIVE_HIGH|IP_ACTIVE_LOW|0x[0-9a-fA-F]+)\s*,\s*(IPT_\w+)", line)
            d = re.search(r"PORT_(?:DIP|CONF)NAME\(\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)", line)
            if b:
                mask = int(b.group(1), 16)
                ports[cur] = [e for e in ports[cur] if not (e["mask"] & mask)]
                name_m = re.search(r"PORT_NAME\(\s*\"([^\"]*)\"", line)
                ports[cur].append({"mask": mask, "act": b.group(2), "type": b.group(3), "name": name_m.group(1) if name_m else ""})
            elif d:
                mask = int(d.group(1), 16)
                ports[cur] = [e for e in ports[cur] if not (e["mask"] & mask)]
                ports[cur].append({"mask": mask, "act": d.group(2), "type": "DIP", "name": ""})
        cache[name] = ports
        return ports

    out = {}
    for name in raw:
        ports = build(name)
        def controls(port):
            btn = {k: 0 for k in ("up", "down", "left", "right", "a", "b", "c", "d", "menu", "e", "f")}
            named_menu = 0
            for e in ports.get(port, []):
                t = e["type"]
                if e["act"] not in ("IP_ACTIVE_HIGH", "IP_ACTIVE_LOW"):
                    continue
                m = {"IPT_JOYSTICK_UP": "up", "IPT_JOYSTICK_DOWN": "down", "IPT_JOYSTICK_LEFT": "left",
                     "IPT_JOYSTICK_RIGHT": "right", "IPT_BUTTON1": "a", "IPT_BUTTON2": "b", "IPT_BUTTON3": "c",
                     "IPT_BUTTON4": "d", "IPT_BUTTON5": "e", "IPT_BUTTON6": "f", "IPT_START1": "menu"}.get(t)
                if m:
                    btn[m] |= e["mask"]
                if "menu" in e["name"].lower() or "start" in e["name"].lower():
                    named_menu |= e["mask"]
            # the console's menu/pause button: the one named so, else the button at 0x0020
            if named_menu:
                btn["menu"] = named_menu
                btn["e"] &= ~named_menu
                btn["f"] &= ~named_menu
            elif not btn["menu"] and not menu_on_p3(port):
                for k in ("a", "b", "c", "d"):
                    if btn[k] == 0x0020:
                        btn["menu"] = 0x0020
            return btn
        def menu_on_p3(port):   # the pause / menu button wired to port C (backybbs)
            if port == "P3":
                return 0
            return sum(e["mask"] for e in ports.get("P3", []) if e["type"].startswith("IPT_BUTTON")
                       and e["act"] in ("IP_ACTIVE_HIGH", "IP_ACTIVE_LOW")
                       and ("menu" in e["name"].lower() or "pause" in e["name"].lower()))
        # the controls are on port A (P1); a few boards wire them to port B (P2)
        ctl_port = "P1"
        btn = controls("P1")
        if not (btn["a"] or btn["up"]):
            b2 = controls("P2")
            if b2["a"] or b2["up"]:
                ctl_port, btn = "P2", b2
        def idle(port):
            v = 0
            for e in ports.get(port, []):
                if e["type"] == "DIP":
                    v |= int(e["act"], 16) & e["mask"]
                elif e["act"] == "IP_ACTIVE_LOW":
                    v |= e["mask"]
            return v
        p3 = idle("P3")
        p1_idle = idle("P1")
        low = 0
        for e in ports.get(ctl_port, []):
            if e["act"] == "IP_ACTIVE_LOW" and e["type"] in ("IPT_JOYSTICK_UP", "IPT_JOYSTICK_DOWN", "IPT_JOYSTICK_LEFT",
                                                              "IPT_JOYSTICK_RIGHT", "IPT_BUTTON1", "IPT_BUTTON2",
                                                              "IPT_BUTTON3", "IPT_BUTTON4", "IPT_BUTTON5", "IPT_START1"):
                low |= e["mask"]
        center = 0
        for port in ("JOYX", "JOYY", "DIALX"):
            for e in ports.get(port, []):
                if e["act"].startswith("0x"):
                    center = int(e["act"], 16)
        out[name] = {"btn": btn, "p3": p3, "m3": 0 if btn["menu"] else menu_on_p3(ctl_port), "center": center, "p1": p1_idle, "low": low, "p2": idle("P2"),
                     "has_p2": "P2" in ports, "port": "b" if ctl_port == "P2" else "a"}
    return out


# SPG110 boards (MAME spg110.cpp): every set uses spg110_device's ports PA/PB/PC (read as is, no
# Game-Key logic) and adc_in<0> = JOYX, adc_in<3> = JOYY. The INPUT_PORTS of the file are few and
# irregular (a pinball plunger, controls on port B), so they are transcribed here per INPUT_PORTS
# name, from spg110.cpp; the generator only checks that every set uses one of them.
SPG110_INPUTS = {
    # PA 0100 B1 "Menu", 0200 B2 left flipper, 0400 B4 nudge, 0800 B3 right flipper; JOYY = plunger
    "jak_capb": "a=0100;b=0200;c=0800;d=0400;menu=0100;e=0200;f=0800;adc=0--p;center=800",
    # PA 0020 B5 "Menu / Pause", 0100 B4, 0200 B3, 0400 B2, 0800 B1, 1000-8000 right left down up
    "jak_spdmo": "up=8000;down=4000;left=2000;right=1000;a=0800;b=0400;c=0200;d=0100;menu=0020;adc=0--0",
    # PA 0020 "Menu / Pause", 0800 B1, 1000-8000 right left down up (coloured buttons)
    "jak_bobb": "up=8000;down=4000;left=2000;right=1000;a=0800;menu=0020;adc=0--0",
    # PA player 1: 0100 B4 start, 0200 B2, 0400 B1, 0800 B3, 1000-8000 right left down up; PC bit 0 = 0: two pads
    "easports": "up=8000;down=4000;left=2000;right=1000;a=0400;b=0200;c=0800;d=0100;menu=0100;adc=0--0",
    # PB 0002 B2 back, 0004 B1 enter, 0010 right, 0020 down, 0040 left, 0080 up
    "conyteni": "port=b;up=0080;down=0020;left=0040;right=0010;a=0004;b=0002;adc=0--0",
}
SPG110_CONFIGS = {   # machine config -> extra keys (spg110_game_state::mem_map: ROM 0x004000-0x3fffff)
    "spg110_base": "", "spg110_base_pal": "",
    "easports": ";xram=3e0000", "easports_pal": ";xram=3e0000",   # NVRAM 3e0000-3effff, RAM 3f0000-3fffff
}


def main_spg110(path):
    src = open(path, encoding="utf-8").read()
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    roms = blocks(src, r"ROM_START\(\s*(\w+)\s*\)", "ROM_END")
    name = path.split("/")[-1]
    print("; VitaPlugTV driver file generated by tools/mame2driver --spg110 from %s" % name)
    print("; Data from MAME (BSD-3-Clause, David Haywood). Format: docs/DRIVERS.md")
    commit = os.environ.get("MAME_COMMIT", "")
    print("; MAME marks every SPG110 set MACHINE_NOT_WORKING (imperfect graphics and sound): these are"
          " 'identified' until tested.%s" % (" MAME commit %s." % commit if commit else ""))
    print("; The machine has one refresh rate (60 Hz): PAL sets (50 Hz in MAME) run 20 % fast.")
    n = 0
    for c in re.finditer(r"^CONS\(\s*([\d?]+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*\w+\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*\"([^\"]*)\"\s*,\s*\"([^\"]*)\"", src, re.M):
        year, setname, parent, mcfg, iports, state, init, maker, title = c.groups()
        rom = roms.get(setname, "")
        loads = re.findall(r"ROM_LOAD16_WORD_SWAP\(\s*\"([^\"]+)\"\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*(?:BAD_DUMP\s+)?CRC\(([0-9a-fA-F]+)\)", rom)
        why = ("cartridge slot, no ROM in the console" if not loads else
               "%d ROM chips" % len(loads) if len(loads) != 1 or int(loads[0][1], 16) != 0 else
               "configuration %s" % mcfg if mcfg not in SPG110_CONFIGS else
               "inputs %s" % iports if iports not in SPG110_INPUTS else
               "driver init %s" % init if init not in ("empty_init", "init_crc") else "")
        if why and loads and int(loads[0][1], 16) == 0:
            # known dump that cannot run yet (e.g. two ROM chips): listed so the library names it
            print("\n; %s: %s not supported" % (setname, why))
            print("[%s]" % setname)
            print("title=%s" % title)
            print("maker=%s" % maker)
            print("year=%s" % year)
            print("rom=%s" % loads[0][0])
            print("size=%s" % loads[0][2])
            print("crc=%s" % loads[0][3].lower())
            print("source=MAME %s %s / %s" % (name, mcfg, iports))
            print("machine=unsupported:SPG110")
            continue
        if why:
            print("\n; %s skipped (%s not supported)" % (setname, why))
            continue
        rname, _, size, crc = loads[0]
        spec = "gkr:soc=110;map=4m;pa=plain;p3=0;%s%s;name=spg110" % (SPG110_INPUTS[iports], SPG110_CONFIGS[mcfg])
        print("\n[%s]" % setname)
        print("title=%s" % title)
        print("maker=%s" % maker)
        print("year=%s" % year)
        print("rom=%s" % rname)
        print("size=%s" % size)
        print("crc=%s" % crc.lower())
        print("source=MAME %s %s / %s" % (name, mcfg, iports))
        print("machine=%s" % spec)
        n += 1
    print("\n; %d sets" % n)


def main():
    if len(sys.argv) == 3 and sys.argv[1] == "--spg110":
        main_spg110(sys.argv[2])
        return
    unsupported = None
    if len(sys.argv) == 4 and sys.argv[1] == "--unsupported":
        unsupported = sys.argv[2]   # list the sets as known but not emulated (e.g. another SoC)
        sys.argv = [sys.argv[0], sys.argv[3]]
    if len(sys.argv) != 2:
        print(__doc__, file=sys.stderr)
        sys.exit(2)
    src = open(sys.argv[1], encoding="utf-8").read()
    # commented-out code must not count (e.g. jak_wof's disabled adc_in lines and DIALX port)
    src = re.sub(r"/\*.*?\*/", "", src, flags=re.S)
    src = re.sub(r"//[^\n]*", "", src)
    commit_hint = ""
    roms = blocks(src, r"ROM_START\(\s*(\w+)\s*\)", "ROM_END")
    cfgs = parse_configs(src)
    inputs = parse_inputs(src)
    print("; VitaPlugTV driver file generated by tools/mame2driver from %s" % sys.argv[1].split("/")[-1])
    print("; Data from MAME (BSD-3-Clause, Ryan Holtz, David Haywood). Format: docs/DRIVERS.md")
    commit = os.environ.get("MAME_COMMIT", "")
    if commit:
        commit_hint = " MAME commit %s." % commit
    print("; Compatibility of these sets is NOT verified: they are 'identifie' until tested.%s" % commit_hint)
    n = 0
    for c in re.finditer(r"^CONS\(\s*(\d+)\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*\w+\s*,\s*(\w+)\s*,\s*(\w+)\s*,\s*\w+\s*,\s*(\w+)\s*,\s*\"([^\"]*)\"\s*,\s*\"([^\"]*)\"", src, re.M):
        year, setname, parent, mcfg, iports, init, maker, title = c.groups()
        rom = roms.get(setname, "")
        lm = re.search(r"ROM_LOAD16_WORD_SWAP\(\s*\"([^\"]+)\"\s*,\s*0x0+\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*CRC\(([0-9a-fA-F]+)\)", rom)
        if unsupported:
            lm = re.search(r"ROM_LOAD16_WORD_SWAP\(\s*\"([^\"]+)\"\s*,\s*0x0+\s*,\s*(0x[0-9a-fA-F]+)\s*,\s*CRC\(([0-9a-fA-F]+)\)", rom)
            if not lm:
                continue
            print("\n[%s]" % setname)
            print("title=%s" % title)
            print("maker=%s" % maker)
            print("year=%s" % year)
            print("rom=%s" % lm.group(1))
            print("size=%s" % lm.group(2))
            print("crc=%s" % lm.group(3).lower())
            print("source=MAME %s %s" % (sys.argv[1].split("/")[-1], mcfg))
            print("machine=unsupported:%s" % unsupported)
            n += 1
            continue
        cfg = cfgs.get(mcfg)
        inp = inputs.get(iports)
        why = ("ROM layout" if not lm else "configuration %s" % mcfg if not cfg else cfg["bad"] or
               ("no memory map in %s" % mcfg if not cfg["map"] else "inputs %s" % iports if not inp else
                "driver init %s" % init if init not in ("empty_init", "init_crc") else ""))   # init_crc only logs
        if not why and not (inp["btn"]["a"] or inp["btn"]["up"]):
            why = "controls outside port A (%s)" % iports
        if why:
            print("\n; %s skipped (%s not supported)" % (setname, why))
            continue
        b = inp["btn"]
        spec = "gkr:map=%s;eeprom=%d;up=%04x;down=%04x;left=%04x;right=%04x;a=%04x;b=%04x;c=%04x;d=%04x;menu=%04x;p3=%04x;adc=%s;center=%03x" % (
            cfg["map"], cfg["eeprom"], b["up"], b["down"], b["left"], b["right"], b["a"], b["b"], b["c"], b["d"], b["menu"],
            inp["p3"], "".join(cfg["adc"]), inp["center"])
        if inp["m3"]:
            spec += ";m3=%04x" % inp["m3"]
        if b["e"]:
            spec += ";e=%04x" % b["e"]
        if b["f"]:
            spec += ";f=%04x" % b["f"]
        if cfg.get("pal"):
            spec += ";pal=1"
        if cfg.get("spg28x"):
            spec += ";soc=28x"
        if cfg.get("xram"):
            spec += ";xram=%06x" % cfg["xram"]
        if cfg["porta"] == "sda":
            spec += ";i2c=a"
        if cfg["porta"] in ("plain", "sda", "e93"):   # generic boards (keys absent on GKR, whose spec stays as before)
            spec += ";pa=plain"
            if inp["p1"]:
                spec += ";p1=%04x" % inp["p1"]
            if inp["low"]:
                spec += ";low=%04x" % inp["low"]
            if inp["port"] == "b":   # controls on port B: its idle value is the base of the pressed bits
                spec += ";port=b;p2=%04x" % inp["p2"]
            elif cfg["in"]["b"] and inp["p2"]:
                spec += ";p2=%04x" % inp["p2"]
        spec += ";name=%s" % ("spg24x-" + mcfg.replace("jakks_gkr_", "").replace("jakks_gkr", "base").replace("spg2xx_", "").replace("jakks_", ""))[:23]
        print("\n[%s]" % setname)
        print("title=%s" % title)
        print("maker=%s" % maker)
        print("year=%s" % year)
        print("rom=%s" % lm.group(1))
        print("size=%s" % lm.group(2))
        print("crc=%s" % lm.group(3).lower())
        print("source=MAME %s %s / %s" % (sys.argv[1].split("/")[-1], mcfg, iports))
        print("machine=%s" % spec)
        n += 1
    print("\n; %d sets" % n)


if __name__ == "__main__":
    main()
