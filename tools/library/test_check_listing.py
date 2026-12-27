"""Tests of check_listing.py, and of library/spaces.json by its rules.

    python3 -m unittest discover -s tools/library
"""
import copy
import json
import pathlib
import unittest

from check_listing import named_release, problems

LISTING = pathlib.Path (__file__).resolve().parents[2] / "library" / "spaces.json"


def release_of (listing):
    """What the release would hold for this list."""
    return [{"name": space[file], "size": space[size], "digest": "sha256:" + space[sha256]}
            for space in listing["spaces"]
            for file, size, sha256 in (("file", "bytes", "sha256"), ("spatialFile", "spatialBytes", "spatialSha256"))
            if space.get (file)]


class CheckListing (unittest.TestCase):
    def setUp (self):
        self.live = json.loads (LISTING.read_text (encoding="utf-8"))
        self.live.pop ("latest", None)
        self.new = copy.deepcopy (self.live)
        self.assets = release_of (self.live)

    def found (self):
        return problems (self.new, self.live, self.assets)

    def refused (self, words):
        found = self.found()
        self.assertEqual (len (found), 1, found)
        self.assertIn (words, found[0])

    def test_the_list_in_the_repository_stands (self):
        listing = json.loads (LISTING.read_text (encoding="utf-8"))
        self.assertEqual (problems (listing, listing, release_of (listing)), [])

    def test_words_and_pictures_may_change (self):
        self.new["spaces"][0].update (name="Another name", mat="Another description", pic="another-picture")
        self.assertEqual (self.found(), [])

    def test_a_space_must_stay_with_its_files (self):
        gone = self.new["spaces"].pop()
        self.refused (f"{gone['id']} is missing")

    def test_a_published_file_may_not_change (self):
        self.new["spaces"][0]["sha256"] = "0" * 64
        self.assertIn ("has other files", self.found()[0])

    def test_a_space_is_listed_once (self):
        self.new["spaces"].append (copy.deepcopy (self.new["spaces"][0]))
        self.refused ("listed twice")

    def test_a_new_space_needs_its_file_in_the_release (self):
        added = dict (copy.deepcopy (self.new["spaces"][0]), id="another", file="another.flac")
        added.pop ("spatialFile", None)
        self.new["spaces"].append (added)
        self.refused ("no another.flac")

        self.assets.append ({"name": "another.flac", "size": added["bytes"] + 1, "digest": "sha256:" + added["sha256"]})
        self.refused ("no another.flac")

        self.assets[-1].update (size=added["bytes"], digest="sha256:" + "0" * 64)
        self.refused ("another SHA-256")

        self.assets[-1].update (digest="sha256:" + added["sha256"])
        self.assertEqual (self.found(), [])

    def test_the_address_may_not_change (self):
        self.new["base"] = "https://example.com/"
        self.refused ("address")

    def test_a_newer_drenched_is_named_and_never_taken_back (self):
        self.new["latest"] = {"version": "0.2.0", "build": 600}
        self.assertEqual (self.found(), [])
        self.live["latest"] = {"version": "0.2.0", "build": 600}
        self.assertEqual (self.found(), [])
        self.new["latest"] = {"version": "0.1.9", "build": 599}
        self.refused ("older than the one announced")
        del self.new["latest"]
        self.refused ("this one none")

    def test_latest_is_read_as_the_plugin_reads_it (self):
        for good in ({"version": "0.2", "build": 1}, {"version": "10.20.30", "build": 2 ** 31 - 1}):
            self.assertTrue (named_release (good), good)

        for wrong in (3, "0.2.0", [], {}, {"version": "0.2.0"}, {"build": 600}, {"version": 2, "build": 600}, {"version": 0.2, "build": 600},
                      {"version": "0.2.0", "build": "600"}, {"version": "0.2.0", "build": 0}, {"version": "0.2.0", "build": -1},
                      {"version": "0.2.0", "build": 600.5}, {"version": "0.2.0", "build": True}, {"version": "0.2.0", "build": 2 ** 31},
                      {"version": "2", "build": 600}, {"version": "0..2", "build": 600}, {"version": "0.2.", "build": 600},
                      {"version": "0.2.0\n", "build": 600}, {"version": "<b>0.2</b>", "build": 600}, {"version": "0.2.0000000000000000", "build": 600}):
            self.assertFalse (named_release (wrong), wrong)


if __name__ == "__main__":
    unittest.main()
