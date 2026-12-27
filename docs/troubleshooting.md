# Troubleshooting

## Installing

| Problem | What to do |
|---|---|
| macOS says the installer cannot be opened | Allow it once: see [macOS blocks the installer](#macos-blocks-the-installer) |
| macOS says the file is damaged | Delete it and download it again from [Releases](https://github.com/sanyokkua/nfs-hp2-ps2-port/releases/latest) |
| Command Line Tools are missing, or the disc cannot be checked | Open Terminal, type `xcode-select --install`, wait until it finishes, press **Try again** or open the installer again |
| The installer refuses your disc image | It must be a supported version: see "Supported discs" in the [game notes](games/hp2.md#supported-discs) |
| Your copy is not an `.iso` file | Only `.iso` files can be chosen. Folders and other image formats are refused |
| Not enough disk space | Free the amount the installer asks for. Part of it is needed only while installing |
| The installation stops with an error | Try once more. If it stops again, report it with the installer's log (below) |

### macOS blocks the installer

The installer is not checked by Apple, so macOS blocks it the first time. Do this only with a file from this project's
[Releases](https://github.com/sanyokkua/nfs-hp2-ps2-port/releases/latest) page. The pictures are examples: your installer has another name.

1. Open the installer once and close the message with **Done**.
2. Open **System Settings > Privacy & Security** and scroll down to **Security**. Click **Open Anyway** next to the installer's name.

   <img src="screenshots/macos/1-privacy-and-security.webp" width="480" alt="The Security section of Privacy & Security, with Open Anyway next to the blocked installer">

3. macOS asks once more. Click **Open Anyway**.

   <img src="screenshots/macos/2-open-anyway.webp" width="260" alt="macOS asks whether to open the installer, with the buttons Open Anyway and Done">

4. Confirm with Touch ID or your Mac password. The installer opens, and macOS does not ask for this copy again.

   <img src="screenshots/macos/3-touch-id-or-password.webp" width="260" alt="macOS asks for Touch ID or an administrator's password">

You do not need to change **Allow applications from**.

## Playing

| Problem | What to do |
|---|---|
| The game runs slowly | Lower **Render Scale**, **Anti-aliasing** and **Shadows** in the settings menu |
| The race does not look smooth | Set **Frame Rate** to 60. The default is 30, as on the PlayStation 2 |
| The frame rate stops at 60 or 120 | **VSync** limits it to what your screen can show |
| Lines across a black and white picture | This is **Video Mode**, an easter egg of the game: **Tweaks > Video Mode > Off**, then start a new race |
| The car steers by itself | Raise **Controls > Stick Dead Zone** |
| The controller does nothing | Check it in the settings menu: **Controls > Test controller and keys** |
| The settings menu does not open with F1 | On a MacBook press **fn+F1**, or use **Cmd+,** |
| A setting made things worse | **Other > All settings > Reset to default** |

## Known issues

| What you see | When | What to do |
|---|---|---|
| The language does not change | during a race | Change it in the game's menus |
| Black bars beside the game's menus | with a wide picture | None. The menus are made for 4:3; races use the wide picture |
| No key was found that leaves the page of the **Debug Menu** | with the keyboard | Press F1 and choose **Exit Game** |
| The game slows down to 30 to 40 pictures a second | the car is stuck, spins its wheels and dust fills the screen; seen with a 3456x2168 picture and MSAA 4x on an M1 Pro | Drive on, or lower Render Scale |
| The game slows down, here to about 15 pictures a second | another window covers it completely | Bring the game's window to the front |

**Not tested:** the game from start to finish; a race for two players to its end; the Tracks cheat; any disc but
the USA one. How bright the picture is next to a real PlayStation 2 was not compared.

## Logs and reports

1. Write down what you did, what you expected and what happened.
2. Open the logs: settings menu, **Other > Logs**. The game's log is `hp2.log`. The installer writes a file named
   `install-` with the date and time.
3. Open an [issue](https://github.com/sanyokkua/nfs-hp2-ps2-port/issues) with the game, the port's version, your Mac, the macOS version, a
   screenshot and the log.

Read the log before you attach it: it can contain folder names of your Mac. Never attach game files.
