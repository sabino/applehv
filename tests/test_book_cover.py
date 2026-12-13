"""Check evidence classification on the optional book cover without PDF tools."""
import unittest
from scripts.build_docs import book_cover


class BookCoverTests(unittest.TestCase):
    def test_current_native_scope_and_open_work_are_distinct(self):
        cover = book_cover()
        self.assertIn('Physically demonstrated:', cover)
        self.assertIn('N45AP 4A102', cover)
        self.assertIn('clean reboot', cover)
        self.assertIn('Still open:', cover)
        self.assertIn('complete M68AP support', cover)
        self.assertIn('private firmware and derived images are excluded', cover)
        self.assertNotIn('Not yet demonstrated:</strong> an Apple guest boot', cover)
