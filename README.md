<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/branding/banner-dark.png">
    <img src="docs/branding/banner-light.png" alt="KK NohBoard: Show every key you press." width="100%">
  </picture>
</p>

**Your keyboard and mouse, live on the screen.** For streams, tutorials and recordings, on Linux, Windows and macOS.

> **Our own version** of [NohBoard](https://github.com/ThoNohT/NohBoard) by Eric "ThoNohT" Bataille. The idea, the file format and most keyboards come from the original and its makers. [All credits](#credits)

![The control panel](docs/screenshots/panel.png)

## What it does

- **Shows every key, mouse button, wheel turn and mouse movement** the moment it happens.
- **63 keyboards included.** Your own NohBoard layouts and styles keep working.
- **Key prompts for tutorials:** `Ctrl + Shift + S` large on the screen. You choose how many, where, how long and in which colours.
- **Draw your own keyboard:** drag keys, resize them, press a key to connect it or type its number, undo everything.
- **Every colour is yours:** keys, letters, lines, pictures and background.
- **See-through and click-through:** put it on top of your game and click right through it.
- **Never records what you type.** Nothing is saved, nothing is sent.

![Key prompts](docs/screenshots/prompts.png)

## What is new in version 2

- **One small program.** No Qt, no installation, no runtime. Everything is inside.
- **Quiet:** uses no processor time while you don't press anything and the panel is closed.
- **Sharp on every screen,** also on 4K and at every size of the keyboard.
- **New control panel** with pictures of all keyboards, search, and everything on one page.
- **Five panel themes:** plain light, plain dark, Kompas light, Kompas dark and your own colours.
- **Real transparency,** no more green screen needed in OBS.
- **Right keys on every keyboard layout.** A Russian (or any other) layout no longer moves the keys on Linux.
- **Settings that did nothing now work:** mouse sensitivity, how long keys stay lit, capitals, window title.
- **Fixed:** numpad Enter, Print Screen, sideways scrolling, shared styles, many keys on macOS.

![Kompas dark, Kompas light, dark and light](docs/screenshots/themes.png)

## Start

1. Download the file for your system from the [releases](../../releases).
2. Start it. The control panel opens the first time. Later: right-click the keyboard and choose **Control panel**, or press `Ctrl + Alt + K`.
3. Pick a keyboard.

**Out of the way for a moment?** Right-click the keyboard and choose **Hide keyboard**. It comes back with the icon in the system tray, with the eye in the control panel, or when you start KK NohBoard again. This works on every desktop, also without title bars.

Used the older version? Your keyboards, styles and settings are copied the first time. The old files stay where they are.

| System | One thing to do first |
|---|---|
| **Linux** | Run `sudo usermod -aG input $USER` once and sign in again, so that KK NohBoard sees the keys in every program. The panel tells you if it is needed. |
| **Windows** | Nothing. While a program that runs as administrator is in front, Windows hides the keys from other programs. To see them there too, also run KK NohBoard as administrator. |
| **macOS** | Allow KK NohBoard in System Settings > Privacy & Security > Input Monitoring. The program isn't signed by Apple, so the first time you also choose *Open Anyway* there, under Security. |

### In OBS

- **Linux:** add a *Window Capture (Xcomposite)* and pick KK NohBoard. This also works on Wayland. Choose **Look > Behind the keys > See-through**.
- **Windows:** add a *Window Capture*, method *Windows 10 (1903 and up)*, and choose **See-through** in the same place.
- Does your capture show black behind the keys? Choose **Own**, pick green, and add a *Colour Key* filter in OBS.

### Wayland

KK NohBoard uses XWayland by default, because Wayland itself doesn't let a program stay on top or choose its own place. Do you want plain Wayland? Start it with `SDL_VIDEO_DRIVER=wayland` and let your desktop keep the window on top.

**Hyprland** (0.55 or newer, with Lua settings) needs nothing from you. KK NohBoard asks it to keep the keyboard on top, to let clicks through and to leave out blur, shadow and border. It never changes your settings files. For your own window rules: the keyboard has the class `kk-nohboard-keys`, the key prompts `kk-nohboard-prompts`, the right-click menu `kk-nohboard-menu`, the control panel `kk-nohboard`. The control panel floats, so that the keyboard doesn't cover it.

## Your files

Keyboards and styles are plain JSON, the same as in NohBoard. Drop a folder on the panel to add it, or use **Layouts > Add a folder**.

| System | Folder |
|---|---|
| Linux | `~/.local/share/kk-nohboard` |
| Windows | `%LOCALAPPDATA%\Kreative Kompas\KK NohBoard` |
| macOS | `~/Library/Application Support/KK NohBoard` |

## Build it

With Docker, for any system: `packaging/build.sh linux windows macos`. The result is in `dist/`.

Without Docker you need CMake 3.22, Ninja and GCC 11 or Clang 14 (on Windows: MinGW-w64), and on Linux the X11 and Wayland development packages from [the Dockerfile](packaging/docker/Dockerfile).

```bash
cmake -B build -G Ninja && cmake --build build && ctest --test-dir build
```

The tests open the program and use it, on Windows on a desktop you don't see and on Linux on your screen (`tests/desktop.sh ctest --test-dir build` hides them there too). `packaging/build.sh test` does it all in Docker, and fails when the tests go through less than 85% of the code (now 96%).

| Folder | What is in it |
|---|---|
| `src/core` | layouts, styles, key codes, settings; no window needed |
| `src/input` | reading keyboard and mouse, one file per system |
| `src/app` | the keyboard window, key prompts and control panel |
| `keyboards` | the included keyboards |
| `tests` | uses the program as a person does, and checks that every included keyboard and style loads and saves unchanged |

## Credits

**NohBoard**
- [Eric "ThoNohT" Bataille](https://github.com/ThoNohT), who made [NohBoard](https://github.com/ThoNohT/NohBoard)
- Marius "Buttercak3" Becker, Ivan "YaLTeR" Molodetskikh and Michal Mitter, who worked on it

**Keyboards and styles**
- BaronBargy, Burning Fish, Cloudwolf, Daigtas, Floatingthru, HAJohnny, Helixia, joao7yt, kernel1337, Krazy, layarion, MCCrafterTV, MtB1980, TicTacFoe, ToxicMirror, WayZHC, wingsltd, zolia, SirDifferential, flyingmongoose, JapanYoshi and dchitra

**This version**
- [Kreative Kompas](https://kreative-kompas.com) ([Khyretos](https://github.com/Khyretos)): first Qt version and this one, built together with AI (Claude and DeepSeek)
- toboil-features, who reported the wrong keys on Linux and improved the README

**Inside the program:** Dear ImGui, SDL, JSON for Modern C++, stb, NanoSVG, Lucide, Inter and DejaVu. See [THIRD-PARTY.md](THIRD-PARTY.md).

## Licence

[GPL-2.0](LICENSE), the same as the original NohBoard.
