# Bezels

Artwork that frames the picture: a monitor on a desk, one image for each
machine. Nothing draws them yet.

| File | Machine |
| --- | --- |
| `bbc_b.png` | BBC Model B and B+ |
| `bbc_master.png` | BBC Master 128 |
| `bbc_master_compact.png` | BBC Master Compact |
| `acorn_electron.png` | Acorn Electron |
| `acorn_atom.png` | Acorn Atom |
| `acorn_archimedes.png` | Acorn Archimedes |

Each is 1280x720, RGBA, made for a 720p screen with the 4:3 picture. The
picture shows through a fully transparent window of 640x512 pixels at
(320, 104); every other pixel is opaque, so a bezel is copied, never blended.

The emulator's own areas at that size, for artwork that leaves room for them:

| Area | Size | Left, top |
| --- | --- | --- |
| Picture | 640x512 | 320, 104 |
| Log | 320x697 (320x720 with the status bar off) | 0, 0 |
| Status bar | 1280x23 | 0, 697 |
| Speed and frame rate counter | 152x46 | 1128, 0 |
