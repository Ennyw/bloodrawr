"""Damages .rawr files and has BloodRawr and rawr/mend.py both mend them. They go by the same page, so they must agree."""
import os, random, subprocess, sys, tempfile
sys.path.insert(0, "rawr")
import mend

def ask(*parts):
    return subprocess.run([sys.argv[1], "--engine"], input=b"".join(p.encode() + b"\0" for p in parts), capture_output=True).stdout

tmp, r, mended, refused = tempfile.mkdtemp(), random.Random(3), 0, 0
for size in (1, 500, 30000, 700000, 3000000):
    folder, good = f"{tmp}/{size}", f"{tmp}/{size}.rawr"
    os.mkdir(folder)
    open(folder + "/a", "wb").write(r.randbytes(size))
    assert ask("make", "", good, "", folder).endswith(b"Z")
    whole = open(good, "rb").read()
    w = mend.find_layout(whole)
    for k in range(6):
        bad = bytearray(whole)
        for _ in range(r.randint(1, 4)):
            n = max(1, int(len(bad) * r.uniform(0, 0.02)))
            at = r.randrange(len(bad) - n + 1)
            bad[at:at + n] = r.randbytes(n)
        if k == 2:
            bad = bad[:int(len(bad) * 0.985)]
        open(tmp + "/bad", "wb").write(bad)
        out = f"{tmp}/out{size}-{k}"
        blood = ask("mend", tmp + "/bad", out, "") == b"Z" and open(out, "rb").read() == whole
        try:
            got, _ = mend.mend(bytes(bad))
            python = got[:w.front] == whole[:w.front] and got[w.front + w.gap:] == whole[w.front + w.gap:]
        except SystemExit:
            python = False
        assert blood == python, (size, k, blood, python)
        mended, refused = mended + blood, refused + (not blood)
print(f"They agree: {mended} mended, {refused} too far gone")
assert mended > 15
