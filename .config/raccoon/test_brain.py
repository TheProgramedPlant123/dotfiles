"""Checks for the raccoon's behavior. Run: python3 -m unittest -v (in this folder)."""

import unittest

import brain

SCREEN = {"x": 0, "y": 0, "width": 1366, "height": 768, "scale": 1}


def text(raccoon, now):
    return "\n".join(raccoon.frame(now))


def opened(now=0.0):
    r = brain.Raccoon()
    r.toggle(now)
    return r


class OpenAndClose(unittest.TestCase):
    def test_starts_hidden(self):
        r = brain.Raccoon()
        self.assertFalse(r.showing(0))

    def test_first_click_brings_the_can_with_raccoon_still_inside(self):
        r = opened()
        self.assertTrue(r.showing(0.1))
        self.assertNotIn("(=", text(r, 0.1))

    def test_raccoon_pops_up_after_rising(self):
        self.assertIn("(=o=.=o=)", text(opened(), 1.0))

    def test_second_click_ducks_then_disappears(self):
        r = opened()
        r.toggle(10)
        self.assertTrue(r.showing(10.1))
        self.assertFalse(r.showing(11))

    def test_every_frame_is_the_same_size_so_nothing_jumps(self):
        r = opened()
        r.pet(20)
        sizes = set()
        for tenth in range(0, 800):
            lines = r.frame(tenth / 10)
            sizes.add((len(lines), *{len(line) for line in lines}))
        self.assertEqual(sizes, {(8, 15)})


class Petting(unittest.TestCase):
    def test_petting_makes_a_happy_face_and_a_heart(self):
        r = opened()
        r.pet(5)
        self.assertIn("(=^=.=^=)", text(r, 5.2))
        self.assertIn("<3", text(r, 5.2))

    def test_happiness_wears_off(self):
        r = opened()
        r.pet(5)
        self.assertNotIn("<3", text(r, 9))

    def test_petting_while_hidden_does_nothing(self):
        r = brain.Raccoon()
        r.pet(5)
        self.assertFalse(r.showing(5))


class LeftAlone(unittest.TestCase):
    def test_blinks_looks_around_and_hides(self):
        r = opened()
        seen = "\n".join(text(r, 1 + tenth / 10) for tenth in range(0, 200))
        for face in ("(=-=.=-=)", "(o==.o==)", "(==o.==o)", "[____o___o____]"):
            self.assertIn(face, seen)

    def test_falls_asleep(self):
        r = opened()
        self.assertIn("(=-=.=-=)", text(r, 61))
        self.assertIn("z", text(r, 61))

    def test_petting_wakes_it(self):
        r = opened()
        r.pet(61)
        self.assertIn("(=^=.=^=)", text(r, 61.2))
        self.assertNotIn("z", text(r, 70))


def window(address="0x1", workspace=1, at=(13, 57), size=(1340, 652), **extra):
    return dict({"address": address, "class": "com.mitchellh.ghostty", "mapped": True,
                 "hidden": False, "floating": False, "pinned": False, "fullscreen": 0,
                 "monitor": 0, "workspace": {"id": workspace}, "at": list(at),
                 "size": list(size), "focusHistoryID": 0}, **extra)


def screen(workspace=1, special=0, **extra):
    return dict(SCREEN, id=0, activeWorkspace={"id": workspace},
                # with no special workspace open, Hyprland sends no "id" at all
                specialWorkspace={"id": special} if special else {"address": "", "name": ""},
                **extra)


class Placement(unittest.TestCase):
    def test_arrow_sits_inside_the_top_right_of_the_terminal(self):
        self.assertEqual(brain.spots([window()], [screen()]), {"0x1": (65, 21, 0, 0)})

    def test_no_arrow_over_other_programs(self):
        other = window(**{"class": "firefox"})
        self.assertEqual(brain.spots([other], [screen()]), {})

    def test_a_terminal_on_another_workspace_keeps_its_raccoon_there(self):
        here, there = window("0x1", workspace=1), window("0x2", workspace=2)
        self.assertEqual(list(brain.spots([here, there], [screen(1)])), ["0x1"])
        self.assertEqual(list(brain.spots([here, there], [screen(2)])), ["0x2"])

    def test_side_by_side_terminals_each_have_their_own(self):
        left = window("0x1", size=(666, 652))
        right = window("0x2", at=(687, 57), size=(666, 652), focusHistoryID=1)
        self.assertEqual(set(brain.spots([left, right], [screen()])), {"0x1", "0x2"})

    def test_no_arrow_drawn_over_a_popup_that_covers_the_corner(self):
        popup = window("0x9", at=(594, 52), size=(760, 424), floating=True, pinned=True,
                       **{"class": "dev.cristian.dashboard"})
        self.assertEqual(brain.spots([window(), popup], [screen()]), {})

    def test_special_workspace_hides_the_terminals_underneath(self):
        under, on_top = window("0x1", workspace=1), window("0x2", workspace=-98)
        self.assertEqual(list(brain.spots([under, on_top], [screen(1, special=-98)])), ["0x2"])

    def test_other_tabs_in_a_group_are_not_shown(self):
        self.assertEqual(brain.spots([window(hidden=True)], [screen()]), {})

    def test_second_screen_is_measured_from_its_own_corner(self):
        spots = brain.spots([window(at=(1379, 57))], [screen(x=1366)])
        self.assertEqual(spots["0x1"], (65, 21, 1366, 0))


if __name__ == "__main__":
    unittest.main()
