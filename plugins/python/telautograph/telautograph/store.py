"""Boards on disk, in the plugin's data folder: one file per board, each
line a JSON object, appended and never rewritten.

- {"board": [owner, number]}: the file's first line.
- {"from": author, "time": t, "data": base64}: a batch as it came, or as
  we made it; "unsent": true when it is ours and hasn't gone yet.
- {"settled": [author, number], "time": t}: a batch of ours went, and
  this is the time its record carried, the one that orders it.
- {"home": "net" or "ragchew"}, {"hint": title}: where the board lives,
  and its title from an invitation.
- {"sealed": true}: a batch on it came sealed, its Open entry unheard.
- {"background": name}: the board's picture in the received folder.

A board read back is worked out exactly as it was.

A board deleted here loses its file, and its key goes into
`deleted.json` (a list of [owner, number]), so what is heard of it later
is let go and a number of ours is never used again."""

import base64
import json
import os
import re

from . import coding
from .model import Board

_NAME = re.compile(r"^([A-Z0-9-]+)_(\d+)\.board$")
DELETED = "deleted.json"


def board_path(folder, owner, number):
    return os.path.join(folder, "%s_%d.board" % (owner.replace("/", "-"), number))


class Store:
    def __init__(self, folder):
        self.folder = folder
        if folder:
            os.makedirs(folder, exist_ok=True)
        self.deleted = self._read_deleted()

    def _read_deleted(self):
        if not self.folder:
            return set()
        try:
            with open(os.path.join(self.folder, DELETED), encoding="utf-8") as f:
                return {(str(o), int(n)) for o, n in json.load(f)}
        except (OSError, ValueError, TypeError):
            return set()

    def _write_deleted(self):
        if not self.folder:
            return
        path = os.path.join(self.folder, DELETED)
        with open(path + ".new", "w", encoding="utf-8") as f:
            json.dump(sorted([o, n] for o, n in self.deleted), f)
        os.replace(path + ".new", path)

    def delete(self, board):
        """The board's file goes, and it is remembered as deleted."""
        self.deleted.add(board.key)
        self._write_deleted()
        if self.folder:
            try:
                os.remove(board_path(self.folder, board.owner, board.number))
            except OSError:
                pass

    def undelete(self, key):
        """A deleted board is welcome again (shown to us anew)."""
        if key in self.deleted:
            self.deleted.discard(key)
            self._write_deleted()

    def _write(self, board, obj):
        if not self.folder or board.key in self.deleted:
            return
        path = board_path(self.folder, board.owner, board.number)
        lines = []
        if not os.path.exists(path):
            lines.append(json.dumps({"board": [board.owner, board.number]}))
        lines.append(json.dumps(obj))
        with open(path, "a", encoding="utf-8") as f:
            f.write("\n".join(lines) + "\n")

    def append(self, board, author, time, data, unsent=False):
        """One batch, at the end of its board's file."""
        rec = {"from": author, "time": int(time), "data": base64.b64encode(data).decode("ascii")}
        if unsent:
            rec["unsent"] = True
        self._write(board, rec)

    def settle(self, board, author, number, time):
        self._write(board, {"settled": [author, number], "time": int(time)})

    def note(self, board, **fields):
        """home=, hint=, sealed= or background=: what the board's file keeps
        beside its batches."""
        self._write(board, fields)

    def load_all(self):
        """Every board in the folder."""
        boards = []
        if not self.folder or not os.path.isdir(self.folder):
            return boards
        for name in sorted(os.listdir(self.folder)):
            if not _NAME.match(name):
                continue
            board = self.load(os.path.join(self.folder, name))
            if board is not None and board.key not in self.deleted:
                boards.append(board)
        return boards

    def load(self, path):
        """The board in a file, with `unsent`, the (author, number) of
        batches of ours that never went."""
        board = None
        home = hint = None
        sealed = False
        background = ""
        unsent = set()
        settled = []
        with open(path, encoding="utf-8") as f:
            for line in f:
                try:
                    rec = json.loads(line)
                    if "board" in rec:
                        owner, number = rec["board"]
                        if board is None:
                            board = Board(str(owner), int(number))
                        continue
                    if "settled" in rec:
                        author, number = rec["settled"]
                        settled.append((str(author), int(number), int(rec["time"])))
                        continue
                    if "home" in rec:
                        home = rec["home"]
                        continue
                    if "hint" in rec:
                        hint = rec["hint"]
                        continue
                    if "sealed" in rec:
                        sealed = bool(rec["sealed"])
                        continue
                    if "background" in rec:
                        background = str(rec["background"])
                        continue
                    data = base64.b64decode(rec["data"])
                    batch = coding.decode(data)
                except (ValueError, KeyError, TypeError):
                    continue                # a torn last line, say
                if batch is None:
                    continue
                if board is None:
                    board = Board(batch.owner, batch.board)
                if board.add(rec["from"], rec["time"], batch, data) and rec.get("unsent"):
                    unsent.add((rec["from"], batch.batch))
        if board is None:
            return None
        for author, number, time in settled:
            board.retime(author, number, time)
            unsent.discard((author, number))
        if home in ("net", "ragchew"):
            board.home = home
        if hint:
            board.hint = str(hint)
        board.sealed_heard = sealed
        board.background = background
        board.unsent = unsent
        return board
