#!/usr/bin/env python3
"""Races BloodRawr against RAR and 7-Zip on a folder of yours, on Linux.

    python3 bench.py ./BloodRawr ~/some/folder

It uses whichever of `rar` and `7z` you have. Each makes one archive in a temporary folder, which is deleted after. Your own files are only read.
"""
import os, shutil, subprocess, sys, tempfile, time

if len(sys.argv) != 3:
    sys.exit(__doc__)
exe, folder = (os.path.abspath(p) for p in sys.argv[1:])
size = count = 0
for at, _, names in os.walk(folder):
    for name in names:
        path = os.path.join(at, name)
        if os.path.isfile(path) and not os.path.islink(path):
            # Reading it all once first, so whoever goes first isn't the only one waiting for the disk.
            with open(path, "rb") as f:
                while f.read(1 << 22):
                    pass
            size, count = size + os.path.getsize(path), count + 1
if not size:
    sys.exit("There's nothing in there.")
print(f"{count} files, {size / 1e6:.0f} MB, on {os.cpu_count()} threads\n")
print(f"{'':28}{'Seconds':>9}{'MB':>10}{'Of it':>9}")
with tempfile.TemporaryDirectory(prefix="rawr-bench-") as tmp:
    def race(name, file, command, told=None):
        if not shutil.which(command[0]):
            return print(f"{name:28}not here")
        file = os.path.join(tmp, file)
        start = time.time()
        code = subprocess.run([c.replace("OUT", file) for c in command], input=told and told.replace("OUT", file).encode(), stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode
        took = time.time() - start
        # RAR and 7-Zip carry on past a file they can't read, such as a link that goes nowhere, and say 1 or 6 at the end.
        if not os.path.exists(file) or code not in ((0,) if told else (0, 1, 6)):
            return print(f"{name:28}didn't finish, and said {code}")
        n = os.path.getsize(file)
        os.unlink(file)
        print(f"{name:28}{took:9.1f}{n / 1e6:10.1f}{100 * n / size:8.1f}%", flush=True)
    race(".rawr, with 5% for repairs", "a.rawr", [exe, "--engine"], f"make\0\0OUT\0\0{folder}\0")
    race("RAR, with 5% for repairs", "a.rar", ["rar", "a", "-idq", "-r", "-ep1", "-rr5p", "OUT", folder])
    race("RAR, without", "b.rar", ["rar", "a", "-idq", "-r", "-ep1", "OUT", folder])
    race("7z, fast", "a.7z", ["7z", "a", "-bso0", "-bsp0", "-mx3", "OUT", folder])
    race("7z, normal", "b.7z", ["7z", "a", "-bso0", "-bsp0", "-mx5", "OUT", folder])
