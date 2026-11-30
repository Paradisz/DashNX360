# HOME hardware-test package

This is a hardware-test preview for Atmosphère EmuMMC. The regular
DashX360Switch NRO remains the build for normal Homebrew Menu use.

The archive contains these paths under `sd-root/`:

- `atmosphere/contents/0100000000001000/exefs.nsp` — DashX360 HOME system applet
- `switch/dashx360switch/home.romfs` — dashboard assets
- `switch/dashx360switch/loader/main` — HomemadeNX uLoader executable
- `switch/dashx360switch/loader/applet.npdm` — uLoader applet metadata
- `switch/dashx360switch/loader/application.npdm` — uLoader application metadata

Use a separate test microSD or keep a backup of the existing
`atmosphere/contents/0100000000001000` directory before adding those files.
Only one HOME replacement can occupy that program ID. The ExeFS package is
an Atmosphère content override.

If the console fails to boot or the menu stops responding, power it off and
remove the added `exefs.nsp` using a computer. Restore the original folder
from backup if one existed, then boot the same EmuMMC again.

Test cold boot, user selection and persistence, starting an installed title,
returning via HOME, resuming, and gracefully closing a game.
My Apps passes the selected NRO directly to the bundled HomemadeNX uLoader.
Applet Mode uses the Album applet as its host. Title Override uses the installed
game selected under **Settings → Preferences → Title Override** and the selected
user. Press **Y** in the picker to enter a 16-digit title ID. Launch it from
**My Apps → Title Override**. DashX360 uses one unused per-title slot in
`atmosphere/config/override_config.ini` and clears its title ID when
Atmosphère finishes loading. The slot is reserved for DashX360 across boots.
This build needs on-device testing.

Open **Settings → System** and press **Left / Right** on Brightness or Volume
to adjust the built-in screen or active audio output. **Wi-Fi Settings** lets
you toggle Wi-Fi and view the current network and signal strength.
**Saved Networks** switches Wi-Fi profiles, and **Add Network Manually** adds
an open or WPA2 network by name. **Current Network Settings** lets you switch
between automatic and manual IPv4 or DNS settings.

**Wireless Controllers** opens the Switch pairing and grip/order screen.
**Bluetooth Audio** discovers speakers and headphones, lists paired devices,
and connects or disconnects them. Bluetooth audio requires firmware 13.0.0
or later.

Enable **Startup Animation** under **Settings → Preferences** to play the intro
at dashboard startup. Returning HOME or resuming a game skips the intro.
**Open Tray** shows the running title and resumes it when available.

The **Select User** menu also offers **Add User**, which opens the Switch's
system user creator and refreshes the profile list when it closes. Use
**Sign Out** to clear the saved selection. Close a running game from the
Guide before changing the selected user.

The release includes the uLoader source and license. Build instructions are
in `uLoader-source/README.txt`.

After a launch attempt, `switch/dashx360switch/loader.log` records the HOME
handoff. uLoader writes its own diagnostics to
`switch/dashx360switch/log_uLoader.log`.
