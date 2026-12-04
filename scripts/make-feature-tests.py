"""Writes a feature test folder: arena.map (a flat, empty arena) and cases.txt (the scenarios).
usage: make-feature-tests.py <output folder> [hold | pilot | reverse | repair | runover | slayer | sweep | all]
  hold (the default): Hold Ground;  pilot: ejected pilots;  reverse: reverse move;  repair: Repair and Return
  runover: the run-over scenarios a player watches, and the two to play
  slayer: the artillery slayer scenarios;  sweep: every vehicle with Run Over, unattended;  all: everything

Run it with a build from build-feature-tests.cmd:  generalszh.exe -featureTest <output folder>
Few units, many scenarios: the rules under test work from weapon data, not from unit names. The unit names
and the distances are ShockWave's."""
import os
import struct
import sys

# ---- the arena ----

WIDTH, HEIGHT, BORDER = 280, 140, 20          # cells of 10 units, border included
HEIGHT_BYTE = 16
TEXTURE = 'AsphaltType1'
TOC = {}


def label(name):
    return TOC.setdefault(name, len(TOC) + 1)


def chunk(name, version, data):
    return struct.pack('<IHi', label(name), version, len(data)) + data


def text(value):
    return struct.pack('<H', len(value)) + value.encode('latin-1')


def dictionary(values):
    out = struct.pack('<H', len(values))
    for key, value in values:
        kind = 0 if isinstance(value, bool) else 1 if isinstance(value, int) else 4 if isinstance(value, WideText) else 3
        out += struct.pack('<i', label(key) << 8 | kind)
        if kind == 0:
            out += struct.pack('<b', value)
        elif kind == 1:
            out += struct.pack('<i', value)
        elif kind == 3:
            out += text(value)
        else:
            out += struct.pack('<H', len(value)) + value.encode('utf-16-le')
    return out


class WideText(str):
    pass


def arena():
    cells = WIDTH * HEIGHT
    height = struct.pack('<iiiiiii', WIDTH, HEIGHT, BORDER, 1, WIDTH - 2 * BORDER, HEIGHT - 2 * BORDER, cells)
    height += bytes([HEIGHT_BYTE]) * cells

    tiles = b''.join(struct.pack('<h', (x & 1) | (y & 1) << 1) for y in range(HEIGHT) for x in range(WIDTH))
    blend = struct.pack('<i', cells) + tiles + b'\0\0' * cells * 3
    blend += b'\0' * (HEIGHT * ((WIDTH + 7) // 8))
    blend += struct.pack('<iii', 1, 1, 1)                                   # tiles, blends, cliffs
    blend += struct.pack('<iiiii', 1, 0, 1, 1, 0) + text(TEXTURE)           # one texture class of one tile
    blend += struct.pack('<ii', 0, 0)                                       # no edge textures

    def side(name, faction, human, enemy, color, allies=''):
        return dictionary([
            ('playerName', name), ('playerIsHuman', human), ('playerDisplayName', WideText(name)),
            ('playerFaction', faction), ('playerAllies', allies), ('playerEnemies', enemy), ('playerColor', color),
        ]) + struct.pack('<i', 0)

    def team(name, owner):
        return dictionary([('teamName', name), ('teamOwner', owner), ('teamIsSingleton', True)])

    sides = struct.pack('<i', 4)
    sides += side('', '', False, '', -1)
    sides += side('ThePlayer', 'FactionAmerica', True, 'EnemyArmy', 0x2060E0 - 0x1000000, 'Friends')
    sides += side('EnemyArmy', 'FactionGLA', False, 'ThePlayer Friends', 0xE03020 - 0x1000000)
    sides += side('Friends', 'FactionAmerica', False, 'EnemyArmy', 0x30C060 - 0x1000000, 'ThePlayer')
    sides += struct.pack('<i', 4)
    sides += team('team', '') + team('teamThePlayer', 'ThePlayer') + team('teamEnemyArmy', 'EnemyArmy') + team('teamFriends', 'Friends')
    sides += chunk('PlayerScriptsList', 1, b''.join(chunk('ScriptList', 1, b'') for _ in range(4)))

    waypoint = struct.pack('<ffffi', 900.0, 500.0, 0.0, 0.0, 0) + text('*Waypoints/Waypoint')
    waypoint += dictionary([('waypointID', 1), ('waypointName', 'InitialCameraPosition'), ('originalOwner', 'team')])

    light = struct.pack('<i', 2)                                            # afternoon
    sun = struct.pack('<9f', .45, .45, .45, .75, .72, .65, -.6, .5, -.8)
    none = struct.pack('<9f', 0, 0, 0, 0, 0, 0, 0, 0, -1)
    light += (sun * 2 + none * 4) * 4

    body = chunk('HeightMapData', 4, height)
    body += chunk('BlendTileData', 8, blend)
    body += chunk('WorldInfo', 1, dictionary([('weather', 0)]))
    body += chunk('SidesList', 2, sides)
    body += chunk('ObjectsList', 3, chunk('Object', 3, waypoint))
    body += chunk('PolygonTriggers', 4, struct.pack('<i', 0))
    body += chunk('GlobalLighting', 3, light)
    body += chunk('WaypointsList', 1, struct.pack('<i', 0))

    table = b'CkMp' + struct.pack('<i', len(TOC))
    for name, number in TOC.items():
        table += struct.pack('<B', len(name)) + name.encode('latin-1') + struct.pack('<I', number)
    return table + body


# ---- the scenarios ----

HOWITZER = 'Armor_ArmericaVehicleHowitzer'     # range 380, cannot fire within 150; sees 300
NUKE = 'ChinaVehicleNukeLauncher'              # range 450, has to deploy
TANK = 'Armor_AmericaTankCrusader'             # range 150
SCUD = 'GLAVehicleScudLauncher'
BUGGY = 'GLAVehicleRocketBuggy'                 # counts as artillery, and is fast
FOE_TANK = 'GLATankScorpion'
SOLDIER = 'GLAInfantryRebel'

SPOT, Y = 1050, 500
# Homes: the range ring starts 130 short of the red circle, so that nobody has to watch units drive.
GAP = 130
G = SPOT - 420 - GAP                            # Howitzers
N = SPOT - 510 - GAP                            # Nuke Cannons
T = SPOT - 195 - GAP                            # tanks

RING = 'Each unit drives until its own numbered ring touches the red circle, not further'
HOME = 'Everyone backs up in reverse to the white circles'


def howitzers(count, x=G):
    return [('mine', HOWITZER, x, Y + (i - (count - 1) / 2) * 60, 'artillery') for i in range(count)]


def nukes(count):
    return [('mine', NUKE, N, Y + (i - (count - 1) / 2) * 70, 'artillery') for i in range(count)]


def tank(dy=0, x=T):
    return [('mine', TANK, x, Y + dy, 'tank')]


def foe(x, dy=0, role='target', name=SCUD, to=None):
    return [('enemy', name, x, Y + dy, role) + (to or ())]


def soldiers(x, dy=-30):
    return [('enemy', SOLDIER, x, Y + dy + i * 30, 'soldier') for i in range(3)]


# title, units, expectations, spot x, options
SCENARIOS = [
    ('Nothing there - 2 Howitzers', howitzers(2),
     [RING, HOME]),
    ('Nothing there - a tank', tank(),
     [RING, HOME]),
    ('Nothing there - Howitzer and tank together', howitzers(1) + tank(120),
     [RING, HOME]),
    ('One target on the circle - 2 Howitzers', howitzers(2) + foe(SPOT),
     ['They fire as soon as the target is in range', 'After the kill they go back at once', HOME]),
    ('One target on the circle - a tank', tank() + foe(SPOT),
     ['The tank pushes in on the target while firing', 'After the kill it goes back at once', HOME]),
    ('One target on the circle - Howitzers and tank', howitzers(2) + tank(150) + foe(SPOT),
     ['The Howitzers fire from range', 'The tank keeps driving only until the target is dead or its ring touches the circle', HOME]),
    ('3 Howitzers against 2 targets', howitzers(3) + foe(SPOT - 40) + foe(SPOT - 40, 110),
     ['Nobody goes back while its own ring does not touch the circle', 'Both targets die', HOME]),
    ('3 Howitzers against 2 targets far apart', howitzers(3) + foe(SPOT, -170) + foe(SPOT, 170),
     ['Both targets die', HOME]),
    ('Targets one behind the other - Howitzer', howitzers(1) + foe(G + 470) + foe(SPOT + 100),
     ['The near target dies first', 'The Howitzer then drives on only as far as it needs to hit the second', HOME], SPOT + 100),
    ('Targets one behind the other - tank', tank() + foe(T + 250) + foe(SPOT + 60),
     ['The tank kills both, the near one first', HOME], SPOT + 60),
    ('A second target far behind the circle', howitzers(2) + foe(SPOT) + foe(SPOT + 600, 0, 'left'),
     ['Only the target on the circle is destroyed', HOME]),
    ('Target beside the path', howitzers(2) + foe(G + 380, 260),
     ['The target is shot on the way past', RING, HOME]),
    ('Target already in range', howitzers(2) + foe(G + 300),
     ['They fire without driving, then drive on until the rings touch the circle', HOME]),
    ('Target too close to fire at (inside 150)', howitzers(1) + foe(G + 110),
     ['The Howitzer backs away until it can fire', HOME], G + 250),
    ('Target drives away - Howitzers', howitzers(2) + foe(G + 400, 0, 'runner', BUGGY, (SPOT + 800, Y)),
     ['It is shot at only while it is in range', RING + ': nobody follows it', HOME]),
    ('Target drives away - a tank', tank() + foe(T + 170, 0, 'runner', BUGGY, (SPOT + 800, Y)),
     ['It is shot at only while it is in range', RING + ': the tank does not follow it', HOME]),
    ('Target drives in from the side', howitzers(2) + foe(SPOT, 200, 'runner', to=(SPOT, Y)),
     ['The target is shot if it arrives before the rings touch the circle', HOME]),
    ('Soldiers and an enemy tank along the way', howitzers(2) + soldiers(G + 200, -160) + foe(G + 250, 130, 'left', FOE_TANK) + foe(SPOT),
     ['Soldiers and tank are ignored', 'The target on the circle dies', HOME]),
    ('Grey fog over the circle, a target in it', howitzers(2) + foe(SPOT),
     ['They cannot see the target from their full range, so they drive until they do, then fire', HOME], SPOT, ['fog']),
    ('Grey fog over the circle, nothing there', howitzers(2),
     ['The rings touch the circle, but what is there cannot be seen yet: they drive on until it can', HOME], SPOT, ['fog']),
    ('Nuke Cannon (has to deploy) - one target', nukes(1) + foe(SPOT),
     ['It deploys once, in range, and fires', 'After the kill it goes back at once', HOME]),
    ('Nuke Cannon (has to deploy) - nothing there', nukes(2),
     [RING, 'It never deploys', HOME]),
    ('YOUR TURN: Howitzers and tank, one target', howitzers(2) + tank(150) + foe(SPOT),
     ['The Y key and the click do what the scenarios before did', HOME], SPOT, ['manual']),
]


# ---- run over ----

X0, X1 = 500, 840                               # start and destination of a single way (short, so a case is quick to watch)
LANES = [125, 375, 625, 875]                    # side by side ways across the 1000 high arena, apart enough not to steal soldiers
REBEL = 'GLAInfantryRebel'
CRUSADER = 'AmericaTankCrusader'
GOES = 'Every unit reaches its red circle'

# Five soldiers along a way: on it, beside it, up to 90 off (a unit looks 110 around itself).
SPREAD = [(85, 0), (140, 45), (195, -60), (255, 90), (315, 0)]
# Three soldiers beside the way, near enough to swerve at, far enough not to be hit without swerving.
BESIDE = [(85, 50), (170, -50), (255, 50)]


def crusher(name, y=Y, x=X0, to=None, role='crusher', flags=()):
    to = to or (X1, y)
    return [('mine', name, x, y, role) + tuple(to) + tuple(flags)]


def rebels(points, role, y=Y, name=REBEL, owner='enemy', flags=(), to=None):
    return [(owner, name, X0 + dx, y + dy, role) + (tuple(to) if to else ()) + tuple(flags) for dx, dy in points]


def lanes(names):
    units = []
    for name, y in zip(names, LANES):
        units += crusher(name, y) + rebels(SPREAD, 'prey', y)
    return units


def ran(text):
    return 'It swerves at the soldiers on its way and runs over ' + text


# Every vehicle that gets the Run Over button in ShockWave 1.201 (crusher level above 0, not an aircraft).
VEHICLES = [
    'AirF_AmericaVehicleDozer', 'AirF_AmericaVehicleTomahawk', 'AirForce_AmericaTankCrusader',
    'AmericaTankAvenger', 'AmericaTankCrusader', 'AmericaTankMicrowave', 'AmericaTankPaladin',
    'AmericaTankPlasmaTank', 'AmericaVehicleDozer', 'AmericaVehicleExoSuit', 'AmericaVehicleExoSuitMarine',
    'AmericaVehicleExoSuitMissileDefender', 'AmericaVehicleExoSuitPathfinder', 'AmericaVehicleExoSuitRanger',
    'AmericaVehicleHoverMRLS', 'AmericaVehicleHumvee', 'AmericaVehicleLockDownMRLS', 'AmericaVehicleMedic',
    'AmericaVehicleTomahawk', 'Armor_AmericaTankAvenger', 'Armor_AmericaTankCrusader',
    'Armor_AmericaTankDestroyer', 'Armor_AmericaTankMicrowave', 'Armor_AmericaTankPaladin',
    'Armor_AmericaVehicleDozer', 'Armor_AmericaVehicleHumvee', 'Armor_AmericaVehicleMedic',
    'Armor_AmericaVehicleSupplyTruck', 'Armor_ArmericaVehicleHowitzer', 'Chem_GLATankMarauder',
    'Chem_GLATankScorpion', 'Chem_GLAVehicleBombTruck', 'Chem_GLAVehicleQuadCannon', 'Chem_GLAVehicleRocketBuggy',
    'Chem_GLAVehicleScudLauncher', 'Chem_GLAVehicleTechnicalChassisFive', 'Chem_GLAVehicleTechnicalChassisFour',
    'Chem_GLAVehicleTechnicalChassisOne', 'Chem_GLAVehicleTechnicalChassisSix',
    'Chem_GLAVehicleTechnicalChassisThree', 'Chem_GLAVehicleTechnicalChassisTwo', 'Chem_GLAVehicleToxinTruck',
    'ChinaTankBattleMaster_Var1', 'ChinaTankBattleMaster_Var2', 'ChinaTankBattleMaster_Var3',
    'ChinaTankBattleMaster_Var4', 'ChinaTankDragon', 'ChinaTankECM', 'ChinaTankGattling', 'ChinaTankOverlord',
    'ChinaVehicleBerserkMLRS', 'ChinaVehicleDozer', 'ChinaVehicleHackerVan', 'ChinaVehicleInfernoCannon',
    'ChinaVehicleListeningOutpost', 'ChinaVehicleNukeLauncher', 'ChinaVehiclePropagandaTruck',
    'ChinaVehicleSupplyTruck', 'ChinaVehicleTroopCrawler', 'Demo_GLATankMarauder', 'Demo_GLATankScorpion',
    'Demo_GLAVehicleBRDM1', 'Demo_GLAVehicleBattleBus', 'Demo_GLAVehicleBombTruck', 'Demo_GLAVehicleQuadCannon',
    'Demo_GLAVehicleRadarVan', 'Demo_GLAVehicleRocketBuggy', 'Demo_GLAVehicleScudLauncher',
    'Demo_GLAVehicleTechnicalChassisFive', 'Demo_GLAVehicleTechnicalChassisFour',
    'Demo_GLAVehicleTechnicalChassisOne', 'Demo_GLAVehicleTechnicalChassisSix',
    'Demo_GLAVehicleTechnicalChassisThree', 'Demo_GLAVehicleTechnicalChassisTwo', 'Demo_GLAVehicleToxinTruck',
    'GLATankCameleon', 'GLATankMarauder', 'GLATankScorpion_Var1', 'GLATankScorpion_Var2', 'GLAVehicleBattleBus',
    'GLAVehicleBombTruck', 'GLAVehicleQuadCannon', 'GLAVehicleRadarVan', 'GLAVehicleRocketBuggy',
    'GLAVehicleScudLauncher', 'GLAVehicleTechnicalChassisFive', 'GLAVehicleTechnicalChassisFour',
    'GLAVehicleTechnicalChassisOne', 'GLAVehicleTechnicalChassisSix', 'GLAVehicleTechnicalChassisThree',
    'GLAVehicleTechnicalChassisTwo', 'GLAVehicleToxinTruck', 'Ifna_ChinaVehicleHackerVan',
    'Infa_ChinaTankGattling', 'Infa_ChinaTankOverlord', 'Infa_ChinaVehicleDozer',
    'Infa_ChinaVehicleListeningOutpost', 'Infa_ChinaVehicleNukeLauncher', 'Infa_ChinaVehicleTroopCrawler',
    'Lazr_AmericaTankAvenger', 'Lazr_AmericaTankCrusader', 'Lazr_AmericaTankMicrowave', 'Lazr_AmericaTankPaladin',
    'Lazr_AmericaVehicleDozer', 'Lazr_AmericaVehicleHumvee', 'Lazr_AmericaVehicleMedic',
    'Lazr_AmericaVehicleTomahawk', 'Nuke_ChinaTankBattleMaster', 'Nuke_ChinaTankDevastator',
    'Nuke_ChinaTankDragon', 'Nuke_ChinaTankGattling', 'Nuke_ChinaTankOverlord', 'Nuke_ChinaVehicleDozer',
    'Nuke_ChinaVehicleHackerVan', 'Nuke_ChinaVehicleInfernoCannon', 'Nuke_ChinaVehicleListeningOutpost',
    'Nuke_ChinaVehicleNukeLauncher', 'Nuke_ChinaVehicleTroopCrawler', 'Salv_GLATankMarauder', 'Salv_GLATankT28',
    'Salv_GLATankT64', 'Salv_GLATankT72', 'Salv_GLATankT80', 'Salv_GLAVehicleCombatBike', 'Salv_GLAVehicleGadfly',
    'Salv_GLAVehicleLatrunArtillery', 'Salv_GLAVehicleQuadTank', 'Salv_GLAVehicleRadarVan',
    'Salv_GLAVehicleScrapCar', 'Salv_GLAVehicleScudLauncher', 'Salv_GLAVehicleTechnical',
    'Salv_GLAVehicleToxinTruck', 'Slth_GLATankScorpion', 'Slth_GLAVehicleQuadCannon', 'Slth_GLAVehicleRadarVan',
    'Slth_GLAVehicleScudLauncher', 'Slth_GLAVehicleTechnical_Var1', 'Slth_GLAVehicleTechnical_Var2',
    'Slth_GLAVehicleTechnical_Var3', 'Slth_GLAVehicleTechnical_Var4', 'Slth_GLAVehicleTechnical_Var5',
    'Slth_GLAVehicleTechnical_Var6', 'Slth_GLAVehicleToxinTruck', 'Slth_MobileSupplyStash',
    'Spec_ChinaTankBattleMaster', 'Spec_ChinaTankDragon', 'Spec_ChinaTankGattling', 'Spec_ChinaVehicleDozer',
    'Spec_ChinaVehicleGrinderCannon', 'Spec_ChinaVehicleInfernoCannon', 'Spec_ChinaVehicleListeningOutpost',
    'Spec_ChinaVehicleNukeLauncher', 'Spec_ChinaVehicleSeismicTank', 'Spec_ChinaVehicleTroopCrawler',
    'SupW_AmericaTankAvenger', 'SupW_AmericaTankCrusader', 'SupW_AmericaTankMicrowave',
    'SupW_AmericaTankShatterer', 'SupW_AmericaVehicleDozer', 'SupW_AmericaVehicleHumvee',
    'SupW_AmericaVehicleMedic', 'SupW_AmericaVehicleTomahawk', 'Tank_ChinaReaperTank_Real',
    'Tank_ChinaTankBattleMaster', 'Tank_ChinaTankDragon', 'Tank_ChinaTankECM', 'Tank_ChinaTankEmperor',
    'Tank_ChinaTankGattling', 'Tank_ChinaTankWarMaster', 'Tank_ChinaVehicleDozer', 'Tank_ChinaVehicleSupplyTruck',
    'Tank_ChinaVehicleTroopCrawler',
]

HEROES = ['AmericaInfantryColonelBurton', 'GLAInfantryJarmenKell', 'ChinaInfantryBlackLotus']


def heroes(role, y):
    # Heroes hide when they stand still; a Sentry Drone of mine (it gets no order) finds them.
    units = [('enemy', name, X0 + 100 + 55 * i, y + (25 if i % 2 else -25), role) for i, name in enumerate(HEROES)]
    units += [('enemy', 'GLAVehicleTechnicalChassisOne', X0 + 280, y, role)]
    units += [('mine', 'AmericaVehicleSentryDrone', X0 + 155, y + 110, 'helper')]
    return units


WATCHED = [
    dict(title='A line of soldiers on the way', units=crusher(CRUSADER) + rebels([(85, 0), (135, 0), (185, 0), (235, 0), (285, 0)], 'victim'),
         expect=[ran('all five'), GOES]),
    dict(title='A tight clump', units=crusher(CRUSADER) + rebels([(170 + dx, dy) for dx in (-25, 0, 25) for dy in (-20, 20)], 'victim'),
         expect=[ran('all six'), GOES]),
    dict(title='Soldiers on both sides', units=crusher(CRUSADER) + rebels([(70 + 50 * i, 45 if i % 2 else -45) for i in range(6)], 'victim'),
         expect=[ran('all six, swerving left and right'), GOES]),
    dict(title='Two soldiers right beside it - Battle Bus', units=crusher('GLAVehicleBattleBus') + rebels([(10, 60), (10, -60)], 'prey'),
         expect=['It turns wide: it may run them over or give up on them', 'It does not go round and round: it gets there within 25 s', GOES], limit=25),
    dict(title='Soldiers behind it', units=crusher(CRUSADER) + rebels([(-80, 0), (-90, 50), (-90, -50)], 'safe') + rebels([(130, 0), (200, 0)], 'victim'),
         expect=['It does not turn back for the soldiers behind it (marked keep)', 'It runs over the two ahead', GOES]),
    dict(title='Soldiers running away', units=crusher(CRUSADER) + rebels([(85, 0), (110, 40)], 'prey', to=(2500, Y)),
         expect=['It chases them for at most 5 s or 170 off its way each, then goes on', GOES]),
    dict(title='Soldiers crossing the way', units=crusher(CRUSADER) + rebels([(100, -200), (170, -200), (240, -200)], 'prey', to=(X0 + 170, Y + 400)),
         expect=['It swerves at the ones that come near its way', GOES]),
    dict(title='Seismic Tank - turns slowest', units=crusher('Spec_ChinaVehicleSeismicTank') + rebels(SPREAD, 'prey'),
         expect=['It turns very slowly: it may give up on some', 'It does not go round and round: it gets there within 35 s', GOES], limit=35),
    dict(title='Slowest and fastest: Overlord, Scud Launcher, Technical, Rocket Buggy',
         units=lanes(['ChinaTankOverlord', 'GLAVehicleScudLauncher', 'GLAVehicleTechnicalChassisOne', 'GLAVehicleRocketBuggy']),
         expect=['Each runs over soldiers near its own way; the slow ones may give up on the far ones', 'The fast ones do not overshoot and circle', GOES]),
    dict(title='Odd ones: Exo Suit (walks), Medic Drone (small), Scrap Car',
         units=lanes(['AmericaVehicleExoSuit', 'SupW_AmericaVehicleMedic', 'Salv_GLAVehicleScrapCar']),
         expect=['Each runs over soldiers near its own way', GOES]),
    dict(title='Nuke Cannon that is set up', units=crusher('ChinaVehicleNukeLauncher', flags=('deploy',)) + rebels(SPREAD, 'prey'),
         expect=['It sets up and fires at the ground first (8 s), then gets the Run Over order', 'It packs up, drives, and runs over soldiers near its way', GOES], delay=8),
    dict(title='Strength 3 (Overlord) against heroes and a Technical',
         units=crusher('ChinaTankOverlord', LANES[1]) + heroes('victim', LANES[1]) + crusher(CRUSADER, LANES[2]) + heroes('safe', LANES[2]),
         expect=['1 (Overlord) runs over all three heroes and the Technical', '2 (Crusader) cannot crush them and leaves them alone (marked keep)', GOES]),
    dict(title='Left alone: allies, hidden soldiers, soldiers in a bunker',
         units=crusher(CRUSADER) + rebels([(85, 30), (100, -30)], 'safe', name='AmericaInfantryRanger', owner='ally')
         + rebels([(150, 30)], 'safe', name='GLAInfantryHijacker') + rebels([(185, -30)], 'safe', name='AmericaInfantryPathfinder')
         + [('enemy', 'CivilianBunker01', X0 + 235, Y + 70, 'building')] + rebels([(235, 70), (235, 70)], 'safe', flags=('inside',))
         + rebels([(300, 0)], 'victim'),
         expect=['It leaves alone the allied Rangers, the hidden Hijacker and Pathfinder, and the soldiers in the bunker', 'It runs over the last soldier', GOES]),
    dict(title='A normal move does not swerve', units=crusher(CRUSADER) + rebels([(80 + 45 * i, 60 if i % 2 else -60) for i in range(5)], 'safe'),
         order='move', expect=['Ordered with a normal move: it drives straight past the soldiers (marked keep)', GOES]),
    dict(title='Dangerous ones: Terrorist and Angry Mob', units=crusher(CRUSADER) + rebels([(100, 50)], 'safe', name='GLAInfantryTerrorist')
         + rebels([(200, 0)], 'prey', name='GLAInfantryAngryMobNexus'),
         expect=['It does not swerve at the Terrorist beside its way (marked keep): he blows up when run over', 'It swerves at the mob', GOES]),
    dict(title='Demolitions soldiers without Suicide Bomb', units=crusher(CRUSADER) + rebels(BESIDE, 'victim', name='Demo_GLAInfantryRebel'),
         expect=['The enemy has not researched Suicide Bomb: it runs over all three', GOES]),
    dict(title='Demolitions soldiers with Suicide Bomb', upgrade='Demo_Upgrade_SuicideBomb',
         units=crusher(CRUSADER) + rebels(BESIDE, 'safe', name='Demo_GLAInfantryRebel'),
         expect=['The enemy has researched Suicide Bomb, so they blow up when killed: it leaves all three alone (marked keep)', GOES]),
    dict(title='A soldier behind a building', units=crusher(CRUSADER) + [('enemy', 'CivilianHighrise01', X0 + 170, Y + 55, 'building')] + rebels([(170, 105)], 'prey'),
         expect=['It does not get stuck against the building', GOES + ' within 30 s'], limit=30),
    dict(title='Three tanks after one soldier', units=crusher(CRUSADER, Y - 45) + crusher(CRUSADER, Y, to=(X1, Y - 45)) + crusher(CRUSADER, Y + 45, to=(X1, Y - 45))
         + rebels([(170, 0)], 'victim'),
         expect=['The soldier is run over', 'The others do not get stuck on each other', GOES]),
    dict(title='Tanks with soldiers of mine', units=crusher(CRUSADER, Y - 30) + crusher(CRUSADER, Y + 30, to=(X1, Y - 30))
         + [('mine', 'AmericaInfantryRanger', X0 - 40, Y + dy, 'infantry', X1, Y - 30) for dy in (-30, 0, 30)]
         + rebels([(100, 0), (170, 40), (235, -40)], 'prey'),
         expect=['The tanks swerve at the enemy soldiers', 'My Rangers just walk there', GOES]),
    dict(title='Stop during a swerve', units=crusher(CRUSADER) + rebels([(90, 85)], 'prey'), stop=2,
         expect=['After 2 s, as it turns toward the soldier, it is given Stop', 'It stops at once and stays short of the red circle']),
    dict(title='Soldiers standing on the destination', units=crusher(CRUSADER) + rebels([(340 + dx, dy) for dx in (-20, 20) for dy in (-20, 20)], 'prey'),
         expect=['It runs over the ones it meets on the way in and stops on the red circle', GOES]),
    dict(title='Soldiers shoot back', guns=True, units=crusher(CRUSADER) + rebels(SPREAD, 'prey', flags=('awake',)),
         expect=['The soldiers fire at it; it still swerves at them', GOES]),
    dict(title='Tank Hunters shoot back', guns=True, units=crusher(CRUSADER) + rebels(SPREAD, 'prey', name='GLAInfantryTunnelDefender', flags=('awake',)),
         expect=['The rocket soldiers fire at it; it still swerves at them', GOES]),
    dict(title='YOUR TURN: the Shift+R key', manual=True,
         units=crusher('ChinaTankGattling', Y - 40) + crusher(CRUSADER, Y + 40) + [('mine', 'AmericaInfantryRanger', X0 - 60, Y, 'infantry')]
         + rebels([(100, -30), (150, 30), (200, 0), (250, -40)], 'prey'),
         todo='press Space, then try each step; R (without Shift) replays this scenario',
         expect=['Select all three and press Shift+R: the run-over cursor shows. Shift+R again: it goes away',
                 'Shift+R once more, then click the red circle: the tanks swerve at the soldiers, the Ranger walks',
                 'Replay (R). This time let go of Shift before R: the Gattling Tank must NOT switch to Guard Air',
                 'Also try: clicking while still holding Shift, and Shift+R with only the Ranger selected (nothing happens)']),
    dict(title='YOUR TURN: free play', manual=True, guns=True, free=True,
         units=crusher(CRUSADER, Y - 60) + crusher('ChinaTankOverlord', Y) + crusher('GLAVehicleBattleBus', Y + 60) + crusher('ChinaTankGattling', Y + 120)
         + rebels([(80 + 20 * i, -150 + 37 * (i * 7 % 9)) for i in range(14)], 'prey'),
         todo='press Space, then play with Shift+R and the Run Over button as you like',
         expect=['Anything odd? Press T and write it down', 'P when you are done']),
]


def sweep():
    cases = []
    for start in range(0, len(VEHICLES), 4):
        names = VEHICLES[start:start + 4]
        cases.append(dict(title='Every vehicle %d of %d: %s' % (start // 4 + 1, (len(VEHICLES) + 3) // 4, ', '.join(names)),
                          units=lanes(names), expect=['Each runs over soldiers near its own way', GOES]))
    return cases


def runover_lines(case):
    lines = [f'case|{case["title"]}|{"manual" if case.get("manual") else "auto"}|{X1}|{Y}', 'order|' + case.get('order', 'runover')]
    for key in ('delay', 'stop', 'limit'):
        if key in case:
            lines.append(f'{key}|{case[key]}')
    if case.get('guns'):
        lines.append('guns')
    if case.get('free'):
        lines.append('free')
    if case.get('upgrade'):
        lines.append('upgrade|' + case['upgrade'])
    for unit in case['units']:
        lines.append('|'.join(f'{field:g}' if isinstance(field, float) else str(field) for field in unit))
    lines.append('do|' + case.get('todo', 'just watch - the Run Over order to the red circle is given for you')
                 + (' (guns on)' if case.get('guns') else ' (guns off: only running over kills)'))
    lines += ['expect|' + line for line in case['expect']]
    lines.append('end')
    return lines


# ---- repair and return ----

RX = 1200                                       # where the damaged units stand and have to come back to
WF, BACK = 'AmericaWarFactory', 'Every unit ends fixed, back on its white circle'
TANK, RANGER = 'AmericaTankCrusader', 'AmericaInfantryRanger'


def hurt(name, hp, via, x=RX, y=Y, then=None):
    # via: what it must pick first - a place's label, self (heals where it is) or none (does not set off)
    return [('mine', name, x, y, 'unit', 'hp:%d' % hp, 'via:' + via) + (('then:' + then,) if then else ())]


def place(name, x, y=Y, label=None, owner='mine', to=None, flags=()):
    return [(owner, name, x, y, 'place') + (tuple(to) if to else ()) + tuple(flags) + (('as:' + label,) if label else ())]


REPAIR = [
    dict(title='A tank goes to the War Factory and back', units=hurt(TANK, 40, WF) + place(WF, RX - 350),
         expect=['It drives to the War Factory, gets fixed there, and drives back', BACK]),
    dict(title='The nearer of two War Factories', units=hurt(TANK, 40, 'near') + place(WF, RX - 350, label='near') + place(WF, RX + 650, label='far'),
         look=RX + 150, expect=['It goes to the near one', BACK]),
    dict(title='Heavy damage: a Repair Drone beside it is too slow',
         units=hurt(TANK, 30, WF) + place(WF, RX - 350) + place('SupW_AmericaVehicleRepairDrone', RX + 60, Y + 60, 'Repair Drone'),
         expect=['The drone would take about a minute (6 a second); it goes to the War Factory instead', BACK]),
    dict(title='Light damage: the Repair Drone beside it',
         units=hurt(TANK, 90, 'Repair Drone') + place(WF, RX - 350) + place('SupW_AmericaVehicleRepairDrone', RX + 85, Y, 'Repair Drone'),
         expect=['It stays by the drone and is fixed in about 8 s; no trip to the War Factory', BACK]),
    dict(title='A soldier goes into the Barracks', units=hurt(RANGER, 30, 'AmericaBarracks') + place('AmericaBarracks', RX - 300),
         expect=['He walks into the Barracks, heals, walks out and back', BACK]),
    dict(title='A soldier with an Ambulance beside him',
         units=hurt(RANGER, 30, 'Ambulance') + place('AmericaBarracks', RX - 350) + place('AmericaVehicleMedic', RX + 60, Y + 50, 'Ambulance'),
         expect=['The Ambulance heals him faster than the walk to the Barracks: he stays by it', BACK]),
    dict(title='A helicopter lands at the Airfield', units=hurt('AmericaVehicleComanche', 40, 'AmericaAirfield') + place('AmericaAirfield', RX - 450),
         expect=['The Comanche flies to the Airfield, lands beside it, is fixed, and flies back', BACK]),
    dict(title='A Dozer heals itself', units=hurt('AmericaVehicleDozer', 50, 'self'),
         expect=['Nothing to drive to: it stays and heals itself (about 25 s)', 'It ends fixed where it stood']),
    dict(title='Junk Repair, Arms Dealer far away: heal in place', myupgrade='Upgrade_GLAJunkRepair',
         units=hurt('GLAVehicleTechnicalChassisOne', 85, 'self') + place('GLAArmsDealer', RX - 950),
         expect=['A little damage heals itself faster than the long drive: it stays', 'It ends fixed where it stood']),
    dict(title='Junk Repair, Arms Dealer near: drive there', myupgrade='Upgrade_GLAJunkRepair',
         units=hurt('GLAVehicleTechnicalChassisOne', 20, 'GLAArmsDealer') + place('GLAArmsDealer', RX - 300),
         expect=['Heavy damage would take over a minute to heal itself: it drives to the Arms Dealer', BACK]),
    dict(title="An ally's War Factory", units=hurt(TANK, 40, WF) + place(WF, RX - 350, owner='ally'),
         expect=["It uses the ally's War Factory (marked ally)", BACK]),
    dict(title='Nothing can fix it', units=hurt(TANK, 40, 'none'),
         expect=['No repair point, no healer, no self repair: it does not move']),
    dict(title='Not damaged', units=hurt(TANK, 100, 'none') + place(WF, RX - 350),
         expect=['Nothing to fix: it does not move']),
    dict(title='Three tanks, one War Factory',
         units=hurt(TANK, 40, WF, y=Y - 70) + hurt(TANK, 40, WF) + hurt(TANK, 40, WF, y=Y + 70) + place(WF, RX - 350),
         expect=['All three are fixed there, one after another', 'Each goes back to its own white circle']),
    dict(title='The War Factory is destroyed on the way', destroy=4,
         units=hurt(TANK, 40, 'near', then='far') + place(WF, RX - 350, label='near', flags=('doomed',)) + place(WF, RX + 650, label='far'),
         look=RX + 150, expect=['After 4 s the near War Factory is destroyed', 'It turns to the far one, is fixed there, and comes back', BACK]),
    dict(title='A Repair Drone that drives off',
         units=hurt(TANK, 80, 'Repair Drone') + place('SupW_AmericaVehicleRepairDrone', RX + 70, Y, 'Repair Drone', to=(RX + 350, Y + 200)),
         look=RX + 150, expect=['The drone drives off; the tank keeps close to it until fixed', BACK]),
    dict(title='Stop on the way', stop=3, units=hurt(TANK, 40, WF) + place(WF, RX - 350),
         expect=['After 3 s, on its way to the War Factory, it is given Stop', 'It stops at once and does not go on, or back']),
    dict(title='YOUR TURN: the button', manual=True,
         units=hurt(TANK, 40, WF, y=Y - 120) + hurt(RANGER, 30, 'AmericaBarracks', y=Y - 40)
         + hurt('AmericaVehicleComanche', 40, 'AmericaAirfield', y=Y + 40) + hurt('AmericaVehicleDozer', 50, 'self', y=Y + 120)
         + place(WF, RX - 400, Y - 250) + place('AmericaBarracks', RX - 350, Y + 30) + place('AmericaAirfield', RX - 500, Y + 300),
         look=RX - 200, todo='press Space, select all four, press the Repair and Return button',
         expect=['Each picks its own way: tank to the War Factory, Ranger into the Barracks, Comanche to the Airfield, Dozer heals itself',
                 'Each comes back to its white circle',
                 'Replay (R), press the button, then give them a move order: they forget the repair and just move']),
]


def repair_lines(case):
    lines = [f'case|{case["title"]}|{"manual" if case.get("manual") else "auto"}|{case.get("look", RX - 150)}|{Y}', 'order|repair']
    for key in ('stop', 'limit', 'destroy'):
        if key in case:
            lines.append(f'{key}|{case[key]}')
    if case.get('myupgrade'):
        lines.append('myupgrade|' + case['myupgrade'])
    for unit in case['units']:
        lines.append('|'.join(f'{field:g}' if isinstance(field, float) else str(field) for field in unit))
    lines.append('do|' + case.get('todo', 'just watch - Repair and Return is given for you'))
    lines += ['expect|' + line for line in case['expect']]
    lines.append('end')
    return lines


# ---- reverse move ----

VX = 1200                                       # where the units start, facing east (right)
HUMVEE = 'AmericaVehicleHumvee'
BACKS = 'It drives there rear first the whole way, and stops on the red circle'


def reverser(name, x=VX, y=Y, to=None, flags=()):
    return [('mine', name, x, y, 'crusher') + tuple(to) + tuple(flags)]


REVERSE = [
    dict(title='Straight back', units=reverser(TANK, to=(VX - 300, Y)), expect=[BACKS]),
    dict(title='Behind it, off to one side', units=reverser(TANK, to=(VX - 250, Y + 200)),
         expect=['It swings its rear round towards the circle and backs there', BACKS]),
    dict(title='Beside it', units=reverser(TANK, to=(VX, Y + 300)),
         expect=['It turns so its rear points at the circle, then backs there']),
    dict(title='In front of it', units=reverser(TANK, to=(VX + 300, Y)),
         expect=['It turns round on the spot, then backs to the circle - it never drives there nose first']),
    dict(title='A wheeled vehicle, straight back', units=reverser(HUMVEE, to=(VX - 300, Y)), expect=[BACKS]),
    dict(title='A wheeled vehicle, in front of it', units=reverser(HUMVEE, to=(VX + 300, Y)),
         expect=['A Humvee cannot turn on the spot: it backs round in a curve until its rear points at the circle', BACKS]),
    dict(title='Three tanks together',
         units=reverser(TANK, y=Y - 70, to=(VX - 300, Y)) + reverser(TANK, to=(VX - 300, Y)) + reverser(TANK, y=Y + 70, to=(VX - 300, Y)),
         expect=['All three back up and gather round the red circle', 'None of them turns round to drive nose first']),
    dict(title='A tank and a soldier together',
         units=reverser(TANK, y=Y - 40, to=(VX - 300, Y)) + reverser(RANGER, y=Y + 40, to=(VX - 300, Y), flags=('faces:front',)),
         expect=['The tank backs up', 'The Ranger just walks there facing forwards (soldiers do not reverse)']),
    dict(title='A building in the way', units=reverser(TANK, to=(VX - 550, Y)) + [('mine', WF, VX - 270, Y, 'helper')],
         look=VX - 270, expect=['It backs round the War Factory, rear first the whole way', 'It stops on the red circle beyond it']),
    dict(title='A long way back', units=reverser(TANK, to=(VX - 750, Y)), look=VX - 375,
         expect=['It backs the whole 750, however far it is', 'It stops on the red circle']),
    dict(title='Then an ordinary move', back=True, units=reverser(TANK, to=(VX - 300, Y)),
         expect=['It backs to the red circle', 'Then it is sent back to the white circle with a plain move: it turns round and drives there nose first']),
    dict(title='Stop on the way', stop=2, units=reverser(TANK, to=(VX - 400, Y)),
         expect=['After 2 s it is given Stop, and stops at once, short of the circle']),
    dict(title='YOUR TURN: Z and the button', manual=True,
         units=reverser(TANK, y=Y - 80, to=(VX - 300, Y)) + reverser(TANK, to=(VX - 300, Y)) + reverser(HUMVEE, y=Y + 80, to=(VX - 300, Y)),
         todo='press Space, select all three, hold Z and right-click behind them; then try the Reverse Move button',
         expect=['While Z is held the cursor shows the two-arrow reverse cursor', 'They back to where you clicked',
                 'With the button, then a click: the same', 'A right-click without Z afterwards: an ordinary move, nose first']),
]


def reverse_lines(case):
    lines = [f'case|{case["title"]}|{"manual" if case.get("manual") else "auto"}|{case.get("look", VX - 150)}|{Y}', 'order|reverse']
    if 'stop' in case:
        lines.append(f'stop|{case["stop"]}')
    if case.get('back'):
        lines.append('back')
    for unit in case['units']:
        lines.append('|'.join(f'{field:g}' if isinstance(field, float) else str(field) for field in unit))
    lines.append('do|' + case.get('todo', 'just watch - the Reverse Move order to the red circle is given for you'))
    lines += ['expect|' + line for line in case['expect']]
    lines.append('end')
    return lines


# ---- hold ground ----

HX = 1100                                       # where my units stand, facing east (right)
HUNTER = 'ChinaInfantryTankHunter'              # range 175: outshoots a Crusader (150)
DEFENDER = 'GLAInfantryTunnelDefender'          # range 175: outshoots a Ranger (110)
LURED = 'It is shot from out of its range; when the attacker runs off, it goes after it'
STAYS = 'It takes the hits and stays where it is'


def holder(name, y=Y, x=HX, flags=()):
    return [('mine', name, x, y, 'unit') + tuple(flags)]


HELI = 'AmericaVehicleComanche'                # range 200
# A Comanche shot at itself is never lured: the game chases attackers only up to 200 away (MaxRetaliationDistance),
# which is inside the Comanche's own range, so it shoots first, and a unit busy shooting does not retaliate. It is
# lured when a friend near it (120) is shot, by an attacker out of its own reach: a tank in front, the Comanche
# behind it, the Tank Hunter shooting the tank once the Comanche is up.


def heli_case(flags):
    return (holder(TANK, flags=('hit', 'free')) + holder(HELI, x=HX - 100, flags=flags)
            + attacker(HUNTER, 1, at=2, away=5.5))


def attacker(name, victim, y=Y, x=HX + 200, at=0, away=3.5, run=(HX + 700,), tough=False):
    # walks up to its own range of my unit number `victim`, shoots, and after `away` seconds runs off east;
    # tough: cannot be destroyed (a Comanche would kill it before it runs)
    return [('enemy', name, x, y, 'attacker', run[0], y, 'shoots:%d' % victim, 'at:%g' % at) + (('away:%g' % away,) if away else ())
            + (('tough',) if tough else ())]


HOLD = [
    dict(title='Not holding: lured away', units=holder(TANK, flags=('chases', 'hit', 'free')) + attacker(HUNTER, 1),
         expect=['Retaliation is on (the game option)', LURED, 'It drives back once the chase is over']),
    dict(title='Holding: stays put', units=holder(TANK, flags=('hold', 'stays', 'hit', 'holding')) + attacker(HUNTER, 1),
         steps=[(0, 'hold')], expect=['Hold Ground on its own spot at the start', STAYS, 'It does not follow the attacker when it runs off']),
    dict(title='A pair: the one holding is shot',
         units=holder(TANK, Y - 45, flags=('hold', 'stays', 'hit', 'holding')) + holder(TANK, Y + 45, flags=('chases', 'free'))
         + attacker(HUNTER, 1, Y - 45),
         steps=[(0, 'hold')], expect=['Only number 1 holds ground; the attacker shoots number 1', 'Number 1 stays',
                                     'Number 2 goes after the attacker, as a friend of the one shot']),
    dict(title='A pair: the one not holding is shot',
         units=holder(TANK, Y - 45, flags=('hold', 'stays', 'holding')) + holder(TANK, Y + 45, flags=('chases', 'hit', 'free'))
         + attacker(HUNTER, 2, Y + 45),
         steps=[(0, 'hold')], expect=['Only number 1 holds ground; the attacker shoots number 2', 'Number 2 goes after it',
                                     'Number 1 does not join in']),
    dict(title='A soldier not holding', units=holder(RANGER, flags=('chases', 'hit', 'free')) + attacker(DEFENDER, 1, x=HX + 190),
         expect=[LURED]),
    dict(title='A soldier holding', units=holder(RANGER, flags=('hold', 'stays', 'hit', 'holding')) + attacker(DEFENDER, 1, x=HX + 190),
         steps=[(0, 'hold')], expect=[STAYS]),
    dict(title='Holding still shoots what comes in range',
         units=holder(TANK, flags=('hold', 'stays', 'fires', 'holding')) + [('enemy', FOE_TANK, HX + 60, Y - 400, 'runner', HX + 60, Y + 400)],
         steps=[(0, 'hold')], watch=10,
         expect=['An enemy tank drives past close by', 'The Crusader turns its gun and fires at it, without moving']),
    dict(title='Sent to hold a spot',
         units=holder(TANK, flags=('stays', 'hit', 'holding', 'arrives')) + attacker(HUNTER, 1, x=HX - 520, at=12, away=19, run=(HX - 1000,)),
         steps=[(0.5, 'hold', HX - 300, Y)], look=HX - 300, watch=26,
         expect=['Hold Ground on a spot 300 west: it drives there', 'There it is shot at, and stays where it got to']),
    dict(title='A group sent to hold a spot',
         units=holder(TANK, Y - 70, flags=('stays', 'holding', 'arrives')) + holder(TANK, flags=('stays', 'hit', 'holding', 'arrives'))
         + holder(TANK, Y + 70, flags=('stays', 'holding', 'arrives')) + attacker(HUNTER, 2, x=HX - 520, at=12, away=19, run=(HX - 1000,)),
         steps=[(0.5, 'holdall', HX - 300, Y)], look=HX - 300, watch=26,
         expect=['All three get Hold Ground on one spot 300 west: they drive there together', 'Number 2 is shot; none of them moves']),
    dict(title='A move order ends it',
         units=holder(TANK, flags=('hold', 'chases', 'hit', 'free')) + attacker(HUNTER, 1, x=HX - 520, at=12, away=19, run=(HX - 1000,)),
         steps=[(0, 'hold'), (0.5, 'move', HX - 300, Y)], look=HX - 300, watch=26,
         expect=['It holds ground, then is sent 300 west with a plain move', 'There it is shot at and goes after the attacker']),
    dict(title='An attack order ends it',
         units=holder(TANK, flags=('hold', 'free')) + [('enemy', FOE_TANK, HX + 450, Y, 'target')],
         steps=[(0, 'hold'), (0.5, 'attack')], look=HX + 200,
         expect=['It holds ground, then is told to attack a tank 450 away: it drives there and destroys it',
                 'It no longer holds ground']),
    dict(title='Stop ends it', units=holder(TANK, flags=('hold', 'chases', 'hit', 'free')) + attacker(HUNTER, 1, at=1.5, away=5),
         steps=[(0, 'hold'), (0.5, 'stop')], expect=['Hold Ground, then Stop before the shooting starts', LURED]),
    dict(title='Guard ends it', units=holder(TANK, flags=('hold', 'free')) + attacker(HUNTER, 1, at=1.5, away=5),
         steps=[(0, 'hold'), (0.5, 'guard')], expect=['Hold Ground, then Guard where it stands', 'It no longer holds ground: it guards']),
    dict(title='Artillery Slayer (Y) ends it', units=holder(TANK, flags=('hold', 'free')),
         steps=[(0, 'hold'), (0.5, 'slayer', HX + 300, Y)], expect=['Hold Ground, then an artillery-slayer order', 'It no longer holds ground']),
    dict(title='Reverse Move (Z) ends it', units=holder(TANK, flags=('hold', 'free')),
         steps=[(0, 'hold'), (0.5, 'reverse', HX - 250, Y)], look=HX - 100, expect=['Hold Ground, then it backs up 250', 'It no longer holds ground']),
    dict(title='Run Over (Shift+R) ends it', units=holder(TANK, flags=('hold', 'free')),
         steps=[(0, 'hold'), (0.5, 'runover', HX + 300, Y)], expect=['Hold Ground, then a run-over move', 'It no longer holds ground']),
    dict(title='A Shift-click waypoint ends it', units=holder(TANK, flags=('hold', 'free')),
         steps=[(0, 'hold'), (0.5, 'waypoint', HX + 300, Y)], expect=['Hold Ground, then a Shift-click on a spot', 'It no longer holds ground']),
    dict(title='Repair and Return while holding (data only)', units=holder(TANK, flags=('hold', 'hp:40')) + place(WF, HX - 350),
         steps=[(0, 'hold'), (0.5, 'repair')], look=HX - 150, watch=20,
         expect=['Damaged, holding ground; then Repair and Return', 'It gets fixed at the War Factory and comes back',
                 'Not judged yet: the note says whether it still holds ground']),
    dict(title='A helicopter not holding', units=heli_case(('chases', 'free')),
         expect=['The tank in front (1) is shot; the Comanche (2) hovers behind it, out of reach of the shooter',
                 'The Comanche goes after the shooter, as a friend of the one shot']),
    dict(title='A helicopter holding', units=heli_case(('hold', 'stays', 'holding')),
         steps=[(0, 'hold')], expect=['The Comanche (2) holds ground where it is; the tank in front (1) is shot',
                                      'The Comanche stays; the tank goes after the shooter']),
    dict(title='Hold Ground in the middle of a chase',
         units=holder(TANK, flags=('hold', 'chases', 'hit', 'holding', 'stopsafter:30')) + attacker(HUNTER, 1, run=(HX + 1100,)),
         steps=[(6, 'hold')], watch=13,
         expect=['It is lured after the attacker', 'After 6 s it gets Hold Ground on its own spot: it stops there',
                 'It does not go on chasing, nor back to its white circle']),
    dict(title='YOUR TURN: Shift+G and the button', manual=True,
         units=holder(TANK, Y - 80) + holder(TANK) + holder(RANGER, Y + 80)
         + attacker(HUNTER, 1, Y - 80, at=12, away=18) + attacker(DEFENDER, 3, Y + 80, at=12, away=18),
         todo='press Space, select all three, Shift+G (or the button) and click a spot within 12 s; then give them any other order',
         expect=['The Hold Ground button is the first of the extra buttons, next to attack move',
                 'After Shift+G or the button, the guard circle follows the cursor, as wide as the unit shoots',
                 'Shift+G or the button again, or Esc, cancels; plain G is still Guard',
                 'After the click they drive there, each with the Hold Ground mark left of its health bar',
                 'From 12 s they are shot at and none of them moves',
                 'Any other order (move, attack, Stop, Guard): the marks go and they chase as before']),
]


# Ejected pilots: a veteran vehicle of mine is destroyed (after `destroy` s); its pilot should make for the
# nearest vehicle it may climb into (a lower rank than its own), else its Command Center, else stay put.
PX = 1100
HUMVEE, CC = 'AmericaVehicleHumvee', 'AmericaCommandCenter'


def doomed(name, pilot, x=PX, y=Y, rank=1, owner='mine', to=None):
    return [(owner, name, x, y, 'unit') + (tuple(to) if to else ()) + ('doomed', 'vet:%d' % rank, 'pilot:' + pilot)]


PILOT = [
    dict(title='Into the Humvee nearby', units=doomed(TANK, 'humvee') + place(HUMVEE, PX - 200, label='humvee'),
         expect=['A veteran Crusader is destroyed; its pilot runs to the Humvee 200 away and climbs in',
                 'The Humvee becomes a veteran']),
    dict(title='The nearer of two vehicles',
         units=doomed(TANK, 'near') + place(HUMVEE, PX - 150, label='near') + place(HUMVEE, PX + 500, label='far'),
         look=PX + 150, expect=['The pilot climbs into the near Humvee, not the far one']),
    dict(title='A vehicle of its own rank is skipped',
         units=doomed(TANK, 'regular') + place(HUMVEE, PX - 120, label='veteran', flags=('vet:1',))
         + place(HUMVEE, PX + 350, label='regular'),
         look=PX + 100, expect=['The near Humvee is a veteran already, like the pilot', 'It runs on to the regular one further away']),
    dict(title='No vehicle: to the Command Center', units=doomed(TANK, 'base') + place(CC, PX - 550, label='base'),
         look=PX - 250, expect=['No vehicle to climb into: it runs to my Command Center and waits there']),
    dict(title='Neither: stays put', units=doomed(TANK, 'stays'), watch=8,
         expect=['No vehicle and no Command Center: it stays where it came out']),
    dict(title='An order on the way replaces it',
         units=doomed(TANK, 'there') + place(HUMVEE, PX + 700, label='humvee'),
         steps=[(3.5, 'pilotmove', PX - 250, Y)], look=PX + 150, watch=14,
         expect=['It starts for the Humvee far away', 'I send it somewhere else: it goes there and stays, it does not set off again']),
    dict(title="An enemy's pilot goes to an enemy vehicle",
         units=doomed(TANK, 'theirs', owner='enemy') + place(HUMVEE, PX - 120, label='mine')
         + place(HUMVEE, PX + 300, label='theirs', owner='enemy'),
         look=PX + 100, expect=["An enemy veteran Crusader is destroyed; its pilot skips my Humvee and climbs into its own side's"]),
    dict(title='Shot down in the air: lands, then goes',
         units=doomed(HELI, 'humvee', to=(PX + 400, Y)) + place(HUMVEE, PX + 250, Y + 200, label='humvee'),
         destroy=5, look=PX + 250, watch=20,
         expect=['A veteran Comanche is destroyed in flight', 'Its pilot comes down by parachute, then runs to the Humvee and climbs in']),
]


def pilot_lines(case):
    lines = [f'case|{case["title"]}|auto|{case.get("look", PX)}|{Y}', 'order|pilot', f'destroy|{case.get("destroy", 1):g}']
    lines.append(f'watch|{case.get("watch", 6)}')
    for step in case.get('steps', []):
        lines.append('step|' + '|'.join(f'{field:g}' if isinstance(field, (int, float)) else str(field) for field in step))
    for unit in case['units']:
        lines.append('|'.join(f'{field:g}' if isinstance(field, float) else str(field) for field in unit))
    lines.append('do|just watch - the vehicle is destroyed for you')
    lines += ['expect|' + line for line in case['expect']]
    lines.append('end')
    return lines


def hold_lines(case):
    lines = [f'case|{case["title"]}|{"manual" if case.get("manual") else "auto"}|{case.get("look", HX + 150)}|{Y}', 'order|hold']
    lines.append(f'watch|{case.get("watch", 9)}')
    for step in case.get('steps', []):
        lines.append('step|' + '|'.join(f'{field:g}' if isinstance(field, (int, float)) else str(field) for field in step))
    for unit in case['units']:
        lines.append('|'.join(f'{field:g}' if isinstance(field, float) else str(field) for field in unit))
    lines.append('do|' + case.get('todo', 'just watch - the orders are given for you'))
    lines += ['expect|' + line for line in case['expect']]
    lines.append('end')
    return lines


def main():
    folder = sys.argv[1]
    suite = sys.argv[2] if len(sys.argv) > 2 else 'hold'
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, 'arena.map'), 'wb') as f:
        f.write(arena())
    lines = []
    for scenario in (SCENARIOS if suite in ('slayer', 'all') else []):
        title, units, expect = scenario[:3]
        spot = scenario[3] if len(scenario) > 3 else SPOT
        options = scenario[4] if len(scenario) > 4 else []
        manual = 'manual' in options
        lines.append(f'case|{title}|{"manual" if manual else "auto"}|{spot}|{Y}')
        if 'fog' in options:
            lines.append('fog')
        for unit in units:
            lines.append('|'.join(f'{field:g}' if isinstance(field, float) else str(field) for field in unit))
        if manual:
            lines.append('do|press Space, select everything, press Y, click inside the red circle')
        else:
            lines.append('do|just watch - the slayer order to the red circle is given for you')
        lines += ['expect|' + line for line in expect]
        lines.append('end')
    for case in (WATCHED if suite in ('runover', 'all') else []) + (sweep() if suite in ('sweep', 'all') else []):
        lines += runover_lines(case)
    for case in (REPAIR if suite in ('repair', 'all') else []):
        lines += repair_lines(case)
    for case in (REVERSE if suite in ('reverse', 'all') else []):
        lines += reverse_lines(case)
    for case in (HOLD if suite in ('hold', 'all') else []):
        lines += hold_lines(case)
    for case in (PILOT if suite in ('pilot', 'all') else []):
        lines += pilot_lines(case)
    with open(os.path.join(folder, 'cases.txt'), 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


main()
