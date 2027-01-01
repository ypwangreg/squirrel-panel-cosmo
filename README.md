# Squirrel Panel, one program for every system

A settings panel for [Rime](https://rime.im) input methods. It is a port of
[wolfprince12/squirrel-Panel](https://github.com/wolfprince12/squirrel-Panel) (version 2.0.5, a macOS app in SwiftUI)
to C and [Cosmopolitan Libc](https://github.com/jart/cosmopolitan): `squirrel-panel.com` is a single file of 2.4 MB, meant to
run unchanged on Linux, macOS, Windows and the BSDs, on x86-64 and ARM64. The panel itself opens in your browser.

![The panel in Chrome on LiberNT: a colour scheme chosen and saved](docs/libernt-panel.png)

*The program running on [LiberNT](https://github.com/libernt/libernt), an open-source NT system, in a virtual machine.*

![The Schemas page in Chrome on Ubuntu, with fcitx5-rime](docs/linux-schemas.png)

*On Linux (Ubuntu) with fcitx5-rime.*

![The panel in Safari on macOS 26, with Squirrel installed](docs/macos-panel.png)

*On macOS 26 with Squirrel.*

| Input method | System | Settings file |
|---|---|---|
| Squirrel 鼠须管 | macOS | `squirrel.custom.yaml` |
| Weasel 小狼毫 | Windows | `weasel.custom.yaml` |
| ibus-rime | Linux, BSD | `ibus_rime.custom.yaml` |
| fcitx5-rime | Linux, BSD | none: its look belongs to fcitx5's theme |

`default.custom.yaml` and `rime_ice.custom.yaml` are edited for all of them.

## Start it

    sh ./squirrel-panel.com      # Linux, macOS, BSD
    squirrel-panel.com           # Windows

From an interactive shell `./squirrel-panel.com` works too. Some programs (a desktop launcher, Python's `subprocess`) cannot start
this file format by themselves: let them run `sh squirrel-panel.com`. `--help` lists the options.

On Apple Silicon the first start compiles a small loader, which needs Apple's command line tools (`xcode-select --install`). Download with
`curl -LO` there: macOS may refuse a file downloaded by a browser until it is allowed under Privacy & Security.

Useful options:

- `--user-dir FOLDER` works on a copy of your configuration, and never tells an input method to reload
- `--frontend squirrel|weasel|fcitx5|ibus` when several are installed
- `--api /api/state '{}'` one request without the browser

Downloads use the system's `curl`.

## What it does

Colour schemes with a live preview and an editor, fonts and layout, schema list and hotkeys, page size and switch keys, per-application
options, Rime Ice switches, lexicons, fuzzy pinyin and Lua filters, the Amethyst typing correction, punctuation, custom phrases
and dictionaries, backups with comparison and restore, sync settings, installing Rime Ice and the Wanxiang grammar
model, deployment with YAML errors by file and line. English, 简体中文, 繁體中文.

How it treats your files:

- It writes only what you changed, and only the lines concerned. Comments, order and keys it does not know stay. The edited text is parsed
  again before it is written; if the result is not exactly what was meant, nothing is written.
- A file that does not parse is never written over.
- A backup is made before each change (the newest 20 are kept).
- Downloaded packages are compared with the SHA-256 that GitHub publishes. If that is not possible, it says so.

The server behind the page listens on 127.0.0.1 only. The address printed at the start holds a code that works once; requests without the
session, or from another site, are refused. It ends by itself ten minutes after the page is closed.

## Different from the original

- `key_bindings` in `squirrel.custom.yaml`, which the original writes, is not read by Squirrel. Keys go to `key_binder/bindings/+` in
  `default.custom.yaml`.
- Punctuation is merged into Rime's own table instead of replacing it.
- The original's third-party GitHub proxies are not used; mirrors are NJU and, for the grammar model, its author's cnb.cool.
- The list of learned words is not edited here (the files are shown, and can be moved to the trash).
- Left out: the author's promotional links, and the iCloud folder picker (the iCloud folder is suggested on macOS).

## What was tested

| | |
|---|---|
| Linux x86-64 (Ubuntu) | everything below, with librime 1.10 and a real install of Rime Ice |
| Linux x86-64 (Alpine, Debian 12, Fedora) | starts, reads the settings, serves the page (in containers) |
| Linux ARM64 | starts and reads the settings (under qemu) |
| LiberNT (NT, x86-64) | starts from `cmd`, opens the browser, serves the page to Chrome 159, writes `weasel.custom.yaml`, ends with Ctrl+C. Without Weasel, so deploying was not tried; package downloads neither |
| iOS 26.6 (arm64, a virtual research iPhone) | a build of its own, see below: starts, serves the page to Safari, writes `squirrel.custom.yaml`. As root, on a test folder |
| macOS 15.8 and 26.7, Apple Silicon and Intel | starts, serves the page to Safari and Chrome, and works with the real Squirrel 1.1.2: a changed page size was deployed and built (on GitHub's Macs, `.github/workflows/macos.yml`). Typing with Squirrel afterwards was not tried |
| Microsoft's Windows, BSD | **not tested.** The paths and commands for Weasel come from its sources |
| Reload of a running fcitx5 or ibus | **not tested** |
| Installing the grammar model (384 MB) | **not tested** from end to end |

What it wrote on LiberNT, seen from `cmd`:

![cmd on LiberNT: the folder and weasel.custom.yaml](docs/libernt-file.png)

LiberNT looks for a program's Windows header in the first 64 KB only, and Cosmopolitan's linker puts it just behind them.
`tools/pe_early.c` copies it to the front as the last step of the build.

### iOS (experimental)

iOS does not start the `.com` file, so there is a build of its own, `squirrel-panel-ios-arm64.tar.gz`, made from the same source by
`tools/build_ios.sh`. It is a command-line program signed ad hoc, not an app: it runs on a jailbroken or research iPhone
(`./squirrel-panel --user-dir FOLDER --no-browser`, then the address in Safari) and **not on a normal iPhone**. It offers Squirrel's
settings; there is no support for an iOS keyboard yet.

<img src="docs/ios-panel.png" width="300" alt="The panel in Safari on iOS"> <img src="docs/ios-songyan.png" width="300" alt="Typing nihao with the Songyan keyboard on iOS">

Left: the panel in Safari. Right: typing with Rime on the same virtual iPhone, with [Songyan (松烟)](https://github.com/Suzukaa-a/songyan-ios),
an open-source Rime keyboard for iOS. Songyan is a separate project (GPL-3.0) and is not part of this one; get it from its own page. This
panel does not edit its settings.

## Build

    make COSMO=~/cosmocc         # o/squirrel-panel.com; cosmocc from https://cosmo.zip/pub/cosmocc/
    make native                  # with the system's compiler
    make test                    # unit tests with address and undefined-behaviour checks
    make check                   # the finished program: command line, HTTP, rime_deployer if installed
    make check-ui                # every page in headless Chrome (Node 22 or later)

`src/` is the program, `web/` the page, `data/` what is packed into the file. `tools/make_i18n.py` makes `web/i18n/` from the
original's strings and `tools/strings.json`; `tools/make_pinyin.py` makes `data/pinyin.txt`.

## Credits and licences

GPL-3.0 (`LICENSE`), as the original. Design, texts, correction rules, colour schemes, logo and the Amethyst correction are by
Mr. Dawolf / 大狼 ([wolfprince12](https://github.com/wolfprince12/squirrel-Panel)) and its contributors. The idea of editing YAML line by line came to it from
[TriFecta](https://github.com/thesadbee/TriFecta) by thesadbee (GPL-3.0). `data/squirrel.yaml` and
`data/weasel.yaml` come from Squirrel and Weasel (GPL-3.0), `data/pinyin.txt` from Unicode's Unihan database (Unicode License),
`tests/ice/` from [Rime Ice](https://github.com/iDvel/rime-ice) (GPL-3.0). libyaml and miniz (MIT) are in `third_party/`.
Not affiliated with the RIME project.
