"""The "Ragtime received" folder: pictures a board may wear as its background.

Ragtime keeps the messages it has heard (and the pictures attached to them) in
a folder -- by default "Ragtime received" in the Documents folder, the same
folder its own "Files" view shows. This module reads pictures from that
folder, so a board can put one behind its drawing. Only PNGs are used, and a
picture is handed to Ragtime under a per-board id, so two boards may show two
pictures at once.
"""

import os

MAX_IMAGE_BYTES = 2 * 1024 * 1024       # what Ragtime takes for one picture
_PNG = b"\x89PNG\r\n\x1a\n"


def default_folder():
    """The folder Ragtime uses for its received files."""
    return os.path.join(os.path.expanduser("~"), "Documents", "Ragtime received")


def images(folder):
    """The plain PNG names in `folder`, sorted."""
    try:
        names = os.listdir(folder)
    except OSError:
        return []
    return sorted(n for n in names
                  if _is_plain_name(n) and n.lower().endswith(".png"))


def read_image(folder, name):
    """The PNG in `folder` by `name`, or None if it isn't a usable picture."""
    if not _is_plain_name(name) or not name.lower().endswith(".png"):
        return None
    path = os.path.join(folder, name)
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError:
        return None
    if not data or len(data) > MAX_IMAGE_BYTES:
        return None
    if not data.startswith(_PNG):
        return None
    return data


def _is_plain_name(name):
    """A file name, not a path: no separators, no dot segments."""
    if not isinstance(name, str) or not name:
        return False
    if name in (".", "..") or "/" in name or "\\" in name:
        return False
    if name.startswith("."):
        return False
    return True
