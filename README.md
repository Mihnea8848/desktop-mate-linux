<p align="center">
  <img src="docs/images/banner.png" alt="Desktop Mate on Linux" width="920">
</p>

# Desktop Mate on Linux

[![Release](https://img.shields.io/github/v/release/Mihnea8848/desktop-mate-linux)](https://github.com/Mihnea8848/desktop-mate-linux/releases/latest)
[![License](https://img.shields.io/github/license/Mihnea8848/desktop-mate-linux)](LICENSE)
[![Downloads](https://img.shields.io/github/downloads/Mihnea8848/desktop-mate-linux/total)](https://github.com/Mihnea8848/desktop-mate-linux/releases)
[![KDE Plasma 6, Wayland](https://img.shields.io/badge/KDE%20Plasma%206-Wayland-1d99f3?logo=kde&logoColor=white)](#install)

[![Support me on Ko-fi](https://ko-fi.com/img/githubbutton_sm.svg)](https://ko-fi.com/mihnea8848)

Run [Desktop Mate](https://store.steampowered.com/app/3301060/Desktop_Mate/),
the desktop mascot from Steam, on Linux. She is drawn with a real transparent
background, clicks go through to your apps, and she sits on your windows,
rides along when you move them and falls when you minimize them. It works on
KDE Plasma (Wayland) through GE-Proton, without touching the game files.

On plain Proton the game shows a black box that covers the screen, and the
character never notices a single window. This project fixes all of that.

It also adds things the Windows version does not have, such as your own VRM
models as characters. See [Features](#features).

[Features](#features) · [Install](#install) · [How to use it](#how-to-use-it) ·
[Launch options](#launch-options) · [Troubleshooting](#troubleshooting) ·
[How it works](#how-it-works)

## Why I made this

I made this out of frustration. Desktop Mate keeps moving further away from the
people who use it: instead of making the app better for its users, the
developers obfuscated the code to lock out mods and put their effort into new
ways to make money from it. Linux was never supported, and the attempts I
found never got past a black box or a heavy screen-streaming workaround.

People who bought characters for it deserve to use what they own, on the system
they choose. This repository is for the Linux users.

## Features

### What makes the game work on Linux

- **Transparent background.** Only the character is drawn, with soft edges and
  real per-pixel alpha.
- **Clicks go through.** You can use whatever is under the empty space around
  her. The clickable area follows her shape.
- **She sits on your windows.** Drop her on the top edge of a window and she
  stays on it, rides along when you move it, and falls when you minimize or
  close it. Native Wayland windows work too.
- **She follows your cursor** anywhere on the screen, also over Wayland apps.
- **Tray icon, menus and "Launch at startup"** work. The last one becomes an
  autostart entry of your desktop.
- **It starts when the game refuses to.** The game sometimes asks you to update
  a copy that is already current and closes. That screen is skipped.

### What it adds to the game

- **Custom characters.** Add VRM models to the game's own character list. Each
  one gets a slot with a portrait, and has its own place and size. It idles, sits,
  gets dragged and talks like an official character, also in Multi-Character
  mode. More under [Custom characters](#custom-characters).
- **Brightness for each character**, for models that look too bright or too
  dark on your screen.
- **Battery saver**, which limits the game to 30 FPS.
- **Smoother dragging.** She moves at your screen's refresh rate while you drag
  her, instead of 60 FPS.
- **Sanrio characters with everyone else.** In Multi-Character mode the game only
  lets them stand with each other. Here they can stand with anyone.
- **Switches** to turn off window sitting or smooth animation.

None of this changes the game's files.

### Tested on

I run it every day on CachyOS, KDE Plasma 6.8.1 (Wayland), an NVIDIA RTX 4060
and GE-Proton 11-12. Other setups are untested, so I would love to hear how it
goes on yours, good or bad.

## Known problems

- Only KDE Plasma is supported, because the window list comes from a KWin
  script. Hyprland and sway could be added; see the roadmap.
- The tray menu does not close when you click somewhere else. It closes when
  you switch windows, or after 8 seconds.
- CPU use is high: about one core on my laptop.
- Flatpak Steam is untested.
- Custom characters are drawn with the game's MToon shader, so they look close
  to the official characters but not the same. When a file cannot be used, its
  slot says why; more is in `/dev/shm/ghost-bridge/dmhook.log`.
- After a start, the character a custom one takes its animations from shows up
  first and is replaced a few seconds later.

## Install

You need Steam with Desktop Mate installed, KDE Plasma 6 on Wayland, and
GE-Proton 11-12 or newer. Install GE-Proton with
[ProtonPlus](https://github.com/Vysp3r/ProtonPlus) or
[ProtonUp-Qt](https://github.com/DavidoTek/ProtonUp-Qt).

### Arch Linux, CachyOS and other Arch-based systems

The package comes from a signed pacman repository and updates with the rest
of your system. Trust the signing key once:

```sh
curl -fsSL https://raw.githubusercontent.com/Mihnea8848/desktop-mate-linux/main/packaging/keys/release-signing-key.asc | sudo pacman-key --add -
sudo pacman-key --lsign-key F8C7376657A5D82B72F10B9515F891FB0894DEF1
```

Add the repository at the end of `/etc/pacman.conf`:

```ini
[desktop-mate-linux]
Server = https://github.com/Mihnea8848/desktop-mate-linux/releases/download/repo
```

Then install it, quit Steam completely (Steam menu, Exit) and set it up:

```sh
sudo pacman -Syu desktop-mate-linux
desktop-mate-linux setup
```

### Other distributions

Quit Steam completely (Steam menu, Exit) and run:

```sh
curl -fsSL https://raw.githubusercontent.com/Mihnea8848/desktop-mate-linux/main/get.sh | sh
```

It downloads the latest release, checks its signature, installs it to
`~/.local/share/desktop-mate-linux`, points the game's launch options at it
and picks your newest GE-Proton. It needs no root. From then on it updates
itself: once a day, when the game starts, it looks for a new release and
installs it for the next start, keeping the previous version. Set
`DM_UPDATE=off` to stop that, or run `desktop-mate-linux update` by hand.
`desktop-mate-linux uninstall` removes it again.

Releases marked "Pre-release" (tags like `v0.5.4-beta.1`) carry fixes I could
not test on my own setup. Neither the pacman repository nor the daily update
installs them. To try one, put `DML_TAG=v0.5.4-beta.1` in front of `sh` in
the command above. The daily update then waits for the full release.

You can also download a tarball from the
[releases page](https://github.com/Mihnea8848/desktop-mate-linux/releases),
extract it somewhere it can stay and run `./desktop-mate-linux setup` in that
folder.

### Then

Start Steam and then Desktop Mate. If you had never started the game before,
start it, quit it and start it once more. To undo the setup, run
`desktop-mate-linux remove` with Steam closed.

Building from source instead is one command on Arch Linux:

```sh
sudo pacman -S --needed base-devel clang lld llvm mingw-w64-headers mingw-w64-crt
git clone https://github.com/Mihnea8848/desktop-mate-linux.git
cd desktop-mate-linux && ./build.sh
```

### Older GE-Proton

GE-Proton 11-12 and newer include my fix for smooth animation. With 11-7 to
11-11 she works, but moves at about 45 FPS because a quarter of the frames get
lost on the way to the screen. Update GE-Proton if you can. If you have to
stay on one of those versions, `tools/build-ge-proton.sh` rebuilds one library
of it with the fix and installs it as a separate compatibility tool, for
example `GE-Proton11-11-desktopmate`:

```sh
sudo pacman -S --needed git base-devel flex bison libx11 libxext libxcomposite wayland
tools/build-ge-proton.sh
```

Then restart Steam and run `desktop-mate-linux setup` again.

## How to use it

Start Desktop Mate from Steam as usual.

| You want to | Do this |
| --- | --- |
| Open the menu | Right-click the character, or use the tray icon |
| Move her | Drag her |
| Let her sit on a window | Drag her to its top edge and let go |
| Change the character | Menu, "Change Character" |
| Show several characters | Turn on "Multi-Character" at the top of that list, then click the ones you want |
| Start her with your desktop | Menu, "Settings", "Global Settings", "Launch at startup" |

### Custom characters

1. Open the menu, "Change Character", and click "Add a VRM model".
2. Pick a `.vrm` file. It is copied to
   `~/.local/share/desktop-mate-linux/characters`, so you can also put files there
   yourself.
3. The model gets a slot at the top of the list and comes out after a few
   seconds. From then on it works like any other slot. The portrait is taken the
   first time the model is out.

VRM 0.x and 1.0 files both work. [VRoid Hub](https://hub.vroid.com) has many, and
[VRoid Studio](https://vroid.com/studio) makes them. Check the license of a model
before you use it.

A VRM file contains no animations and no voice, so a custom character borrows
them from one of the official characters you have. At first that is the one who
is out when you add the model. To change it, go to "Settings", "Global Settings",
"VRM Models", pick the model and choose another character under "Moves and Voice".
You can rename or delete the model there too. Deleting also removes the copied
file.

If a model cannot be used, its slot says why.

### Settings inside the game

| Where | Setting | What it does |
| --- | --- | --- |
| Character Settings | Brightness | How bright this character is drawn |
| Global Settings, Linux Settings | Battery saver (30 FPS) | Lower frame rate, less power |
| | Sit on windows | Whether she notices your windows. Applies on the next start |
| | Smooth animation | Draws straight to the screen. Turn it off if you see glitches. Applies on the next start |
| Global Settings, VRM Models | Name, Moves and Voice, Delete | See above |

The first start also sets the game's anti-aliasing to **MSAA (HQ)**. In my
testing the other modes look poor under Proton, and MSAA costs almost nothing
(about 2 W and no frame rate on my laptop). This happens once; if you pick another
mode afterwards, it stays.

### Commands

| Command | What it does |
| --- | --- |
| `desktop-mate-linux setup` | Points Desktop Mate in Steam at this project. Steam must be closed |
| `desktop-mate-linux setup --tool NAME` | The same, with a GE-Proton version you name |
| `desktop-mate-linux remove` | Undoes the setup |
| `desktop-mate-linux update` | Installs a newer release (only for installs from `get.sh`) |
| `desktop-mate-linux uninstall` | Undoes the setup and removes an install from `get.sh` |
| `desktop-mate-linux build-proton` | Smooth animation for [older GE-Proton](#older-ge-proton) |
| `desktop-mate-linux version` | Prints the installed version |

## Launch options

`desktop-mate-linux setup` fills these in. To do it by hand, right-click Desktop
Mate in Steam, open Properties, and set the launch options under General. The path
depends on how you installed it:

```sh
# pacman package
/opt/desktop-mate-linux/launch.sh %command%

# get.sh
/home/YOU/.local/share/desktop-mate-linux/current/launch.sh %command%
```

Under Compatibility, choose GE-Proton 11-12 or newer.

Options go in front of the path, separated by spaces:

```sh
DM_FPS=30 /opt/desktop-mate-linux/launch.sh %command%
DM_FPS=30 DM_NO_BRIDGE=1 /opt/desktop-mate-linux/launch.sh %command%
```

Tools like `mangohud` or `gamemoderun` go there too, after the options:

```sh
DM_FPS=30 gamemoderun /opt/desktop-mate-linux/launch.sh %command%
```

You can also put the options in `~/.config/desktop-mate-linux/local.conf`, one per
line. That file wins over the launch options, and switches you changed in the game's
settings win over both.

| Option | Default | What it does |
| --- | --- | --- |
| `DM_FPS` | | Limit below 60 FPS, for example 30 to save battery |
| `DM_PROTON` | | Use this Proton folder instead of the one chosen in Steam |
| `DM_NO_BRIDGE` | | `1` starts without the window bridge: no sitting on windows |
| `DM_HOOK` | `1` | `0` adds nothing to the game: no extra settings, no custom characters |
| `DM_SHAPE_INTERVAL` | `200` | How often, in ms, the clickable area is updated |
| `DM_DIRECT` | `1` | `0` copies every frame like older GE-Proton does |
| `DM_LAUNCH_GUARD` | on | `off` lets the game close itself with "Please update to the latest version" |
| `DM_SANRIO_MULTI` | on | `off` brings the Sanrio limit in Multi-Character mode back |
| `DM_UPDATE` | on | `off` stops installs from `get.sh` updating themselves |
| `DM_UNITY_ARGS` | `-job-worker-count 2` | Arguments for the game's Unity player. More than two workers only cost CPU |
| `DM_UNITY_LOG` | | `1` writes the game's own log to `/dev/shm/ghost-bridge/unity.log` |
| `DM_GAME_TRANSPARENT` | `1` | `0` drops the click-through flag of the game window. For troubleshooting |

### Files

| Path | Content |
| --- | --- |
| `~/.config/desktop-mate-linux/local.conf` | Your options. Start from `local.conf.example` |
| `~/.config/desktop-mate-linux/game.conf` | The switches from the game's settings |
| `~/.config/desktop-mate-linux/brightness.conf` | Brightness of each character |
| `~/.config/desktop-mate-linux/characters.conf` | Names and base characters of your models |
| `~/.local/share/desktop-mate-linux/characters` | Your `.vrm` files |
| `/dev/shm/ghost-bridge` | Logs of the current session |

## Troubleshooting

Logs are in `/dev/shm/ghost-bridge/`: `launch.log` from the start script,
`ghost.log` from the window bridge, and `dmhook.log` from the part inside the
game.

- Black rectangle around her: the game is not running on GE-Proton 11-7 or
  newer.
- She is blurry or clicks land in the wrong place: start the game once more,
  or run `desktop-mate-linux setup` again with Steam closed.
- She stops moving and the image freezes: something ran `proton run` in the
  game's prefix (protontricks, for example), which removes the drive the game
  runs from. `launch.sh` puts it back within two seconds, but if the game
  noticed first, restart it.
- Title bars of all windows disappear: a KWin window rule for the game was
  changed while it ran. Quit the game and do not add KWin rules for it.
- "Please update to the latest version" and the game closes: the game's own
  build check refused to launch it, even though Steam has the current build.
  That screen is now ignored and the game keeps running; `dmhook.log` says
  "the game refused to launch". Set `DM_LAUNCH_GUARD=off` to let it through.
- A Sanrio character refuses to share Multi-Character mode with a non-Sanrio
  one: the game ships a rule pairing the six Sanrio characters only with each
  other. That rule is now lifted; `dmhook.log` says "sanrio: freed 6
  characters". Set `DM_SANRIO_MULTI=off` to put it back.

- A custom character does not come out: its slot shows the reason, and
  `dmhook.log` has more. The character it borrows from must be one you can use
  in the game.

For a bug report, attach the output of `tools/report.sh`.

## How it works

A KWin script sends the real window list and cursor position to a small helper
that runs inside the game's Wine session. The helper creates an invisible copy
of each window there, so the game sees your desktop as if it were on Windows,
and sends the game's moves and minimizes back to KWin. GE-Proton's overlay
patch provides the transparency, and a small library loaded into the game adds
the extra settings and loads custom characters with the VRM loader the game
already ships. The details, and
everything I measured, are in [docs/how-it-works.md](docs/how-it-works.md).

## Roadmap

- Hyprland and sway support

## Contributing

Bug reports, test results from other hardware and pull requests are all
welcome. See [CONTRIBUTING.md](CONTRIBUTING.md).

If this project is useful to you and you want to support it, you can buy me a
coffee on [Ko-fi](https://ko-fi.com/mihnea8848).

## License

Copyright (c) 2026 Mihnea Gîrbăcică (Mihnea8848). Free software under the GNU
General Public License, version 3 or later: you can use, change and share it,
and anything you distribute based on it must stay under the same license, with
source code. See [LICENSE](LICENSE).

Desktop Mate is made by infiniteloop Co., Ltd. This project is not affiliated
with them and contains no game files.
