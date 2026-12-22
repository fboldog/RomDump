# ROMs for the emulator test

Copyrighted, so git ignores them. Put your own here:

| File | Contents |
|---|---|
| `mtec.bin` | M-Tec MasterCard, the 16 KB the card shows |
| `gvp1.bin` | GVP Series I, even and odd chips joined, 16 KB |
| `kommos.bin` | Kommos A500/A2000 SCSI 1.8, even and odd chips joined, 32 KB |

To join two chip reads, even bytes first:

```sh
python3 -c '
e = open("even.bin","rb").read(); o = open("odd.bin","rb").read()
d = bytearray(len(e)*2); d[0::2] = e; d[1::2] = o
open("joined.bin","wb").write(d)'
```
