"""Has BloodRawr heal .rawr files off a pretend dying disk, where some parts can't be read at all. Linux only.
python3 .github/dying.py ./BloodRawr ./dying.so, which is dying.c built with -shared -fPIC."""
import os, random, subprocess, sys, tempfile

exe, lib = (os.path.abspath(p) for p in sys.argv[1:])
tmp, r = tempfile.mkdtemp(), random.Random(5)

def ask(*parts, bad=()):
    env = {**os.environ, **({"LD_PRELOAD": lib, "BADS": ",".join(map(str, bad))} if bad else {})}
    return subprocess.run([exe, "--engine"], input=b"".join(p.encode() + b"\0" for p in parts), capture_output=True, env=env).stdout

os.mkdir(tmp + "/Trip")
open(tmp + "/Trip/a", "wb").write(r.randbytes(5000000))
assert ask("make", "", tmp + "/bad.rawr", "", tmp + "/Trip").endswith(b"Z")
good = open(tmp + "/bad.rawr", "rb").read()
n = len(good) // 4096
for k in range(40):
    m = r.choice([1, 3, int(n * 0.03)])
    at = r.randrange(n - m)
    bad = [0] if k == 0 else range(at, at + m) if k % 2 or m > 3 else r.sample(range(n), m)
    out = f"{tmp}/out{k}"
    assert ask("look", tmp + "/bad.rawr", "", "", bad=bad)[5:] in (b"damaged", b""), k
    assert ask("mend", tmp + "/bad.rawr", out, "", bad=bad) == b"Z" and open(out, "rb").read() == good, k
print("Healed 40 off a dying disk")
