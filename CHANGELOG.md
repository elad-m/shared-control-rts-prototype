# Shared Control releases

What each release adds. One zip plays plain Zero Hour, ShockWave 1.201 and
Zero Hour Escalated 7.1.2. Every player must use the same release; the window
title shows which one is running. Downloads:
<https://github.com/elad-m/shared-control-rts-prototype/releases>

Setup guides: [SHOCKWAVE.md](SHOCKWAVE.md), [ESCALATED.md](ESCALATED.md),
[SHARED_CONTROL.md](SHARED_CONTROL.md).

## 0.11.0

- **Hotkey letters**: every command bar button shows the key that presses it,
  in its bottom-left corner. Our own buttons too: **Y** Artillery Slayer,
  **Z** Reverse Move, and an up arrow (Shift) before **R** for Run Over and
  **G** for Hold Ground. The letter is grey while the button cannot be used.
  Buttons without a working key show nothing.
- The window title reads **Shared Control 0.11.0**.

## 0.10.0

- **Hold Ground**: press **Shift+G** or its button (the first extra button),
  then click a spot on the map or radar. The units drive there and hold it:
  they never chase whoever shoots at them or a friend, but still fire at
  anything in range. While you pick the spot, a white circle with red flags
  shows their weapon range. Holding units show a small flag left of their
  health bar, to you and your allies. Any other order ends it, Repair and
  Return included; pressing the button or Shift+G again cancels the pick.
- **Pilots** shot down in the air now also run to a vehicle or the Command
  Center once they land. Before, they stood where their parachute came down.
- The window title reads **Shared Control 0.10.0**.

## 0.9.1

- **Shift+R** starts Run Over, like its button; pressing it again cancels.
  Plain R stays the command bar key it always was.
- **Run Over** no longer swerves at enemies that blow up when run over
  (Terrorists, and Demolitions soldiers after Suicide Bomb).
- **Run Over**: slow heavy tanks (the Overlord) no longer give up just short
  of heroes; a swerve lasts long enough for the tank to drive over them.
- **Repair and Return**: units fixed at a War Factory, Arms Dealer or
  Barracks now drive back home. Before, they stopped at the door.
- The window title reads **Shared Control 0.9.1**.

## 0.9.0

- **Run Over** button on ground vehicles that can crush, dozers and supply
  trucks included: a move on which they swerve at nearby enemy soldiers and
  any vehicles they can crush, then rejoin their path. Stop or any new order
  ends it.
- **Repair and Return** button for vehicles, infantry and helicopters: the
  unit gets fixed the fastest way (in place, at a repair point or by a unit
  that repairs, allies' included), then goes back to where the order was
  given. Any new order cancels it.
- **Artillery slayer**: slayers drive only until their gun reaches the
  ordered spot and you can see it. If no enemy artillery is left there, they
  back up home. They no longer follow artillery that drives away out of
  range.
- The Artillery Slayer button has a red frame, like Run Over.
- The window title reads **Shared Control 0.9.0**.

## 0.8.1

- **General Powers tabs**: a grey **All** tab comes first and is selected by
  default; it shows everyone's powers as the game normally does. The player
  tabs (now one letter each; hover for the full name) narrow the column to
  one player. After you use an ally's power from that ally's tab, the
  column goes back to All.
- **Artillery slayer**: artillery units on a slayer order now fire from as
  far as they can instead of driving in to their minimum range. Tanks and
  other vehicles still close in while firing.
- The window title reads **Shared Control 0.8.1**.

## 0.8.0

- **Command bar buttons** for Artillery Slayer and Reverse Move, next to
  Attack Move on every unit that has it (Reverse Move only for ground
  vehicles). They work like Y and Z: click the button, then the ground or
  the minimap; click it again to cancel. Groups of mixed units get them too.
- **More / Back page** when a unit's command bar is full (for example an
  upgraded Humvee). ShockWave uses its own One Down / One Up buttons for it.
- Artillery slayers now really drive back home in reverse once they reach
  the destination (in 0.7.0 they stayed there), and they keep closing in on
  the artillery while firing instead of stopping at the edge of their range.
- A slayer order given on the minimap stays a slayer order.
- The window title reads **Shared Control 0.8.0**.

## 0.7.0

- **Artillery slayer** (Zero Hour, ShockWave, Escalated). Select units, press
  **Y**, then click a destination. The cursor turns red and black. The units
  attack-move there but only stop to destroy enemy artillery seen near the
  route; other enemies don't stop them. They give up a chase that takes them
  more than twice their sight range away. When the move ends, they drive back
  in reverse to where the order was given. Any new order cancels the return.
  Press Y again before clicking to cancel.
  - Artillery means an enemy vehicle whose main weapon has a minimum range of
    50 or more, or a range of 250 or more. Soldiers never count. The Mobile
    Anti-Tank Guns and the Tank General's ECM Tank don't count either.
- The window title reads **Shared Control 0.7.0**.

## 0.6.0

- **General Powers tabs**: coloured tabs above the General Powers shortcut
  column, one per player who has powers. Click a tab to see and fire that
  player's powers; the column snaps back to yours after you use an ally's
  power. An amber dot marks a tab with a power ready.

## 0.5.0

- **Pilot auto-return** (Zero Hour): an ejected pilot runs to the nearest
  vehicle it may enter, or else to its owner's Command Center. Any order
  cancels it.
- **Zero Hour Escalated support**: `setup-escalated.ps1` prepares your own
  Escalated download and adds fixes (power plants on R for Israel and
  Ukraine; skirmish AI for Russia, North Korea, Baath and Ukraine builds
  bases and armies).

## Earlier

Shared control itself (commanding allied units, production, garrisons,
General Powers, money transfers), reverse move on **Z**, and ShockWave
support. See [SHARED_CONTROL.md](SHARED_CONTROL.md) for the full list.
