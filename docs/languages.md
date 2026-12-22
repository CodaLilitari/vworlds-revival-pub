# Languages and emoji

People, rooms, things, worlds and their files can have names in any alphabet, and any alphabet and emoji can be said,
whispered and written in descriptions. That holds for all clients, for the agents and between them.

![The MUD client with Cyrillic, Japanese and Hebrew text, and its emoji picker](images/vworlds-wv2-languages.png)

The protocol and the world files are the same as before: they always held UTF-16 text. Letters were lost on the way
through 8-bit strings in the programs, which turned everything that isn't in Windows' own code page into question
marks. An older version in the same world still does that to what it shows and to what it sends.

## Emoji in the modern client

The 😀 button opens the picker. It finds emoji by their English, Russian and Ukrainian names, remembers the ones used
last, and has skin tones. Only emoji that this computer can draw are offered. Flags of countries aren't, because
Windows draws them as two letters.

The other clients have no picker, but take emoji that are typed or pasted, for example from Windows' own panel
(<kbd>Win</kbd>+<kbd>.</kbd>).

## What doesn't work

- **Names of worlds in the classic client (`webclient.exe`).** It can only open worlds whose names have the letters of
  Windows' own code page. Its pages show and take everything else, names of avatars included, but the controls in them
  that draw their own text, such as the Object Explorer, show question marks for other letters.
- **Making a world with such a name from Python or cscript.** Make it under a plain name, then rename its file.
- **Windows before 10 version 1903.** It ignores the setting that the programs need for names of worlds and files in
  other alphabets (see `compat/utf8.manifest` below). Not tried.
- **Typing while the 3D view has the focus** doesn't go to the modern client's chat line. Click into the line first.

## For developers

V-Worlds is compiled for 8-bit text (`CString` is `CStringA`), and that hasn't changed. These rules keep every letter:

- **What people read or write stays wide:** `BSTR`, `CComBSTR`, `CStringW`. Don't take it through a `CString` on the
  way, and assign `bstr.m_str`, not `bstr`, to a `CStringW`.
- **Compare with `vwcommon/vwtext.h`:** `SameName` for names (upper and lower case are the same, in every alphabet),
  `SameText` for exact text, `SameValue` for `VARIANT`s, `SameObject` for COM objects. Don't use `==` on `CComVariant`s:
  today's ATL asks `VarCmp`, which fails for objects. Because of that, no list ever found a thing in it, nobody could
  leave a room, and whispers went nowhere.
- **`compat/utf8.manifest`** makes UTF-8 the code page of `serverV2.exe`, `renderhost.exe` and `webclient-wv2.exe`, so
  names of files, the registry and the rest of the 8-bit strings survive there. `webclient.exe` doesn't have it, because
  the classic client stays as it was, and neither does `sengine.exe`, whose editor would show such text wrongly (see the
  next point).
- **Draw and edit with the wide functions.** GDI's 8-bit ones (`TextOutA`, `DrawTextA`) don't follow the manifest, and
  neither do 8-bit edit controls. MFC makes 8-bit edit controls here, and its message loop turns typed letters into
  question marks. `vwcommon/mfcwide.h` has an edit control (`CTextBox`) and a message loop (`PumpWideMessage`) for
  every letter; `vwocx/objexplr/lpedit.cpp` does the same for the Object Explorer. Lists, trees and status bars are
  fine as they are.
- **Script files** can be UTF-8, UTF-16 with a byte order mark, or text in Windows' own code page
  (`DecodeScript` in `vwcommon/scripts.cpp`).
- **Avatars** are files and registry keys with people's names, so they are opened with the wide functions
  (`vwcommon/reghelp.cpp`, `vwobject/marshbuf.cpp`). A name can't have the characters that a file's name can't.
- **The directory of worlds** (port 7002) is UTF-8.
- **The folder it is installed in** can have any name. The DLLs register themselves through Windows' own code page, so if
  the name has letters from outside it, `install.bat` and the setup program register the folder's short name
  (`C:\(X86)&~1`).
- **The picker's names** are in `content/Client-WV2/shared/emoji-data.js`. `scripts/py/build_emoji_data.py` makes that
  file from [Emojibase](https://emojibase.dev) (MIT), whose names come from Unicode's CLDR (Unicode License v3). Both
  licenses are in `emoji-license.txt` next to it, and in each download's `THIRD-PARTY-NOTICES.txt`.

## How it is tested

[`tools/live/test_live.py`](../tools/live/test_live.py) runs on an installed release. An agent builds a small world
with Russian and Japanese names, the server opens it, and two people in the modern clients and two agents come in. They
talk in several alphabets and in emoji, whisper, carry things, go through a portal and log off, and the test checks that
everything arrives as it was sent. One of them goes on to a copy of the world named `Чайная 🫖`, and a crowd of agents
comes and goes in front of the other. Then the test types into `renderhost`, the Object Explorer and the classic client
with a real keyboard's events. In the last one, it makes the avatar `Марія🖤`, logs off, and comes back with it. At last,
300 newcomers greet the server and each has to get an answer, and an agent comes and goes alone, so that the server
closes and opens the world 40 times. Every program has to end properly when its window is closed.

The CI does this for each of the three downloads on every push, on GitHub's Windows Server 2022 or 2025 (the base of
Windows 11), and keeps the pictures (`live-x64-sdl3-windows-2025` and so on). Two are installed with the setup program, and one
with `install.bat` into `C:\Мир (x86) & O'Brien`. The test runs without an administrator's rights. To run it on your own
computer:

```
pip install playwright pillow
python tools\live\test_live.py C:\path\to\the\installed\release
```

It uses the mouse and the keyboard, so leave them alone while it runs (a few minutes).
