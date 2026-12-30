import { doc, DISCORD_URL, PS3RECOMP_URL, REPO_URL, SERVER_REPO_URL } from "@/lib/config";
/** Written from the project's own documentation. */
export interface Guide { slug: string; title: string; description: string; body: string }
export interface Docs { title: string; description: string; lead: string; guides: Guide[]; legal: Omit<Guide, "slug">; privacy: Omit<Guide, "slug"> }

const en: Docs = {
  title: "Docs", description: "How to install, update and play Sonic 4 Episode I Recompiled, with controls, online features and answers to common questions.",
  lead: "What you need to know to play. The deeper technical documents are in the repository.",
  guides: [
    { slug: "install", title: "Install and first run", description: "From the download to the first act, on every platform.", body: `
## Before you start

You need your own legal copy of the EU edition of *Sonic the Hedgehog 4: Episode I* (\`NPEB00153\`): the PSN \`.pkg\` and its \`.rap\` licence. No other edition works.

[Download the package of your system](/download), then follow its part below.

## Windows

1. Run the installer. It installs for your user only. With the portable ZIP, extract it to a folder instead.
2. Open **Sonic 4 Recompiled** from the Start menu, or \`Sonic4RecompLauncher.exe\` in the folder.
3. If Windows says a DLL is missing, install the [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## Linux

- **AppImage:** make it executable with \`chmod +x\` and open it.
- **Debian, Ubuntu, Mint:** \`sudo apt install ./file.deb\`
- **Fedora:** \`sudo dnf install ./file.rpm\`. Use this one on Fedora: it brings SPIRV-Cross, which the system does not have.
- **Portable:** extract the \`tar.gz\` and run \`Sonic4RecompLauncher\`.

## Android

Open the APK on the device and allow the installation when Android asks. Newer versions go over the old one.

## Nintendo Switch

This is homebrew. Your console must already run it; this project does not cover that part.

1. Copy the \`switch\` folder of the ZIP to the root of the SD card.
2. Copy your \`.pkg\` and \`.rap\` to any folder of the card.
3. Hold **R** while opening any installed game to enter the Homebrew Menu with full memory. The Album does not give enough.
4. Open **Sonic 4 Launcher**.

## Import the game

1. In the launcher, choose a ZIP with the PKG and the RAP, or the two files one by one.
2. Stay online for the first import. The launcher downloads public files of the RPCS3 project that are needed to read the package. Later imports work without a connection.
3. When it finishes, press **Play**.

On Windows, Linux and Android the launcher can then measure your device and choose the graphics.

## Where your data is

| System | Folder |
|---|---|
| Windows | \`%LOCALAPPDATA%\\Sonic4Recomp\` |
| Linux | \`~/.local/share/Sonic4Recomp\` |
| Android | the app's private storage |
| Switch | \`/switch/Sonic4Recompiled/game\` |

On Windows and Linux, uninstalling the program keeps this folder. On Android, uninstalling the app deletes its data.` },
    { slug: "update", title: "Update", description: "Update from the launcher or by hand, without losing your saves.", body: `
The launcher looks for new releases on GitHub, downloads the package of the format you use and checks it before installing. Settings, saves and the imported game are not part of the package, so they stay.

## By format

| Format | What happens |
|---|---|
| Windows installer | The launcher closes and starts the new installer. |
| Windows ZIP, Linux tar.gz | The files are replaced and the launcher opens again. |
| AppImage | The file is replaced. |
| .deb and .rpm | Your system asks for authorization. |
| Android | Android asks you to confirm the new APK. |
| Switch | The files are replaced. Open the launcher again. |

## Coming from 1.0.0

The Windows ZIP, the Linux tar.gz and the Switch version of 1.0.0 cannot update by themselves. Do it by hand once: extract the new package, or copy the new \`switch\` folder over the old one.

## Pre-releases

The launcher offers stable versions only. Experimental ones can be turned on in its Settings.

## With RecompLauncher

When the game is started from RecompLauncher, updates come from there.` },
    { slug: "controls", title: "Controls and moves", description: "Keyboard, controllers, touch, Drop Dash and Peel Out.", body: `
## Moves

The names are those of the PlayStation 3 controller. The game shows the icons of the controller you hold.

| Move | Command |
|---|---|
| Jump | Cross or Circle |
| Homing attack | jump, then Cross again |
| Spin Dash | hold Down and press Cross, then let go of Down |
| Drop Dash | jump, then hold Square until Sonic lands |
| Peel Out | hold Up and press Cross, then let go of Up |
| Super Sonic | Triangle in the air, with the seven emeralds and 50 rings |

On an Xbox controller Cross is A and Square is X.

## Keyboard

| Key | Button |
|---|---|
| Arrows | D-pad |
| Z | Cross |
| X | Circle |
| A | Square |
| S | Triangle |
| Q, W | L1, R1 |
| Enter | Start |
| Tab | Select |
| Esc | quick menu |

## Drop Dash and Peel Out

Both are on by default and neither was in the original game. In the launcher's Gameplay page, **Original Game** turns them off. The same options are in the game, under Help & Options, *Recomp Options*. Drop Dash can also use Cross.

Results made with either of them on do not enter the online rankings.

## Motion controls

The Special Stage has the motion controls of the original: tilt to turn the maze, pull up quickly to jump. They are off by default. Turn them on in the game, in Help & Options, Settings, *Special Stage controls*.

They use the Joy-Con and the Pro Controller on Switch, the phone's own sensors or a controller on Android, and controllers with sensors on Windows and Linux. So far they were tested by hand only on a Switch with the Joy-Con attached and on a phone.

## Quick menu

It opens during the game, pauses the stage, and has the performance panel and the way back to the launcher.

| System | How to open |
|---|---|
| Windows, Linux | Esc, or Start and Select together |
| Android | MENU on the screen, Back, or Start and Select together |
| Switch | + and − together, or MENU on the screen |

## Settings

Remapping, dead zone, sensitivity and vibration are in the launcher. Android and Switch also have touch buttons with an editor for their place and size.` },
    { slug: "online", title: "Account and online", description: "What an account does, who sees what, and how results are ranked.", body: `
An account is optional. Without one, or without a connection, the game works as usual. The server belongs to this project. It is not PSN and does not use PSN accounts.

## What it gives you

- Your progress on all your devices. When two saves differ, you choose, and a copy of the other is kept.
- Your achievements in one place.
- The game's own Leaderboards menu.
- Reviews and comments, in the launcher and [on this site](/community).
- Friends, on this site, in the launcher and in the game.

## Create an account

[Create it here](/register) or in the launcher. It is the same account. Then confirm your e-mail with the code we send: friend requests, reviews, comments and ranked results need it.

## More than one player

On Windows, Linux and Android a device can keep several accounts, each with its own save and achievements. On Switch, each user of the console has their own.

## Friends

A player becomes your friend after accepting your request. You need their exact user name. Friends can see that you are online, the act you are in, for how long, and when you last played. You can turn off each one, or all, in [your account](/account#friends).

## Rankings

- Results are sent while you play signed in. Those made offline wait on the device.
- Results made with Drop Dash or Peel Out on are not ranked.
- They come from each player's device, so they cannot be fully proven. Unusual ones wait for a moderator.

## What is sent

What you see in your profile, your save when sync is on, and your results. Game files, licences and keys are never sent. See [privacy](/privacy).` },
    { slug: "troubleshooting", title: "Troubleshooting", description: "Known problems and what to do about them.", body: `
## The import fails

- The files must be from the EU edition, \`NPEB00153\`, and the \`.rap\` must belong to that \`.pkg\`.
- The first import needs an internet connection.

## Windows says a DLL is missing

Install the [Visual C++ Redistributable x64](https://aka.ms/vs/17/release/vc_redist.x64.exe).

## The game does not start on Linux

Run \`check-deps.sh\`, in the folder of the \`tar.gz\`. It lists what is missing. On Fedora use the \`.rpm\`.

## Black screen on Android

Versions before 1.1.0 can stay black on some phones, seen on a recent Adreno graphics chip. Version 1.1.0 has the fix.

## The game runs slowly

- Run the automatic graphics again in the launcher, or choose a lower resolution.
- Cheaper phones stay below 60 FPS. The speed of the game does not change with the frame rate.

## The Switch version closes or does not open

Open the Homebrew Menu by holding **R** while starting a game, not from the Album. Only the first model (V1) was tested.

## "Update failed"

The Windows ZIP, the Linux tar.gz and the Switch version of 1.0.0 need [one update by hand](/docs/update).

## Android refuses the new version

The new APK must have the same signature as the installed one. Use only the files of [this project's releases](/download).

## Still stuck?

[Open an issue](${REPO_URL}/issues) with your device, your version and what you did. Please do not attach game files or keys. You can also ask on [Discord](${DISCORD_URL}).` },
    { slug: "faq", title: "Frequently asked questions", description: "Short answers about the game, the files and the project.", body: `
## Is it an emulator?

No. The game's code was translated to C and C++ ahead of time and compiled for each system. Nothing is translated while you play.

## Does it include the game?

No. You need your own legal copy: the \`.pkg\` and the \`.rap\` of the EU edition.

## Is it free?

Yes. The project's code is open under the MIT licence.

## Is it official?

No. It is a fan project, not connected to SEGA, Sonic Team or Sony.

## Which languages does it have?

Sixteen, in the launcher and in the game. The translations the original did not have were not reviewed by native speakers.

## Do I need an account?

No. It is only for sync, rankings, friends and the community.

## Is my save lost when I update?

No. Saves and settings are kept apart from the program.

## Does it run on an iPhone or a Mac?

No. There are versions for Windows, Linux, Android and Nintendo Switch.

## Is there a version for Android phones with 32 bits?

No. It needs a 64-bit ARM processor, Android 10 and Vulkan.

## Can I help?

Yes. [Pull requests and issues](${REPO_URL}) are welcome, and so are reviews of the translations.` },
    { slug: "technical", title: "Technical documents", description: "Where to read about the runtimes, the renderer, the build and the server.", body: `
These documents live in the repository, in English.

## The game

- [How to build](${doc("BUILDING.md")})
- [What was tested, and what was not](${doc("DEVELOPMENT_STATUS.md")})
- [Frame timing](${doc("docs/FRAME_TIMING.md")}): how game speed was separated from the frame rate
- [60 FPS through a full level](${doc("docs/PERFORMANCE_60FPS_FULL_LEVEL.md")})
- [Recomp Options](${doc("docs/RECOMP_OPTIONS.md")}): the settings screen inside the game
- [The files the import needs](${doc("docs/KEYS.md")}) and why
- [Third-party notices](${doc("THIRD_PARTY_NOTICES.md")})

## The rest

- [Online server](${SERVER_REPO_URL}), in Rust
- [ps3recomp](${PS3RECOMP_URL}), the toolkit the runtime grew from` },
  ],
  legal: { title: "Legal notice", description: "Sonic 4 Episode I Recompiled is an independent fan project. Ownership, licences and contact.", body: `
## An independent project

Sonic 4 Episode I Recompiled is made by a fan. It is not affiliated with, authorised, sponsored or endorsed by SEGA, Sonic Team, Sony Interactive Entertainment or Nintendo.

## Names and art

*Sonic the Hedgehog* and *SEGA* are trademarks of SEGA Corporation. *PlayStation* and *PS3* are trademarks of Sony Interactive Entertainment. *Nintendo Switch* is a trademark of Nintendo. Other names belong to their owners.

The game, its characters, music and art belong to SEGA. Videos and pictures on this site were recorded from the project and are shown only to present it.

## What is distributed

The packages contain no game files, licences or PlayStation 3 keys. To play, each person uses their own legal copy.

## Licences

The code written for the project is under the [MIT licence](${doc("LICENSE")}). Other components keep [their own licences](${doc("THIRD_PARTY_NOTICES.md")}). The fonts of this site, Kanit, Exo 2 and Inter, are under the SIL Open Font License.

## Platform icons

Tux, the Linux mascot, was created by Larry Ewing (lewing@isc.tamu.edu) with The GIMP. The Android robot is reproduced from work created and shared by Google and used according to terms described in the [Creative Commons 3.0 Attribution License](https://creativecommons.org/licenses/by/3.0/). The Windows and Nintendo Switch icons were drawn for this site and are not the logos of those brands.

## Rights holders

If something here concerns your rights, [open an issue](${REPO_URL}/issues).` },
  privacy: { title: "Privacy", description: "What this site and the online server keep about you, for how long, and how to delete it.", body: `
## Visiting the site

There are no ads, no analytics and no third-party scripts. The release list comes from GitHub, but it is this site's server that asks for it, not your browser. A download goes straight to GitHub.

## Cookies

Choosing a language in the menu saves the choice. Signing in sets four more, all needed for the session. Until then there are none.

| Cookie | What it is |
|---|---|
| \`s4_lang\` | the language you chose, for one year |
| \`s4_access\` | your session, for 15 minutes |
| \`s4_refresh\` | renews the session, for up to 60 days |
| \`s4_device\` | a random number for this browser, so signing in again does not add another device |
| \`s4_signed_in\` | tells the page that there is a session |

Scripts can read only the last one. Signing out deletes the session, not the language or the device number.

## Your account

The account belongs to the project's online server and is the same one used by the launcher and the game. This site has no database of its own.

| Kept | For how long |
|---|---|
| User name, e-mail, a protected form of the password (Argon2id) | until you delete the account |
| Devices linked | until removed |
| Sign-ins, without the IP address | 90 days |
| Synced saves | the last 50, until you delete them |
| Achievements, results, reviews | until you delete them or the account |
| What you are playing now | only the present moment, with no history |
| Problem reports sent from the launcher | 180 days |

Your e-mail is never shown to other players. What friends and other players see is chosen in [your account](/account#settings).

## Delete everything

In [My account, Settings](/account#settings), *Delete my account* erases the account and what belongs to it. Replies written by other people under your comments stay, without your name or text. Records of moderation and of account events are kept. Saves on your devices are not touched.` },
};
export default en;
