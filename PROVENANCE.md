# Provenance

This tree descends from Microsoft's **Virtual Worlds 1.5 source release** (February 2000), published on vworlds.org under the Microsoft Research Source License. The original archive is not part of this repository. This page tells you where to find it and how to check this tree against it.

## The original release

| File | Where | SHA-256 |
| --- | --- | --- |
| `source.exe` (self-extracting CAB, 2,972,336 bytes) | `http://www.vworlds.org/files/source.exe`, Wayback Machine capture of 17 April 2001: `https://web.archive.org/web/20010417124954id_/http://www.vworlds.org:80/files/source.exe` | `5c8f617b93056643fa2b9148520f23c13fa4c371a05ffcb675b170b63f8dd521` |
| `srczip.exe` (inside `source.exe`; a self-extracting zip of the source tree) | — | `081238d23da751b6f7794337191cb4377fc28557d091681c7290d4d5bb7bf065` |

`source.exe` also contains `msrsl.txt`, the license this repository keeps as `license.txt`.

## How this tree compares

Measured with [`tools/provenance/compare_original.py`](tools/provenance/compare_original.py) at upstream commit `ca2f4f0`:

- 1,015 files in the original. 138 are byte-identical here, and 789 more differ only in line endings (CRLF to LF).
- 1 file differs only in whitespace.
- **82 files carry real edits**: 1,137 lines added and 916 removed in total, almost all of it the Visual C++ 6 to Visual Studio 2022 port.
- 5 files are not included, all prebuilt binaries: `vwcommon/htmlhelp.lib`, `vwsystem/uuid.lib`, `tools/3dstod3d/3dsftk/lib/ftkvc40.lib`, `tools/3dstod3d/3dsftk/lib/ftkvc40d.lib` and `tools/inetfile/cachetst.exe`.
- 4,948 files are new: content, documentation, the web client, the extracted help, build scripts and the legacy D3DRM runtime.

So a review of the port only has to read 82 files. To list them, with the size of each change:

```
python3 tools/provenance/compare_original.py path/to/srczip.exe --tree . --details
```

The script uses only the Python standard library. Python's `zipfile` opens `srczip.exe` directly; `source.exe` itself is a CAB, so extract it first with 7-Zip or `cabextract`.

## Reference binaries

Microsoft's own 1.5 builds can show how the original behaved, for comparison with this one. None are in this repository.

| Source | Contents |
| --- | --- |
| vworlds.org's download folder on the Wayback Machine (`/files/`, 2000–2001) | `platform.exe`, `deps.exe`, `samples.exe`, `ack.exe`, `desktop.exe`, `flatland.exe`, `viewpt.exe`, plus `HelloWorld.exe`, `musics.exe`, `windup.exe` and `3dviewpatch.zip` |
| ComputerPress 08/2000 cover disc, folder `Soft/MSVW` (archive.org item `cp-025-2000.08`), found by Lilivane | the same seven installers and the compiled help `vworlds.chm` |

Six of the seven installers on the disc are byte-identical to vworlds.org's. `desktop.exe` has the same size (8,507,544 bytes) but a different SHA-256: `0a336a17b4b6475ad85c017f9b5220f93966239e657543c4c491513bd03ddb90` on the disc, `6ead582ee09b84dc44d70e1074be5fd719b07eaced8b31aa8298481a1d9c59c7` from vworlds.org. Why is not yet known.
