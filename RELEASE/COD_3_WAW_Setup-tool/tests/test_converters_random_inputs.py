"""Every case that once broke a promise (found by random_inputs.py, kept in random_found/), and a few new ones."""
from __future__ import annotations

import os
import unittest
import warnings

from random_inputs import FOUND, Case, CaseMaker, Trial

from c3w.seven_zip import SevenZip

NEW_CASES = int(os.environ.get("COD3_RANDOM_CASES", "40"))


@unittest.skipIf(os.name == "nt", "the cases have links and names that this system can't make")
class RandomInputsTest(unittest.TestCase):
    def test_what_broke_once(self) -> None:
        cases = sorted(FOUND.glob("*.json"))
        self.assertTrue(cases)
        for path in cases:
            with self.subTest(path.name):
                self.assertEqual(Trial(Case.from_json(path.read_text("utf-8")), SevenZip.installed()).run(), [])

    def test_a_few_new_ones(self) -> None:
        for seed in range(NEW_CASES):
            with self.subTest(seed=seed), warnings.catch_warnings():
                warnings.filterwarnings("ignore", module="zipfile")
                self.assertEqual(Trial(CaseMaker(seed, SevenZip.installed()).case(), SevenZip.installed()).run(), [])


if __name__ == "__main__":
    unittest.main()
