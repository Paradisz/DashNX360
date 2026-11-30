# DashNX360

![DashNX360 logo](docs/dashnx360-logo.png)

DashNX360 is a Metro-style HOME menu replacement for Nintendo Switch running Atmosphère. It brings the 2015-era dashboard, profile carousel, My Games, and Guide to the Switch and adds touch navigation alongside controller input.

[**Download v1.0.0 for Atmosphère**](https://github.com/Paradisz/DashNX360/releases/tag/v1.0.0) · [HOME file layout and rollback](home/README.md) · [License and reuse](LICENSE.md)

## Install

1. Power off your Switch and open its SD card on a computer. The HOME package is intended for Atmosphère on EmuMMC.
2. Back up `atmosphere/contents/0100000000001000/` if it exists. This program ID can host one HOME replacement at a time. If you already use DashNX360, also back up `switch/dashx360switch/` and `atmosphere/config/override_config.ini` if present.
3. Extract `DashNX360-HOME-v1.0.0.zip`. Copy the **contents** of `sd-root/` to the root of the SD card, merging directories. Keep `switch/dashx360switch/state.txt` to retain your profiles, pins, and preferences. The included `uLoader-source/` is for rebuilding.
4. Reinsert the card and boot the same Atmosphère EmuMMC. Choose a local Switch profile or use **Skip Sign-In**.

To return to the previous HOME menu, power off the Switch, remove the installed `atmosphere/contents/0100000000001000/exefs.nsp`, restore your backup of that folder if you had one, and reboot. See the [HOME guide](home/README.md) for the full file layout.

The standalone Homebrew Menu variant builds as `DashX360Switch.nro`. Copy it into `switch/` and run it from the Homebrew Menu. Retail launch and direct Title Override are features of the HOME build.

## Controls

| Action | Controller | Touchscreen |
| --- | --- | --- |
| Navigate the dashboard | D-pad or left stick to move, **L/R** to switch tabs | Tap a tab or tile, or swipe left or right |
| Select or return | **A** to select, **B** to go back | Tap an item or the displayed **Back** control where available |
| Browse games and profiles | D-pad or left stick, **L/R** to page through games | Swipe left or right and tap a card |
| Browse lists | D-pad or left stick | Swipe up or down and tap a row |
| Open the Guide | **−** | Tap **Guide** on the dashboard |
| Resume a suspended title | Press **HOME** from the dashboard or choose **Resume Game** in the Guide | Tap **Open Tray** or choose **Resume Game** in the Guide |

Touch gestures use one finger at a time. System applets have their own controls.

## Use the dashboard

- **Switch profiles** through **Social → Sign In or Out**. Add User opens the Switch user creator. Sign Out clears the saved selection.
- **Play installed games** through **Games → My Games**. Open Tray shows the running title. Use the Guide’s **Close Game** action to end it. Close the game before changing users.
- **Launch homebrew** through **Apps → My Apps**. **Applet Mode** starts the selected `.nro` through the Album applet. **Title Override** starts it through the installed host game chosen under **Settings → Preferences → Title Override**. Press **Y** in the host picker to enter a 16-digit title ID manually. Retail launches from My Games use the regular game launch path.
- **Adjust system settings** under **Settings → System**. Use **Left/Right** on Brightness or Volume, or tap the on-screen adjustment controls. Wi-Fi Settings shows the current connection and lets you manage saved networks and IPv4 or DNS settings. Wireless Controllers opens the Switch pairing screen. Bluetooth Audio requires Switch firmware 13.0.0 or later.
- **Play the startup animation** by enabling **Settings → Preferences → Startup Animation**. It plays when the dashboard starts. Returning HOME and resuming a game skip it.
- **Import an Xbox 360 theme** by copying the original STFS package to `/switch/dashx360switch/themes/`. Keep the original filename, including extensionless names. Open **Settings → Preferences → Themes** to rescan and choose it. The first wallpaper is the default. Wallpapers two, three, and four are used on Games, Apps, and Settings when available.

## Build from source

Install devkitPro's `switch-dev` toolchain, set `DEVKITPRO`, and make sure `$DEVKITPRO/tools/bin` is on your `PATH`. The dashboard builds against libnx using C++20.

```sh
make
make HOME_MENU=1
build_romfs romfs home.romfs
```

- `make` builds `DashX360Switch.nro` with an embedded RomFS.
- `make HOME_MENU=1` builds `DashX360Home.nsp`. Install it as `atmosphere/contents/0100000000001000/exefs.nsp`.
- Install the separate `home.romfs` at `switch/dashx360switch/home.romfs`. Build the included [uLoader source](uLoader-source/README.txt) and install its three files using the [HOME layout](home/README.md).
- Use the [v1.0.0 tag](https://github.com/Paradisz/DashNX360/tree/v1.0.0) for the stable release source.

## Compatibility and troubleshooting

The project owner confirmed the touchscreen HOME package worked on their Switch. The stable release carries the same runtime files. A full hardware matrix across Switch models, firmware, Atmosphère versions, wireless features, and performance remains unverified.

For launch issues, check `switch/dashx360switch/loader.log` and `switch/dashx360switch/log_uLoader.log`. When filing a report, include your Switch model, firmware, Atmosphère version, whether you use EmuMMC, the DashNX360 version, and reproduction steps. [Open an issue](https://github.com/Paradisz/DashNX360/issues/new)

## Credits and licensing

You may use, modify, and redistribute the original DashNX360 code under the [project's reuse terms](LICENSE.md). Retain applicable third-party notices. AI assisted extensively with implementation, debugging, and packaging.

- The dashboard reference and associated assets came from [DashX360 by ZivvoZ](https://github.com/ZivvoZ/dashx360).
- The HOME build includes uLoader from [HomemadeNX](https://github.com/Paradisz/HomemadeNX). The bundled source and license are in [uLoader-source](uLoader-source/).
- The earlier loader source credits [switchbrew nx-hbloader](https://github.com/switchbrew/nx-hbloader). See the [loader notices](loader/LICENSE.md).
- Xbox artwork, audio, and trademarks remain subject to the terms of Microsoft and their respective rights holders.
