"""Interpret a stopped-guest window snapshot for Wine UI smoke tests."""

def has_published_client(window):
    """A mapped frame alone is not a successfully published client image."""
    return bool(window and window['visible'] and window['listed'] and
                window['stream_ready'] and window['stream'] and
                all(window['stream_size']))
