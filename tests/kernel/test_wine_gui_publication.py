#!/usr/bin/env python3
"""The frame and an incomplete publication must never pass the UI check."""
import unittest

from wine_gui_publication import has_published_client


class PublicationTest(unittest.TestCase):
    def test_frame_without_client_is_rejected(self):
        # Mirrors the 64 MiB failure-input-state.json capture.
        frame = dict(visible=True, listed=True, stream_ready=False,
                     stream=0, stream_size=(0, 0))
        self.assertFalse(has_published_client(frame))
        self.assertFalse(has_published_client(None))

    def test_incomplete_or_hidden_publication_is_rejected(self):
        ready = dict(visible=True, listed=True, stream_ready=True,
                     stream=0x1234, stream_size=(483, 360))
        self.assertTrue(has_published_client(ready))
        for change in (dict(visible=False), dict(listed=False),
                       dict(stream_ready=False), dict(stream=0),
                       dict(stream_size=(0, 360)), dict(stream_size=(483, 0))):
            self.assertFalse(has_published_client(dict(ready, **change)), change)


if __name__ == '__main__':
    unittest.main()
