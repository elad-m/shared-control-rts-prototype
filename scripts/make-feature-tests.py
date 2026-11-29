"""Writes a feature test folder: arena.map (a flat, empty arena) and cases.txt (the artillery slayer cases).
usage: make-feature-tests.py <output folder>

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

    def side(name, faction, human, enemy, color):
        return dictionary([
            ('playerName', name), ('playerIsHuman', human), ('playerDisplayName', WideText(name)),
            ('playerFaction', faction), ('playerAllies', ''), ('playerEnemies', enemy), ('playerColor', color),
        ]) + struct.pack('<i', 0)

    def team(name, owner):
        return dictionary([('teamName', name), ('teamOwner', owner), ('teamIsSingleton', True)])

    sides = struct.pack('<i', 3)
    sides += side('', '', False, '', -1)
    sides += side('ThePlayer', 'FactionAmerica', True, 'EnemyArmy', 0x2060E0 - 0x1000000)
    sides += side('EnemyArmy', 'FactionGLA', False, 'ThePlayer', 0xE03020 - 0x1000000)
    sides += struct.pack('<i', 3)
    sides += team('team', '') + team('teamThePlayer', 'ThePlayer') + team('teamEnemyArmy', 'EnemyArmy')
    sides += chunk('PlayerScriptsList', 1, b''.join(chunk('ScriptList', 1, b'') for _ in range(3)))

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


def main():
    folder = sys.argv[1]
    os.makedirs(folder, exist_ok=True)
    with open(os.path.join(folder, 'arena.map'), 'wb') as f:
        f.write(arena())
    lines = []
    for scenario in SCENARIOS:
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
    with open(os.path.join(folder, 'cases.txt'), 'w', newline='\n') as f:
        f.write('\n'.join(lines) + '\n')


main()
