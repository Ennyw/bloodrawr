# The .rawr format

Version 1. Anyone can read, write or mend `.rawr` files. You don't need permission, and this page is meant to be all you need.
If something here is unclear or wrong, [say so](https://github.com/Ennyw/bloodrawr/issues/new).

A `.rawr` is a [7z](https://7-zip.org/recover.html) file with a gap in it. The gap holds what's needed to mend the rest.

```
┌──────────────────────────┬───────────────────────┬────────┐
│ front                    │ gap                   │ back   │
│ 7z signature and streams │ checks and spares     │ 7z end │
└──────────────────────────┴───────────────────────┴────────┘
```

A 7z starts with 32 bytes that say where its end header is, so a 7z reader goes from the front straight to the back and never looks in
between. **If you already read 7z, you already read `.rawr`.** Everything below is for mending one, or making one.

All numbers are little-endian. `up(a, b)` is `a / b` rounded up. CRC is CRC-32, as in ZIP and 7z.

## The 7z part

Any valid 7z will do. BloodRawr only reads the kind it writes, and hands any other to a general 7z reader:

- Files are grouped into streams of up to 64 MB, so that losing one only loses the files in it. A bigger file gets a stream to itself.
- Each stream is LZMA2, with `lc=3 lp=0 pb=2` and a 16 MB dictionary. A new dictionary starts every 16 MB, so the blocks can be made and read on
  several cores at once.
- x86 programs go through 7z's BCJ x86 filter first.
- With a password, each stream is locked with 7z's AES-256 (2^19 rounds of SHA-256, a 16-byte salt, a 16-byte IV), and so is the list of files.
- The list of files is always an LZMA2 encoded header. Its packed bytes are the last thing in the front, and the back holds only the
  small header that points to it.

## Slices, hands and spares

Put the front and the back through this, each on its own, leaving out the gap:

1. Cut it into **slices** of `slice` bytes. The last one may be short. It counts as if it were filled up with noughts.
2. Number the slices from 0, the front's first and then the back's. There are `count = up(front, slice) + up(back, slice)`.
3. Deal them into **hands**. There are `hands = max(1, up(count, 128))`. Slice `i` goes in hand `i % hands`, at place `i / hands`.
4. Each hand gets `spares` **spare** slices, from 2 to 8. Any spare can stand in for any lost slice of its hand.

Dealing them out like that means one long scratch takes a little from every hand, rather than a lot from one.

A writer picks `slice` and `spares`. Readers take them from the file. BloodRawr starts at 64 bytes and doubles it while it's under 1024 and there'd be more
than 64 slices, then while it's under 1 MB and there'd be more than 16,384. It has enough spares for 5% of a hand, or for 10% and at least 4 when the front and back come to under 4 MB.

## Working out a spare

This is a Reed-Solomon code over GF(256), with the polynomial `x^8 + x^4 + x^3 + x^2 + 1` (`0x11d`) and 2 as the generator. Adding is xor.

Byte `b` of spare `row` in a hand is the sum, over every place `p` in that hand, of

```
weight(row, p) × byte b of the slice at place p
weight(row, p) = 1 ÷ ((200 + row) xor p)
```

To mend a hand that has lost `n` slices, take any `n` good spares, subtract every slice that's still there, and solve the `n` equations that are
left. They always have exactly one answer.

## The gap

The gap is a row of records, each a 64-byte head and then a body of `slice` bytes. After the last one comes a tail, which is a head with no body.

There are two kinds of record. A **list** holds the CRC of every slice, in order, 4 bytes each, and noughts after the last. It takes
`lists = up(count, slice / 4)` records to hold them all. A **spare** holds one spare slice. They come in this order:

| What | How many |
| --- | --- |
| The lists | `lists` |
| The first half of the spares | `hands × ((spares + 1) / 2)`, rounding down |
| The lists again | `lists` |
| The rest of the spares | what's left of `hands × spares` |
| The lists once more | `lists` |
| The tail | 64 bytes |

Counting spares from 0 through both halves, spare `n` is row `n / hands` for hand `n % hands`.

So `gap = (3 × lists + hands × spares) × (64 + slice) + 64`.

### A head

| At | Size | What |
| --- | --- | --- |
| 0 | 8 | `RAWRheal`, or `RAWRtail` for the tail |
| 8 | 1 | Version: 1 |
| 9 | 1 | `spares` |
| 10 | 1 | `slice`, as a power of 2: from 6 (64 bytes) to 20 (1 MB) |
| 11 | 1 | 0 for a list, 1 for a spare. 0 in the tail |
| 12 | 4 | Which record this is, from 0. 0 in the tail |
| 16 | 8 | `front`, the size of the front in bytes |
| 24 | 8 | `back`, the size of the back |
| 32 | 8 | `gap`, the size of the gap |
| 40 | 4 | CRC of the body. 0 in the tail |
| 44 | 16 | Noughts |
| 60 | 4 | CRC of the 60 bytes above |

Every head says how the whole file is laid out, so any one that survives is enough to start from.

## Mending one

1. Find a good head. If the first 32 bytes of the file still make sense, the tail is the 64 bytes before the 7z end header. If not, search the
   file for `RAWRheal` or `RAWRtail` with a CRC that fits.
2. Go through the records. Keep the ones whose head and body both have the right CRC.
3. Check every slice against the lists. Any copy will do.
4. For each hand, if it has lost no more slices than it has good spares, mend it. Otherwise it can't be done, and it's only honest to say so.
5. Work out the gap again, and check what you've mended against the lists.

Write the mended file somewhere new. Leave the damaged one alone.

**Don't trust the numbers in a head.** The CRC shows it arrived as it was sent, not that whoever made it meant well. Check that `gap` is what it should be, and
that `front + gap + back` is somewhere near the size of the file, before making room for anything.

## Trying it out

[`mend.py`](mend.py) is a second, separate version of all this in about 140 lines of plain Python. It's slow and easy to read, and
BloodRawr's own tests make sure that the two agree.

Names: the ending is `.rawr`. There's no registered MIME type, so use `application/x-rawr`.
