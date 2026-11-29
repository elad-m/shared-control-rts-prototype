# Shared Control RTS Prototype

## Status

This is an unofficial, experimental modification of the GPL-covered engine
source. Version 0.3.0 has been tested in two-player LAN matches with allied
human armies and an AI opponent. Internet play is the next milestone and has
not yet been verified.

With shared control enabled, allied human players can:

- select and move each other's units;
- issue Stop, Guard, Attack Move, and ordinary attack orders;
- command mixed selections containing units from multiple allied armies;
- issue simultaneous orders to the same allied units;
- see allied Guard and special-power targeting radii;
- see rally-point markers and paths for allied production buildings;
- use allied production, construction, garrison, upgrade, and cancellation
  controls, with costs charged to the object's owner;
- recall allied units through control groups; and
- see and use allied General Powers and superweapon shortcuts, separated and
  outlined with their owner's color.

Hold **Z** while giving a move order to make tracked and wheeled vehicles drive
there in reverse. The cursor changes to two arrows in a line while Z is held.
This works with or without shared control.

Press **Y**, then click, for an **artillery slayer** order: the units attack-move
there but only stop to destroy enemy artillery near the route, then drive back
in reverse to where the order was given. Press Y again to cancel. See
[CHANGELOG.md](CHANGELOG.md) for what counts as artillery and for what each
release adds.

Both orders also have buttons next to Attack Move on the unit's command bar
(Reverse Move only for ground vehicles). Two more orders are buttons only: **Run
Over** makes vehicles swerve at nearby enemies they can crush, and **Repair and
Return** sends units to get fixed and brings them back. When the bar is full, a
More button opens a second page with them.

Players can transfer $500, $1,000, or $5,000 from their own wallet to an
active ally through the Diplomacy screen.

The host can turn **Allow Mixed Allied Garrisons** on or off before a
match. When enabled, allied infantry can share transports and garrisoned
buildings, mixed occupants remain inside and can fire normally, and a
higher-ranked allied pilot can promote a vehicle. The option is enabled by
default and the normal ownership restrictions remain in force when it is off.

Allied satellite scans and Strategy Center intelligence reveal their results
to the alliance. General Powers purchasing has been verified through rank 5,
and multi-unit USA drone purchases have been verified.

The prototype preserves each unit's original owner. It does not merge armies,
resources, general points, production, defeat states, or player colors.

Enemy units remain viewable but cannot be commanded. Production ordered through
an allied building is paid for by that building's owner, and the completed unit
belongs to that owner.

To play the ShockWave mod on this build, follow [SHOCKWAVE.md](SHOCKWAVE.md).
To play Zero Hour Escalated, follow [ESCALATED.md](ESCALATED.md).
Both setups are experimental.

## Requirements

- Windows 8.1 or newer;
- a legitimate local installation of the original game and expansion;
- for the currently verified workflow, a private LAN where all players can
  already see and join the same match; and
- the exact same shared-control executable on every participating computer.

This repository and its release archives intentionally exclude retail `.big`
archives, product keys, cracks, third-party patch files, videos, audio, models,
textures, and proprietary runtime DLLs.

## Running a binary release

1. Install the original game and expansion normally.
2. Extract the shared-control release into a new empty folder.
3. Double-click `Launch Shared Control.cmd`.
4. If automatic installation detection fails, open PowerShell in the extracted
   folder and run:

   ```powershell
   .\run-zero-hour-lan-client.ps1 `
     -GameDirectory "C:\Path\To\Your\Installed\Game" `
     -UseCleanDataProjection `
     -SharedControl
   ```

The launcher refers to the player's own installed assets. It creates local
junctions and hard links inside the extracted test folder; it does not modify
or redistribute the official installation.

Every player must launch with `-sharedControl`. In the LAN lobby, place the
human players on the same team. Players on opposing teams must remain
uncontrollable.

## Known limitations

- Recalling a control group selects allied units and allows commands, but the
  group number is not drawn above units owned by another player.
- A shared wallet and building ownership transfer are intentionally not
  implemented. Direct money transfer is available instead.
- Internet play through C&C:Online has not yet been verified. Version 0.3.0
  should be treated as a LAN-tested release.

Enemy units remain uncontrollable.

## Internet-play milestone

The shared-control rules operate in the synchronized game-command layer rather
than in the LAN discovery code. The Online lobby also advertises executable and
INI CRC values, so every participant must use the exact same build, game data,
and `-sharedControl` option. Do not mix this prototype with an ordinary retail
client.

The next development stage is to validate version 0.3.0 in a private
C&C:Online room using the current GenTool/C&C:Online setup. That work includes
checking that the release launcher loads the required integration, that two
matching clients can see and join the room, and that a complete match remains
synchronized. Online support will not be claimed until those checks pass.

## Building from source

The normal upstream build instructions remain in [README.md](README.md). The
tested Windows 8.1-compatible build used Visual Studio 2019's v142 compiler,
Windows SDK 10.0.19041, and:

```cmd
scripts\build-zero-hour-win81.cmd
```

The resulting executable is:

```text
build\win32-vs2019\GeneralsMD\Release\generalszh.exe
```

## Creating a source-matched release archive

After building the exact Git revision that will be tagged, run:

```powershell
.\scripts\package-shared-control-release.ps1 -Version prototype-0.3.0
```

The archive contains the executable, launcher, license, and this guide. Publish
the Git tag/source archive alongside the binary archive so recipients can
obtain the complete corresponding source for that exact executable.

## License and origin

Electronic Arts released the engine source under GNU GPL version 3 with
additional terms. Those terms are preserved verbatim in [LICENSE.md](LICENSE.md).
This modified version is clearly identified as modified and is provided without
warranty.

The modification is based on the community-maintained
`TheSuperHackers/GeneralsGameCode` project. It is unaffiliated with and not
endorsed or supported by Electronic Arts or the upstream maintainers.
