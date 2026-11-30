# DashNX360

**The Xbox 360 dashboard experience, rebuilt as a Nintendo Switch HOME menu.**

DashNX360 brings the Metro dashboard and Xbox Guide to a Switch running Atmosphère. Browse your installed games and homebrew, pin favorites, and pick up where you left off with the HOME button.

[**Download v1.8.2**](https://github.com/Paradisz/DashNX360/releases/tag/v1.8.2) · [HOME setup and rollback](home/README.md) · [Code reuse](LICENSE.md)

## What’s inside

| Feature | What you can do |
| --- | --- |
| **Metro** | Browse the 2015-style dashboard, My Games, and the Guide. |
| **Games & profiles** | Select a local user, launch installed games, and resume or close a running game. |
| **My Apps** | Launch the selected `.nro` in Applet Mode or through the host title you select in Settings. |
| **System settings** | Adjust brightness and volume, switch saved Wi‑Fi networks, edit IPv4 and DNS settings, and pair controllers or Bluetooth audio devices. |

## Install v1.8.2

- **HOME replacement** — Use the HOME ZIP on an Atmosphère EmuMMC setup. Back up any existing HOME replacement, copy the contents of `sd-root/` to the SD root, and reboot into the same EmuMMC. Keep `switch/dashx360switch/state.txt` when upgrading to preserve your settings. See the [HOME guide](home/README.md) for the file layout and rollback steps.
- **Homebrew Menu app** — Copy the NRO into `switch/` and open it from the Homebrew Menu. System-level controls and direct title override are features of the HOME build.

The v1.7.8 launch fix was confirmed on a Switch. Retail games and repeat Title Override launches worked after closing homebrew. Wi‑Fi switching and Bluetooth pairing still need Switch testing. Bluetooth audio requires firmware 13.0.0 or later.

## Find your way around

| I want to… | Where to go |
| --- | --- |
| Choose a player | **Social → Sign In or Out**, then use **Left / Right** and **A** |
| Launch a game | **Games → My Games** |
| Run homebrew | **Apps → My Apps**, then choose **Applet Mode** or **Title Override** |
| Set the Title Override host | **Settings → Preferences → Title Override** |
| Adjust brightness, volume, or wireless settings | **Settings → System** |

Found a bug? Include your Switch firmware, Atmosphère version, DashNX360 version, and the steps to reproduce it. [Open an issue](https://github.com/Paradisz/DashNX360/issues/new)

Enable **Startup Animation** under **Settings → Preferences** to play the intro
at dashboard startup. Returning HOME or resuming a game skips the intro.
**Open Tray** shows the running title and resumes it when available.

## Import Xbox 360 themes

Copy the original STFS theme file into `/switch/dashx360switch/themes/` on the
SD card. Keep its original filename, including extensionless filenames.
Open **Settings → Preferences → Themes** and select the theme. DashNX360
rescans the folder each time you open Themes and remembers your selection.

DashNX360 uses the package’s embedded wallpapers. Wallpaper 1 covers Home and
the other tabs by default. Wallpapers 2, 3, and 4 are used on Games, Apps, and
Settings when present.

## Build from source

Install devkitPro’s `switch-dev` toolchain and set `DEVKITPRO`.

```sh
make
make HOME_MENU=1
build_romfs romfs home.romfs
```

The first command builds `DashX360Switch.nro`. The HOME target builds `DashX360Home.nsp`. To assemble the HOME install, pair the NSP and RomFS with the [bundled uLoader build](uLoader-source/README.txt) and follow the [SD layout](home/README.md).

## Credits and reuse

Feel free to use, modify, and share the original DashNX360 code in your own projects. See the [reuse terms](LICENSE.md) and retain the notices for any third-party code you use.

AI assisted extensively with the Switch port, including implementation, debugging, and build packaging.

- [DashX360 by ZivvoZ](https://github.com/ZivvoZ/dashx360) provided the dashboard reference and associated assets.
- [HomemadeNX](https://github.com/Paradisz/HomemadeNX) supplied the uLoader used by the HOME build. Its source and license are in [uLoader-source](uLoader-source/).
- [switchbrew nx-hbloader](https://github.com/switchbrew/nx-hbloader) is credited in the earlier loader source under [loader](loader/).
- Xbox artwork, sounds, and trademarks belong to Microsoft and their respective rights holders.
