#!/usr/bin/env python3
"""ApexOS and Apex Office product keys: XXXXX-XXXXX-XXXXX-XXXXX-XXXXX.

Letters and digits from the 24 that can't be mistaken for each other
(BCDFGHJKMPQRTVWXY2346789, the set Windows uses). The first 20 are free; the last 5 are a
check: FNV-1a (32-bit) of "ApexOS-20:<edition>:<architecture>:" + the first 20, mod 24^5,
written in base 24. So each key belongs to one edition and one architecture, and each
edition's disc takes only its own. apexwin/prodkey.c checks keys the same way.

Apex Office (Milestone 21) keys work the same way with the salt
"ApexOffice-21:<edition>:<architecture>:" (office/setup/setup.c checks them); its editions
are Personal, Professional, Web and Complete.

usage: mkkeys.py                         the keys in docs/ProductKeys.txt (the same every time)
       mkkeys.py EDITION ARCH [count]    more keys, e.g. mkkeys.py Ultimate x86-64 3
                                         (Office: mkkeys.py "Office Professional" x86 2)
       mkkeys.py check KEY...            which edition and architecture a key is for
       mkkeys.py product NAME [count]    keys for a one-key product: salt "NAME:" (ApexOS 2003: "ApexOS 2003")
"""
import random, sys

ALPHA = "BCDFGHJKMPQRTVWXY2346789"
EDITIONS = ["Home", "Professional", "Workstation", "Server", "Media Center", "Ultimate", "Starter",
            "Enterprise", "Business", "Embedded", "Student", "Educator"]
ARCHES = ["x86", "x86-64"]
# ten keys per architecture
SPLIT = [("Home", 2), ("Professional", 2), ("Workstation", 1), ("Server", 2), ("Media Center", 1), ("Ultimate", 2)]
OFFICE_EDITIONS = ["Personal", "Professional", "Web", "Complete"]

def check(payload, salt):
    h = 0x811C9DC5
    for c in (salt + payload).encode():
        h ^= c
        h = (h * 0x01000193) & 0xFFFFFFFF
    h %= 24 ** 5
    out = ""
    for _ in range(5):
        out = ALPHA[h % 24] + out
        h //= 24
    return out

def salt(ed, arch):
    if ed.startswith("Office "): return "ApexOffice-21:%s:%s:" % (ed[7:], arch)
    return "ApexOS-20:%s:%s:" % (ed, arch)
def fmt(k): return "-".join(k[i:i + 5] for i in range(0, 25, 5))

def make(ed, arch, rng):
    p = "".join(rng.choice(ALPHA) for _ in range(20))
    return fmt(p + check(p, salt(ed, arch)))

def identify(key):
    k = key.replace("-", "").replace(" ", "").upper()
    if len(k) != 25: return None
    for e in EDITIONS + ["Office " + o for o in OFFICE_EDITIONS]:
        for a in ARCHES:
            if check(k[:20], salt(e, a)) == k[20:]: return e, a
    return None

def iso(ed, arch): return "ApexOS-%s-%s.iso" % (ed.replace(" ", ""), arch)

def main():
    a = sys.argv[1:]
    if a and a[0] == "check":
        for k in a[1:]:
            r = identify(k)
            print(k, "->", ("Apex %s (%s)" if r[0].startswith("Office ") else "ApexOS %s (%s)") % r if r else "not a key")
        return
    if a and a[0] == "product":                 # one-product keys: mkkeys.py product "ApexOS 2003" [count]
        rng = random.Random()
        for _ in range(int(a[2]) if len(a) > 2 else 1):
            p = "".join(rng.choice(ALPHA) for _ in range(20))
            k = p + check(p, a[1] + ":")
            print("-".join(k[i:i + 5] for i in range(0, 25, 5)))
        return
    if len(a) >= 2:
        rng = random.Random()
        for _ in range(int(a[2]) if len(a) > 2 else 1): print(make(a[0], a[1], rng))
        return
    rng = random.Random(2020)
    print("ApexOS product keys (Milestone 21)")
    print("==================================")
    print()
    print("Every edition has its own disc, and every key belongs to one edition and one")
    print("architecture: a disc takes only its own keys. Any other key - another edition's,")
    print("the other architecture's, or a key from Milestone 19 or before - is turned down")
    print("as incorrect. tools/mkkeys.py makes more (\"mkkeys.py Ultimate x86-64 3\").")
    print()
    print("  Home          everything for home and play: Apex Thundershock, Paint, Photos, Media")
    print("                Player, the games, Notepad, Command Prompt, Apex Security.")
    print("  Professional  Home, plus Administrative Tools (Disk Management, Event Viewer,")
    print("                Network Utilities, System).")
    print("  Workstation   Professional, plus SysAdmin Console and Apex Server Connect.")
    print("  Server        bare: Server Manager and its roles (File Server, Web Server,")
    print("                Remote Administration), Administrative Tools, the SysAdmin tools.")
    print("  Media Center  Professional, plus Apex Media Center (like Windows XP Media")
    print("                Center Edition).")
    print("  Ultimate      Home and Professional, plus Apex Media Center, with Apex Office")
    print("                and Apex Games built in.")
    n = 1
    for arch in ARCHES:
        print()
        print("%s keys" % arch)
        for ed, count in SPLIT:
            for _ in range(count):
                k = make(ed, arch, rng)
                print("  %-3s %s   ApexOS %-13s %s" % (str(n), k, ed, iso(ed, arch)))
                n += 1
    office()

def office():
    # their own generator, so the ApexOS keys above stay the same as before
    rng = random.Random(2021)
    print()
    print()
    print("Apex Office product keys (Milestone 21)")
    print("=======================================")
    print()
    print("Apex Office 2.0 comes in four editions, each on its own disc. Like ApexOS, a key")
    print("belongs to one edition and one architecture: Setup-x86.exe takes the x86 keys and")
    print("Setup-x86-64.exe the x86-64 keys of its disc's edition. ApexOS Ultimate has Apex")
    print("Office Complete built in and needs no Office key.")
    print()
    print("  Personal      Apex Write, Sheets, Show, Mail and Pages.")
    print("  Professional  Write, Sheets, Show, Mail, Forms (Designer and Filler), Publish,")
    print("                Base and Notebook.")
    print("  Web           Apex Mail, Pages and Publish.")
    print("  Complete      everything: Write, Sheets, Show, Mail, Pages, Forms, Publish,")
    print("                Notebook and Base, plus Apex Workspace.")
    n = 1
    for arch in ARCHES:
        print()
        print("%s keys" % arch)
        for ed in OFFICE_EDITIONS:
            for _ in range(2):
                k = make("Office " + ed, arch, rng)
                print("  O%-2s %s   Apex Office %-13s ApexOffice-%s.iso (Setup-%s.exe)" % (str(n), k, ed, ed, arch))
                n += 1

main()
