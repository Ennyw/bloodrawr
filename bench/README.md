# Race it yourself

Don't take our word for it. These race BloodRawr against RAR and 7-Zip on a folder of yours, and say how long each took and how big it came out.

**Windows:** put `BloodRawr.exe` beside `bench.ps1`, then

```sh
powershell -ExecutionPolicy Bypass -File bench.ps1 "C:\Games\Some Game"
```

Add `-Quick` to leave out 7-Zip's normal setting, which takes far longer than the rest, or `-To D:\` if your C drive is full.

**Linux:** `python3 bench.py ./BloodRawr ~/some/folder`

They only read your files, use whichever rivals you have, and delete the archives they make.

## Reading the results

- RAR appears twice, because `.rawr` always carries 5% for repairs and RAR only does if you ask.
- BloodRawr and RAR are on their normal settings. 7-Zip is there on its fast one and its normal one.
- Programs, documents and code show the biggest difference. Films, photos and most game files are squeezed already, so nobody can do much with them.
- Close everything else first, and run it twice.

If BloodRawr loses badly on something, [tell me what it was](https://github.com/Ennyw/bloodrawr/issues/new).
