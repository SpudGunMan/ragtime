"""A board: the batches heard and made, and what they draw.

A board only grows. Each batch is kept as it came, and what the board
shows is worked out from all of them, in one order every station agrees
on: the record's time, then the author's callsign, then the batch
number. A batch that turns up late (a repair, a catch-up in a ragchew)
slots into its place, so two stations that hold the same batches show
the same board, whatever order they heard them in.
"""

import hashlib

from . import coding
from .coding import Ref

MAX_ENTRIES = 2000          # on one board; more are dropped and counted


class Drawn:
    """A live entry: what to draw, with its moves applied."""

    def __init__(self, ref, entry, time):
        self.ref = ref
        self.entry = entry
        self.time = time
        self.dx = 0
        self.dy = 0

    @property
    def points(self):
        return [coding.clamp_point(x + self.dx, y + self.dy) for x, y in self.entry.points]


class Board:
    def __init__(self, owner, number):
        self.owner = owner
        self.number = number
        self.home = "net"           # "net" (on D2G) or "ragchew" (only in ragchews)
        self.hint = ""              # its title from an invitation, before its Open is heard
        self.unsent = set()         # (author, number): batches of ours that haven't gone yet
        self.sealed_heard = False   # a batch on it came sealed
        self.background = ""        # a picture file in the received folder, its name
        self._batches = {}          # (author, batch) -> (time, Batch, its bytes)
        self._dirty = True
        self._state = None

    @property
    def key(self):
        return (self.owner, self.number)

    # --- Batches ----------------------------------------------------------

    def add(self, author, time, batch, data=None):
        """A batch heard or made, with the bytes it came as. False if it
        isn't this board's or the board has it already."""
        if (batch.owner, batch.board) != self.key:
            return False
        k = (author, batch.batch)
        if k in self._batches:
            return False
        self._batches[k] = (int(time), batch, bytes(data) if data is not None else coding.encode_batch(batch))
        self._dirty = True
        return True

    def retime(self, author, number, time):
        """A batch of ours, given the time its record went with: the time
        every other station orders it by."""
        k = (author, number)
        if k not in self._batches or self._batches[k][0] == int(time):
            return False
        _, b, data = self._batches[k]
        self._batches[k] = (int(time), b, data)
        self._dirty = True
        return True

    def has(self, author, batch):
        return (author, batch) in self._batches

    def raw(self, author, number):
        """(time, bytes) of a batch held, or None."""
        got = self._batches.get((author, number))
        return (got[0], got[2]) if got else None

    def batches(self):
        """(author, time, Batch) in the board's order."""
        return [(author, time, b) for author, time, b, _ in self._ordered()]

    def _ordered(self):
        items = sorted(self._batches.items(), key=lambda kv: (kv[1][0], kv[0][0], kv[0][1]))
        return [(author, time, b, data) for (author, _), (time, b, data) in items]

    def have(self, leave_out=()):
        """What this station holds, as a summary for the far end: every
        batch but those in `leave_out`, (author, number) pairs."""
        h = coding.Have(self.owner, self.number)
        for (author, n) in self._batches:
            if (author, n) in leave_out:
                continue
            top, held = h.authors.get(author, (0, set()))
            held.add(n)
            h.authors[author] = (max(top, n), held)
        return h

    def lacking(self, have):
        """[(author, number, time, bytes)] held here and not in the far
        end's summary, in the board's order."""
        return [(author, b.batch, time, data) for author, time, b, data in self._ordered()
                if not have.holds(author, b.batch)]

    def next_batch(self, author):
        """The number for this author's next batch."""
        mine = [n for (a, n) in self._batches if a == author]
        return (max(mine) + 1) if mine else 1

    def tops(self, leave_out=()):
        """{author: the highest batch number held}, what a tally says."""
        out = {}
        for (a, n) in self._batches:
            if (a, n) not in leave_out:
                out[a] = max(out.get(a, 0), n)
        return out

    def stamp(self, leave_out=()):
        """The board's stamp: 16 bits from the batches held, the same on
        every station holding the same ones ("3F2A", as `"%04X" % stamp`)."""
        held = sorted((a, n) for (a, n) in self._batches if (a, n) not in leave_out)
        if not held:
            return 0
        digest = hashlib.sha256(";".join("%s/%d" % k for k in held).encode("ascii")).digest()
        return (digest[0] << 8) | digest[1]

    def heard_of(self, author):
        """(batches held, the highest batch number) for an author: the
        gaps a board with seals off shows honestly."""
        mine = [n for (a, n) in self._batches if a == author]
        return (len(mine), max(mine) if mine else 0)

    # --- What it shows ----------------------------------------------------

    def _work_out(self):
        s = _State()
        for author, time, b in self.batches():
            for index, e in enumerate(b.entries):
                s.apply(self, author, time, Ref(author, b.batch, index), e)
        self._state = s
        self._dirty = False

    @property
    def state(self):
        if self._dirty:
            self._work_out()
        return self._state

    @property
    def opened(self):
        return self.state.opened

    @property
    def title(self):
        return self.state.title or self.hint or "Board %s/%d" % (self.owner, self.number)

    @property
    def sealed(self):
        """Its batches go sealed: its Open entry says so, or (its Open
        entry not heard) a batch on it came sealed."""
        return self.state.sealed or self.sealed_heard

    @property
    def locator(self):
        return self.state.locator

    @property
    def locked(self):
        return self.state.locked

    @property
    def closed(self):
        return self.state.closed

    def live(self):
        """The entries to draw, in order."""
        return [d for d in self.state.drawn.values() if d.ref not in self.state.hidden]

    def live_with(self, author, time, entries):
        """What the board would show with `entries` from `author` added
        last: what the operator drew and hasn't sent yet, shown with its
        erases and moves already done."""
        if not entries:
            return self.live()
        s = _State()
        for a, t, b in self.batches():
            for index, e in enumerate(b.entries):
                s.apply(self, a, t, Ref(a, b.batch, index), e)
        batch = self.next_batch(author)
        for index, e in enumerate(entries):
            s.apply(self, author, time, Ref(author, batch, index), e)
        return [d for d in s.drawn.values() if d.ref not in s.hidden]

    def authors(self):
        """Everyone who has drawn, in the order they first did."""
        return list(self.state.authors)

    def find(self, ref):
        return self.state.drawn.get(ref)

    def dropped(self):
        return self.state.dropped

    def after_lock(self):
        """Entries sent after the lock by others: shown greyed, never drawn."""
        return list(self.state.after_lock)


class _State:
    def __init__(self):
        self.opened = False
        self.title = ""
        self.sealed = False
        self.locator = ""
        self.locked = False
        self.closed = False
        self.drawn = {}             # Ref -> Drawn, in order
        self.hidden = set()
        self.authors = []
        self.after_lock = []
        self.dropped = 0

    def apply(self, board, author, time, ref, e):
        owner = author == board.owner
        k = e.kind
        if k == coding.OPEN:
            if owner and not self.opened:
                self.opened = True
                self.title, self.sealed, self.locator = e.text, e.sealed, e.locator
            return
        if self.closed:
            return
        if k in (coding.LOCK, coding.CLOSE, coding.HIDE, coding.PLACE):
            if not owner:
                return
            if k == coding.LOCK:
                self.locked = e.locked
            elif k == coding.CLOSE:
                self.closed = True
            elif k == coding.HIDE:
                self.hidden.add(e.target)
            else:
                self.locator = e.locator
            return
        if self.locked and not owner:
            if k in (coding.STROKE, coding.SHAPE, coding.TEXT, coding.PIN):
                self.after_lock.append(Drawn(ref, e, time))
            return
        if k in (coding.STROKE, coding.SHAPE, coding.TEXT, coding.PIN):
            if len(self.drawn) >= MAX_ENTRIES:
                self.dropped += 1
                return
            self.drawn[ref] = Drawn(ref, e, time)
            if author not in self.authors:
                self.authors.append(author)
        elif k == coding.ERASE:
            for batch, index in e.refs:          # only the author's own
                self.drawn.pop(Ref(author, batch, index), None)
        elif k == coding.MOVE:
            batch, index = e.refs[0]
            d = self.drawn.get(Ref(author, batch, index))
            if d is not None:
                d.dx += e.dx
                d.dy += e.dy
