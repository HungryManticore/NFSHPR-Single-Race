# Bundle v13 (2026-12-06) = installed v12 with one change: every Single Race event (2100000-2499999) gets
# flag 0c686dbf = 1 ("an opponent may use the player's car"). Without it the game's opponent picker
# (0x28DB70) drops the opponent entries whose car equals the player's car; with 1 AI racer (or 1 AI cop)
# whose bundle car is the player's car (e.g. HP template racer 0 = Porsche Boxster Spyder 118196) nothing
# is left and the game crashes at loading (HP2010: integer divide by zero at 0x544CB7, same code).
# Many career / online events already have the flag set.
# Fix 2 (same day): the same function also drops the player's car again after collecting the entries when
# flag d6271585 is set (HP2010 0x544BC8, regardless of 0c686dbf); every HP Single Race event had it from the
# HP donor. It is cleared too.
#   python patch_v13_allow_player_car.py <v12 CHALLENGEINSTANCES.BNDL> <out>
import sys
sys.path.insert(0, __file__.rsplit('\\', 1)[0].rsplit('/', 1)[0] or '.')
from gen_events import Inst
F_ALLOW_PLAYER_CAR = 0x0C686DBF
F_EXCLUDE_PLAYER_CAR = 0xD6271585
g = Inst(open(sys.argv[1], 'rb').read())
fa, fx = g.field(F_ALLOW_PLAYER_CAR)[3], g.field(F_EXCLUDE_PLAYER_CAR)[3]
data = bytearray(g.ent['data'])
n = 0
for e, p in g.events.items():
    if 2100000 <= e < 2500000 and (data[p + 0x30 + fa], data[p + 0x30 + fx]) != (1, 0):
        data[p + 0x30 + fa], data[p + 0x30 + fx] = 1, 0
        n += 1
g.ent['data'] = data
open(sys.argv[2], 'wb').write(g.b.build())
print(n, 'events patched')
