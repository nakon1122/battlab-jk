"""Pictures of every Cloud Screen page, made by the real screen code (tools/sim): demo data in, PNG out.
usage: LGFX=... AJ=... python3 tools/sim/shots.py <outdir>   (ES=1 = 4 inch ES3C40P)"""
import json, math, os, random, subprocess, sys
from PIL import Image
H = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.abspath(sys.argv[1]); os.makedirs(OUT, exist_ok=True)
random.seed(4)
def cells(n, base, sp): return [round(base + random.uniform(-sp, sp), 3) for _ in range(n)]
def dev(id, n, age, g="", pf=None, **d): return {"id": id, "n": n, "age": age, "g": g, **({"pf": pf} if pf else {}), "d": d}
JK = dict(v=[3.65, 3.45, 2.6, 2.9, 2.5, 3.4, .01, 2, 100, 200, 60, 65, 0, 90, 300], sw=[True, True, True])
SYS = dev("i0", "ระบบขนาน SNA 6K x2", 4, inv=dict(m="SNA 6K"), par=2, pgroup="A", ppv=5120, pload=2380, pgrid=0, soc=78, v=53.1, i=51.6, p=2740, state="solar", fw="2.11.3")
U1 = dev("i1", "SNA 6K ตัวที่ 1", 4, inv=dict(m="SNA"), pgroup="A", ppv=2600, pload=1200, pgrid=0, soc=78, v=53.1, i=26, p=1380, fw="2.11.3")
U2 = dev("i2", "SNA 6K ตัวที่ 2", 5, inv=dict(m="SNA"), pgroup="A", ppv=2520, pload=1180, pgrid=0, soc=78, v=53.1, i=25, p=1360, fw="2.11.3")
B4 = dev("b4", "BATTSOLAR", 6, bank=4, state="charging", bms="JK", fw="2.11.3", soc=78, v=53.12, i=51.6, p=2741, t1=31, t2=32, mos=36, cmin=3.316, cmax=3.324, cap=1200, cyc=41, chg=True, dsg=True, ein=18.2, eout=9.6)
UPS = dev("u1", "UPS ห้องทำงาน", 9, "ห้องทำงาน", dict(type="ups"), state="idle", bms="JK", fw="2.11.3", soc=96, v=54.6, i=0, p=0, t1=29, t2=29, mos=31, cmin=3.41, cmax=3.414, cap=100, cyc=12, chg=True, dsg=True, ein=.2, eout=.1)
HM = dev("h1", "แบตบ้าน 16S", 7, "ห้องทำงาน", state="discharging", bms="JK", fw="2.11.3", soc=41, v=52.4, i=-18.4, p=-964, t1=33, t2=34, mos=39, cmin=3.268, cmax=3.279, cap=314, cyc=88, chg=True, dsg=True, ein=6.1, eout=5.2)
EV = dev("e1", "มอเตอร์ไซค์ไฟฟ้า", 3, "รถ", dict(type="ev", whkm=32, rangeAlarm=10), state="discharging", bms="ANT", fw="2.11.3", soc=63, v=73.6, i=-21, p=-1545, t1=34, t2=35, mos=41, cmin=3.67, cmax=3.69, cap=45, cyc=60, chg=True, dsg=True, ein=1.2, eout=1.6)
OFF = dev("x1", "แบตสำรองสวน", 90000, state="idle", bms="JBD", fw="2.10.0", soc=55, v=26.4, i=0, p=0, t1=28, t2=28, mos=30, cmin=3.3, cmax=3.31, cap=100, cyc=7, chg=True, dsg=True, ein=0, eout=0)
CFG = dict(fam=1, lw="ok", board="s3", mac="C8:47:80:12:34:56", proto="JK", auto=True, ap=False, tx=True, scanning=False, led=dict(on=True, mode=1, color=3, level=2))
BLE = [dict(name="JK_B2A24S20P", mac="C8:47:80:12:34:56", rssi=-52, type=1, candidate=True), dict(name="JK_PB2A16S", mac="C8:47:80:12:34:77", rssi=-61, type=1, candidate=True), dict(name="", mac="11:47:80:12:34:77", rssi=-80, type=0, candidate=False)]
CM = [dict(id=9, c="bms_param", s="done", r=""), dict(id=8, c="bms_switch", s="sent", r=""), dict(id=7, c="bms_read", s="expired", r="")]
def hist(kind):
    n = 96; o = dict(b=900, soc=[], v=[], i=[], p=[], tp=[], dm=[])
    for k in range(n):
        h = k / 4; sun = max(0, math.sin((h - 6) / 12 * math.pi)) ** 1.3; p = 2900 * sun - 900 - 250 * math.sin(k / 5) + random.uniform(-90, 90)
        o["p"].append(round(p)); o["i"].append(round(p / 53, 1)); o["v"].append(round(52.4 + 1.4 * sun + p / 9000, 2))
        o["soc"].append(None if 30 < k < 33 else round(48 + 40 * min(1, max(0, (h - 7) / 9)) - (h - 16) * 2.2 * (h > 16) - h * .6 * (h < 7), 1)); o["tp"].append(round(29 + 6 * sun, 1)); o["dm"].append(round(6 + 10 * sun + random.uniform(0, 3)))
    return o
def write(name, devs, focus, f=None, cmds=(), **kw):
    d = next(x for x in devs if x["id"] == focus)
    x = dict(d["d"]); x.update(f or {})
    json.dump(dict(status="ok", name="จอห้องนั่งเล่น", devs=devs, focus=focus, f=x, cmds=list(cmds), ein=25.7, eout=16.5, hist=hist(name), **kw), open(f"{OUT}/{name}.json", "w"), ensure_ascii=False)
ALL = [SYS, U1, U2, B4, HM, UPS, EV, OFF]
mem = [dict(ppv=2600, pload=1200, soc=78), dict(ppv=2520, pload=1180, soc=78)]
write("sys", ALL, "i0", dict(members=mem))
def nite(o): return {**o, "d": {**o["d"], "ppv": 0, "p": -1210 if o["d"].get("par") else -600, "i": -23, "pload": 1150 if o["d"].get("par") else 570, "soc": 46, "pgrid": 0}}
write("sysnight", [nite(SYS), nite(U1), nite(U2), {**B4, "d": {**B4["d"], "soc": 46, "i": -23, "p": -1210, "state": "discharging"}}, HM, UPS, EV, OFF], "i0", dict(members=[dict(ppv=0, pload=570), dict(ppv=0, pload=580)]))
one = dev("i9", "LuxPower LXP 12K", 4, inv=dict(m="LXP"), ppv=3350, pload=4120, pgrid=1240, soc=9, v=51.0, i=9, p=470, fw="2.11.3")
write("one", [one, HM], "i9")
pk = [dict(a=a, age=4, soc=s, v=53.1, i=12.9 + a / 5, t1=30 + a % 3, mos=35, chg=True, dsg=True, cells=cells(16, 3.32, .004), jk=JK) for a, s in ((1, 74), (2, 79), (3, 80), (15, 78))]
write("bank", ALL, "b4", dict(cells=cells(16, 3.32, .004), packs=pk, busm=1, jk=JK, cfg={**CFG, "bt": {"1": dict(name="JK_PB2A16S"), "2": dict(name="JK_PB2A16S-2"), "15": dict(name="JK_PB4")}, "btm": "done:3/4:6"}), CM)
pk6 = [{**pk[0], "a": a, "soc": s} for a, s in ((1, 78), (2, 80), (3, 54), (4, 19), (5, 2), (15, 65))]
write("bank6", ALL, "b4", dict(cells=cells(16, 3.32, .004), packs=pk6, busm=1, jk=JK, bank=6, cfg={**CFG, "bt": {"15": dict(name="JK_PB4")}, "btm": "done:1/6:9"}), CM)
write("home", ALL, "h1", dict(cells=cells(16, 3.273, .005), jk=JK, cfg=CFG, devs=BLE), CM)
c20 = cells(20, 3.68, .01); write("ev", ALL, "e1", dict(cells=c20, cfg=CFG)); write("evchg", [{**EV, "d": {**EV["d"], "i": 12, "p": 890, "state": "charging"}}], "e1", dict(cells=c20))
write("ups", ALL, "u1", dict(cells=cells(16, 3.412, .002), jk=JK, cfg=CFG)); write("off", ALL, "x1", dict(cells=cells(8, 3.3, .003), cfg=CFG))
write("few", [SYS, U1, U2, B4], "i0", dict(members=mem)); json.dump(dict(status="ok", name="จอใหม่", devs=[], focus="", ein=0, eout=0), open(f"{OUT}/none.json", "w"))
P = [("home", "sys", 1, "frames=60"), ("home_night", "sysnight", 1, "frames=60"), ("home_one", "one", 1, "frames=40"), ("all", "sys", 0, ""), ("all_few", "few", 0, ""), ("bank", "bank", 1, "frames=20"), ("battery", "home", 1, "frames=20"),
     ("ups", "ups", 1, "frames=20"), ("ev", "ev", 1, "frames=20"), ("ev_charge", "evchg", 1, "frames=20"), ("offline", "off", 1, ""), ("big", "home", 1, "big=1"), ("cells", "home", 2, ""), ("cells_bank", "bank", 2, ""), ("cells_bank6", "bank6", 2, ""), ("ctl_bank6", "bank6", 4, ""), ("cells20", "ev", 2, ""), ("cells_inv", "sys", 2, ""),
     ("graph", "home", 3, ""), ("graph_p", "bank", 3, "metric=3"), ("ctl", "home", 4, ""), ("ctl_bank", "bank", 4, ""), ("confirm", "home", 4, "ask=100130"), ("param", "home", 4, "sub=1 pend=0"), ("param2", "home", 4, "sub=1 pp=1"), ("led", "home", 4, "sub=2"), ("board", "home", 4, "sub=3"), ("board_bank", "bank", 4, "sub=3"), ("ctl_inv", "sys", 4, ""),
     ("setup", "sys", 5, ""), ("alarm", "home", 1, "alarm=50"), ("alarm_all", "home", 0, "alarm=50"), ("wifi", "sys", 5, "ov=1"), ("kb", "sys", 5, "ov=2"), ("pairinfo", "sys", 5, "ov=3"), ("pair", "-", 0, ""), ("empty", "none", 0, ""), ("boot", "-", 0, "splash=1"), ("update", "-", 0, "ota=57")]
only = sys.argv[2].split(",") if len(sys.argv) > 2 else None
names = []
with open(f"{OUT}/script.txt", "w") as f:
    for th in ("night", "day"):
        for lg in ("th", "en"):
            for n, j, p, x in P:
                if only and n not in only: continue
                nm = f"{n}_{th}_{lg}"; names.append(nm); f.write(f"{nm} {j if j == '-' else f'{OUT}/{j}.json'} - {p} {th} {lg} {x}\n")
r = subprocess.run([f"{H}/run.sh", f"{OUT}/script.txt", OUT])
if r.returncode: sys.exit("simulator failed")
for th in ("night", "day"):
    for lg in ("th", "en"):
        L = [n for n in names if n.endswith(f"_{th}_{lg}")]
        for k in range(0, len(L), 12):
            S = Image.new("RGB", (3 * 490 + 10, 4 * 330 + 10), (90, 90, 90))
            for i, n in enumerate(L[k:k + 12]):
                im = Image.open(f"{OUT}/{n}.ppm"); im.save(f"{OUT}/{n}.png"); S.paste(im, (10 + i % 3 * 490, 10 + i // 3 * 330))
            S.save(f"{OUT}/sheet_{th}_{lg}_{k // 12}.png")
if not only: # one picture per page (Thai, night) + sheets for the repo
    D = os.path.join(H, "../../assets/screens" + ("_es3c40" if os.environ.get("ES") else ""))
    for n in names:
        if n.endswith("_night_th"): Image.open(f"{OUT}/{n}.ppm").save(f"{D}/cloudscreen_{n[:-9]}.png")
    for th, tag in (("night", ""), ("day", "_DAY")):
        for lg, t2 in (("th", ""), ("en", "_EN")):
            L = [f"{p[0]}_{th}_{lg}" for p in P]; S = Image.new("RGB", (4 * 490 + 10, -(-len(L) // 4) * 330 + 10), (90, 90, 90))
            for i, n in enumerate(L): S.paste(Image.open(f"{OUT}/{n}.ppm"), (10 + i % 4 * 490, 10 + i // 4 * 330))
            S.save(f"{D}/ALL_SCREENS_CLOUDSCREEN{tag}{t2}.png")
print(len(names), "pages")
