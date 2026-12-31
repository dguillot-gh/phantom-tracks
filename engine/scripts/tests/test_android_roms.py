import json
import re
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[3]
AZEK = 'e8d88965078b1984ff1d4245639648a8d617b933'


def roms(game):
    path = ROOT / 'games' / game / 'scripts/game.json'
    return set(json.loads(path.read_text(encoding='utf-8'))['roms'])


class AndroidRomTests(unittest.TestCase):
    def test_registered_roms(self):
        ph, st = roms('ph'), roms('st')
        self.assertIn(AZEK, ph)
        self.assertEqual(len(ph), 9)
        self.assertTrue(ph.isdisjoint(st))

        for app, source in (
            ('games/ph', 'phrecomp/ph/PhApplication.java'),
            ('suite', 'phantomtracks/app/SuiteApplication.java'),
        ):
            with self.subTest(app=app):
                path = ROOT / app / 'android/app/src/main/java/com' / source
                java = re.sub(r'/\*.*?\*/|//[^\n]*', '', path.read_text(encoding='utf-8'), flags=re.S)
                groups = {}
                for name, values in re.findall(
                    r'RomGroup\s+(\w+)\s*=\s*new GameConfig\.RomGroup\('
                    r'[^;]*?new String\[\]\s*\{([^}]*)\}', java
                ):
                    groups[name] = json.loads('[' + values.strip().rstrip(',') + ']')

                # Follow the groups used by each builder, including repeated entries.
                games = []
                for builder in java.split('new GameConfig.Builder()')[1:]:
                    ids = re.findall(r'\.gameId\("(\w+)"\)', builder)
                    if app == 'suite':
                        self.assertEqual(len(ids), 1)
                    game = ids[0] if ids else 'ph'
                    games.append(game)
                    calls = re.findall(r'\.romGroups\(([^)]*)\)', builder)
                    self.assertEqual(len(calls), 1)
                    registered = [groups[key.strip()] for key in calls[0].split(',')]
                    if game == 'ph':
                        self.assertIn([AZEK], registered)
                    hashes = [digest for group in registered for digest in group]
                    self.assertCountEqual(hashes, ph if game == 'ph' else st)
                self.assertCountEqual(games, ['ph', 'st'] if app == 'suite' else ['ph'])
