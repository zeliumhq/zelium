import unittest

import support
from zelium_ci import slots
from zelium_ci.slots import Slot, SlotError

KEY = '0.23.3.1-06097161ed8d'


class ValidateTest(unittest.TestCase):
    def test_proxy_rule(self):
        # manifest.go: ^[A-Za-z0-9_.-]{1,64}$
        for name in ('a', 'linux-x64-official', 'win-x64-official.thinlto', 'x' * 64, 'A_b.c-1'):
            self.assertTrue(slots.is_valid(name), name)
            self.assertEqual(slots.validate(name), name)
        for name in ('', 'x' * 65, 'a/b', 'a b', 'ä', 'a:b', 'a\n', None, 5):
            self.assertFalse(slots.is_valid(name), name)
            with self.assertRaises(SlotError):
                slots.validate(name)

    def test_family_like_the_proxy(self):
        self.assertTrue(slots.in_family('linux-x64-official', 'linux-x64-official'))
        self.assertTrue(slots.in_family('linux-x64-official.thinlto', 'linux-x64-official'))
        self.assertTrue(slots.in_family(f'linux-x64-official.helium-{KEY}.shard-3',
                                        'linux-x64-official'))
        self.assertFalse(slots.in_family('linux-x64-official-nopgo', 'linux-x64-official'))
        self.assertFalse(slots.in_family('linux-x64-official_e2', 'linux-x64-official'))
        self.assertFalse(slots.in_family('linux-x64-official', 'linux-x64-official_e2'))
        self.assertFalse(slots.in_family('bad slot', 'bad'))


class BuildTest(unittest.TestCase):
    def test_linux_names(self):
        # build-parts.yml: format('linux-{0}-official{1}{2}', arch, -nopgo, -repro)
        self.assertEqual(slots.build_slot('linux', 'x64'), 'linux-x64-official')
        self.assertEqual(slots.build_slot('linux', 'arm64', pgo=False),
                         'linux-arm64-official-nopgo')
        self.assertEqual(slots.build_slot('linux', 'x64', pgo=False, repro=True),
                         'linux-x64-official-nopgo-repro')
        self.assertEqual(slots.build_slot('linux', 'x86_64'), 'linux-x86_64-official')

    def test_windows_names(self):
        # build-steps.yml: win-${{ inputs.arch }}-${{ inputs.profile }}
        self.assertEqual(slots.build_slot('win', 'x64'), 'win-x64-official')
        self.assertEqual(slots.build_slot('win', 'arm64', 'fast'), 'win-arm64-fast')

    def test_epoch(self):
        self.assertEqual(slots.build_slot('linux', 'x64', epoch=0), 'linux-x64-official_e0')
        self.assertEqual(slots.build_slot('win', 'x64', epoch=12), 'win-x64-official_e12')
        for epoch in (-1, '2', 1.5):
            with self.assertRaises(SlotError, msg=epoch):
                slots.build_slot('win', 'x64', epoch=epoch)

    def test_bad_parts(self):
        for args in (('lin ux', 'x64'), ('linux', 'x64.thinlto'), ('linux', ''),
                     ('linux', 'x64', 'off/icial'), ('linux', 'x64', 'a_e2.'),
                     ('linux', 'x64', 'official_e2'), ('linux', 'x_e1')):
            with self.assertRaises(SlotError, msg=args):
                slots.build_slot(*args)

    def test_repro(self):
        # main.yml: win-x64-repro-$(printf '%x' "$GITHUB_RUN_ID")
        self.assertEqual(slots.repro_slot('win', 'x64', 12058131507), 'win-x64-repro-2ceb87c33')
        self.assertEqual(slots.repro_slot('linux', 'x64', '255'), 'linux-x64-repro-ff')

    def test_warm_key(self):
        self.assertEqual(slots.warm_key('0.23.3.1', '06097161ED8DE8502F82D49AFBACFA78F259DA76'),
                         KEY)
        for version, commit in (('0.23', 'xyz'), ('0.23 1', '06097161ed8de8'), ('', 'a' * 40)):
            with self.assertRaises(SlotError):
                slots.warm_key(version, commit)

    def test_warm_and_thinlto(self):
        self.assertEqual(slots.warm_slot('linux-x86_64-official', KEY, 1),
                         f'linux-x86_64-official.helium-{KEY}.shard-1')
        self.assertEqual(slots.thinlto_slot('win-x64-official'), 'win-x64-official.thinlto')
        for shard in (0, 17, '3'):
            with self.assertRaises(SlotError, msg=shard):
                slots.warm_slot('linux-x64-official', KEY, shard)
        with self.assertRaises(SlotError):
            slots.warm_slot('linux-x64-official.thinlto', KEY, 1)
        with self.assertRaises(SlotError):
            slots.thinlto_slot('linux-x64-official.thinlto')

    def test_length_limit(self):
        # The longest Windows repro shard slot of today fits, a longer key does not.
        slot = slots.repro_slot('win', 'x64', 12058131507)
        self.assertEqual(slots.warm_slots_fit(slot, KEY), [])
        self.assertEqual(len(slots.warm_slot(slot, KEY, 16)), 61)
        long_key = '0.1234.56.78-06097161ed8d'
        self.assertEqual(slots.warm_slots_fit(slot, long_key),
                         [f'{slot}.helium-{long_key}.shard-16'])
        with self.assertRaises(SlotError):
            slots.warm_slot(slot, long_key, 16)
        with self.assertRaises(SlotError):
            slots.thinlto_slot('x' * 60)


class ParseTest(unittest.TestCase):
    CASES = {
        'linux-x64-official': Slot('linux-x64-official'),
        'linux-x64-official-nopgo-repro': Slot('linux-x64-official-nopgo-repro'),
        'win-x64-official.thinlto': Slot('win-x64-official', thinlto=True),
        'win-x64-official_e3': Slot('win-x64-official', epoch=3),
        'win-x64-official_e3.thinlto': Slot('win-x64-official', epoch=3, thinlto=True),
        f'linux-x86_64-official.helium-{KEY}.shard-16':
            Slot('linux-x86_64-official', warm_key=KEY, shard=16),
        f'win-x64-repro-2ceb87c33.helium-{KEY}.shard-2':
            Slot('win-x64-repro-2ceb87c33', warm_key=KEY, shard=2),
        f'linux-x64-official_e1.helium-{KEY}.shard-4':
            Slot('linux-x64-official', epoch=1, warm_key=KEY, shard=4),
    }

    def test_round_trip(self):
        for name, slot in self.CASES.items():
            self.assertEqual(slots.parse(name), slot, name)
            self.assertEqual(slot.name, name)
            self.assertEqual(str(slot), name)

    def test_family(self):
        slot = slots.parse(f'linux-x64-official_e1.helium-{KEY}.shard-4')
        self.assertEqual(slot.family, 'linux-x64-official_e1')
        self.assertTrue(slots.in_family(slot.name, slot.family))

    def test_round_trip_with_builders(self):
        for epoch in (None, 0, 7):
            base = slots.build_slot('linux', 'x64', pgo=False, epoch=epoch)
            name = slots.thinlto_slot(base)
            self.assertEqual(slots.parse(name).epoch, epoch)
            self.assertEqual(slots.parse(slots.warm_slot(base, KEY, 9)).family, base)

    def test_not_ours(self):
        for name in ('a..b', 'foo.bar', '-x', 'x-', 'linux__x', 'x.helium-.shard-1', 'bad slot',
                     '_e1', 'x.thinlto.thinlto'):
            with self.assertRaises(SlotError, msg=name):
                slots.parse(name)


class MainTest(unittest.TestCase):
    def run_main(self, *args):
        with support.captured() as (out, err):
            status = slots.main(list(args))
        return status, out.getvalue().strip(), err.getvalue()

    def test_commands(self):
        self.assertEqual(self.run_main('build', '--platform', 'linux', '--arch', 'x64',
                                       '--no-pgo')[:2], (0, 'linux-x64-official-nopgo'))
        self.assertEqual(self.run_main('build', '--platform', 'windows', '--arch', 'arm64',
                                       '--epoch', '2')[:2], (0, 'win-arm64-official_e2'))
        self.assertEqual(self.run_main('repro', '--platform', 'win', '--arch', 'x64',
                                       '--run-id', '255')[:2], (0, 'win-x64-repro-ff'))
        self.assertEqual(self.run_main('warm', 'linux-x64-official', '--warm-key', KEY,
                                       '--shard', '2')[:2],
                         (0, f'linux-x64-official.helium-{KEY}.shard-2'))
        self.assertEqual(self.run_main('thinlto', 'win-x64-fast')[:2], (0, 'win-x64-fast.thinlto'))
        self.assertEqual(self.run_main('warm-key', '--helium-version', '0.23.3.1',
                                       '--helium-commit', '06097161ed8de8502f82')[:2], (0, KEY))

    def test_check(self):
        self.assertEqual(self.run_main('check', 'linux-x64-official')[0], 0)
        status, _, err = self.run_main('check', 'ok', 'not ok')
        self.assertEqual(status, 1)
        self.assertIn("'not ok'", err)
        status, _, err = self.run_main('check', 'win-x64-repro-2ceb87c33', '--warm-key',
                                       '0.1234.56.78-06097161ed8d')
        self.assertEqual(status, 1)
        self.assertIn('shard-16', err)

    def test_errors(self):
        self.assertEqual(self.run_main('warm', 'x', '--warm-key', KEY, '--shard', '99')[0], 1)
        with support.captured(), self.assertRaises(SystemExit):
            slots.main(['build', '--platform', 'beos', '--arch', 'x64'])


if __name__ == '__main__':
    unittest.main()
