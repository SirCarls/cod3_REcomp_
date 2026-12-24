"""Discs and map packs in other languages: which one they have, and what the page says about it."""
import unittest

from test_my_games import TOOL_GAMES, Case, MadeUp

from c3w import x360_ports
from c3w.my_games.catalog import GameCatalog
from c3w.my_games.findings import FoundDisc, FoundPack
from c3w.my_games.known_archives import KnownArchives
from c3w.my_games.languages import LanguageNames, Languages, TaggedName
from c3w.my_games.shelf import Shelf
from c3w.my_games.wording import GameWords, disc_name

BLACK_OPS, WAW = GameCatalog.BLACK_OPS, GameCatalog.WAW


class NameTests(unittest.TestCase):
    def test_the_names_real_discs_have(self):
        for names, languages in ((["snd.english.pak", "snd_dev.english.pak"], "en"),
                                 (["textures/de/menu.xpr"], "de"),
                                 (["AUDIO/FRENCH/a.wav", "AUDIO/SPANISH/a.wav", "AUDIO/EU_All/a.wav"], "fr es"),
                                 (["movies/intro-it.wma", "movies/legal-uk.wma", "movies/legal-jp.wma"], "it"),
                                 (["snd_dlc3.french.pak"], "fr")):
            self.assertEqual(LanguageNames.of_files(names), tuple(languages.split()))

    def test_armies_and_campaigns_are_no_languages(self):
        self.assertEqual(LanguageNames.of_files(["highmip/german_helmet.iwi", "highmip/russian.iwi", "bcen_pol.ff",
                                                 "movies/intro_cs.xbv", "spa.bin", "us/a.ff"]), ())

    def test_a_downloads_own_name(self):
        said = TaggedName("First Strike [FR]")
        self.assertEqual((said.name, said.language), ("First Strike", "fr"))
        self.assertEqual(TaggedName("Pack [X9]").name, "Pack [X9]")

    def test_every_language_is_found_by_its_name_and_its_code(self):
        for code, name in Languages.NAMES.items():
            self.assertEqual((Languages.code(name.upper()), Languages.code(code.upper())), (code, code))


class RecognisingTests(Case):
    def setUp(self):
        super().setUp()
        self.catalog = GameCatalog((*TOOL_GAMES, BLACK_OPS.id))

    def test_a_foreign_disc_of_a_game_the_tool_has(self):
        path = self.write("ops.iso", MadeUp.image({"default.xex": MadeUp.program(BLACK_OPS.title_id),
                                                   "snd.german.pak": b"x"}))
        disc = self.look_at_one(path)
        self.assertEqual((disc.languages, disc.usable), (("de",), False))
        self.assertEqual(disc_name(disc), "Black Ops (other release, German)")

    def test_a_copied_disc_tells_its_languages_from_its_folders(self):
        self.write("disc/default.xbe", MadeUp.xbox_program("Call of Duty 2: Big Red One"))
        self.write("disc/textures/pl/menu.xpr", b"x")
        self.assertEqual(self.look_at_one(self.root / "disc").languages, ("pl",))

    def test_call_of_duty_3s_releases(self):
        path = self.write("a.iso", MadeUp.image({"default.xex": self.COD3_PROGRAMS["europe_fr_es_it"]}))
        self.assertEqual(disc_name(self.look_at_one(path)), "Call of Duty 3 (French, Spanish, Italian)")
        path = self.write("b.iso", MadeUp.image({"default.xex": self.COD3_PROGRAMS["usa_europe"]}))
        self.assertEqual(disc_name(self.look_at_one(path)), "Call of Duty 3 (USA/Europe, English)")

    def test_the_original_xbox_call_of_duty_3(self):
        found = self.look_at_one(self.write("a.iso", MadeUp.image({"default.xbe": MadeUp.xbox_program(
            "Call of Duty 3")})))
        self.assertEqual(found.what, "Call of Duty 3 for the original Xbox")
        self.assertIn("Xbox 360", found.why)

    def test_packs_in_other_languages(self):
        first_strike = BLACK_OPS.packs[0]
        for content_id, name, known, language in (
                (first_strike.content_id, "First Strike [EN]", True, "en"),
                (first_strike.other_languages[0][0], "First Strike [FR]", True, "fr"),
                ("AB" * 20, "First Strike [DE]", False, "de")):
            pack = self.look_at_one(self.write(language, MadeUp.package(BLACK_OPS.title_id, content_id=content_id,
                                                                        name=name)))
            self.assertEqual((pack.name, pack.known, pack.language), ("First Strike", known, language))

    def test_world_at_wars_add_ons_are_known_by_what_their_header_says(self):
        """Three of them have another id in the header than in the marketplace's file name."""
        for pack in WAW.packs:
            found = self.look_at_one(self.write(pack.name, MadeUp.package(WAW.title_id, content_id=pack.content_id)))
            self.assertTrue(found.known, pack.name)

    def test_a_remembered_packed_disc_keeps_its_languages(self):
        path = self.write("a.7z", b"x")
        disc = FoundDisc(path, BLACK_OPS, "x", "", languages=("fr", "it"))
        archives = KnownArchives(self.catalog)
        archives.remember(path, [disc])
        self.assertEqual(KnownArchives(self.catalog, archives.to_save()).recall(path), [disc])

    def test_the_ports_discs_are_in_the_catalog(self):
        for port in x360_ports.PORTS.values():
            self.assertEqual(self.catalog.game(port.id).id, port.id)


class WordingTests(Case):
    def _pack(self, language: str, known: bool = True) -> FoundPack:
        return FoundPack(self.root / language, BLACK_OPS, language * 20, "First Strike", known, language)

    def _said(self, disc_language: str, *packs, can_be_added: bool = True) -> str:
        disc = FoundDisc(self.root / "disc", BLACK_OPS, "x", "", languages=(disc_language,) if disc_language else ())
        return GameWords(BLACK_OPS, Shelf([disc, *packs])).packs(frozenset(), can_be_added).text

    def test_a_pack_in_another_language_than_the_disc(self):
        self.assertIn("First Strike is the French version and your disc is English: what is spoken in it is only in "
                      "French.", self._said("en", self._pack("fr")))

    def test_nothing_is_said_when_they_go_together_or_nobody_knows(self):
        for disc, pack in (("fr", "fr"), ("", "fr"), ("en", "")):
            self.assertNotIn("version", self._said(disc, self._pack(pack)))

    def test_the_version_that_goes_with_the_disc_counts(self):
        said = self._said("fr", self._pack("en"), self._pack("fr"))
        self.assertEqual(said.count("First Strike"), 1)
        self.assertNotIn("version", said)

    def test_a_version_nobody_had_here_yet(self):
        self.assertIn("First Strike found, but not in a version the tool can add.",
                      self._said("de", self._pack("de", known=False)))


if __name__ == "__main__":
    unittest.main()
