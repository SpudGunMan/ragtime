# Telautograph, the community whiteboard

Telautograph is a Ragtime plugin (app 3, docs/PROTOCOL.md "App
numbers") for shared drawings. Stations draw pen strokes, lines, arrows,
boxes, ellipses, words and pins on a board. Every change is a few bytes
of vector, never pixels. The name comes from Elisha Gray's telautograph
of 1888, which sent handwriting down a telegraph line to a pen at the
far end.

It is plain Python with nothing to install: the standard library and
the `ragtime_plugin` package from the folder above. It shows itself in
Ragtime's own window, in tabs: Ragtime makes its buttons and lists, and
asks Telautograph to paint the board (`telautograph/tabs.py`).

## What it does so far

Boards go on D2G or in ragchews. A board is unsealed unless its owner
seals it: what a station heard is what it has.

- **Opening a board.** Telautograph's submenu, on any callsign's menu
  in Ragtime, has New board..., Open board (the twelve latest), Show
  this station my board, and All boards... (the Session tab's plug
  button, left of Call or Leave, opens it for the station there). On
  the menu of a station
  whose boards we have heard, Boards from K7ABC lists them. A new board
  asks for a title, where it lives, whether to show it to the station
  whose menu it came from, and, if wanted, a locator to pin it on Globus
  later.
- **On D2G or in a ragchew.** A board on D2G is broadcast: anyone who
  hears it may draw on it. A ragchew board goes only to the partner of
  a ragchew it is shown in; showing one to a station with no ragchew up
  asks the operator to call it first, and shows it once the ragchew
  starts.
- **Showing a board.** On D2G, Show this station my board sends an
  invitation, which shows in that station's Broadcast tab, plugin or
  not. In a ragchew it starts a catch-up: each side sends a summary of
  the batches it holds, then what the other lacks, so two stations that
  each heard part of a board end with all of it. While the ragchew
  lasts, the board's marks go into its stream after 5 s of quiet; a D2G
  board's go on D2G too.
- **Sealed boards.** A board on D2G can be sealed when it opens (Seal
  this board, off by default, as Ragtime's chat seals are). Every batch
  on it then goes sealed, whoever draws (docs/PLUGINS.md, "Sealed
  sends"): Ragtime lists it in its next seal, and a station running
  Telautograph that missed it asks for it again, as for a sealed chat
  line. A station that hears a sealed batch before the board's Open
  takes the board as sealed too. Each seal is a burst of its own, so
  the box says what it costs, and it is greyed when the operator has
  unticked May seal for Telautograph in Ragtime's Settings > Plugins
  (the board's marks then go unsealed). The line under the canvas says
  how many of the operator's batches wait for their seal. In a ragchew
  nothing is sealed: the stream is reliable.
- **Request this board.** A station that tunes in late to a board on
  D2G, or missed some of it, can ask its owner for it: Request this
  board in the board's Board menu, or Request a board from K7ABC on the
  owner's callsign menu, at most once in two minutes. The line under
  the canvas says when something is known to be missing. The request
  carries a summary of what the station holds, and the owner's operator
  is asked (Send it, or Not now; Board > Answer while it waits). Send it
  puts what the asker lacks on D2G again as copies, sealed on a sealed
  board, for anyone else who missed it too. Asked in a ragchew with the
  owner, it is the ragchew's catch-up, with no question.
- **Up to date, or not.** A board on D2G that goes a minute without
  drawing is tallied: the station that drew last sends each author's
  last batch number and the board's stamp, four hex digits worked out
  from the batches held (3F2A). The tally waits up to two minutes to
  ride in a burst going anyway (a chat line, another plugin's message),
  so it seldom costs a keying of its own, and a station whose tally
  would say no more lets its own go. A station that hears a tally
  naming batches it hasn't got knows it lacks them, and if the board is
  open in a tab or was drawn on in the last half hour, it asks the
  owner for them by itself, 5 to 25 s later, unless another station
  asks first (the copies that answer that one may do), at most three
  times with nothing new between. The owner answers by itself when the
  copies take 10 s of airtime or less at the gear in use (counting what
  it answered by itself on that board in the last two minutes), with a
  tally riding after them; more than that, and its operator is asked
  as before. A station holding batches a tally lacks sends its own
  tally, 5 to 25 s later and at most once in two minutes, unless
  another station's says it first. A lamp in the board's corner, with
  the stamp beside it, says how it stands: green when a tally heard
  matched this station's stamp or came after the last new batch, amber
  when batches are known to be missing, grey when nothing has
  confirmed it since; the line under the canvas says the same in words
  ("up to date with K7ABC's tally at 14:02", "missing 2 batches"), and
  the Boards tab's State column says "up to date" or "missing 2".
  Sealed boards need no tallies (their seals do this) and show no lamp
  unless something is missing. A ragchew board is tallied in the
  ragchew after 10 s of quiet.
- **Drawn out.** Marks heard are drawn out one after another, each
  from its first point to its last, like a pen at the far end.
- **Boards tab.** All boards... (or Show Telautograph on its submenu)
  opens a Boards tab, a table of them: title, owner, where it lives
  (D2G or a ragchew), how many drew, its marks, when it last changed and
  how it stands (closed, locked, sealed, waiting to go). Double-click
  one, or pick it and press Open. Delete... (or the Delete key, or a
  right-click on the row) deletes a board from this station after
  asking: its file goes, and what is heard of it later is let go,
  unless a station shows it to us again (the deleted ones are listed in
  `deleted.json` in the boards folder). Others keep their copies, and a
  number of ours is never used again.
- **Drawing.** Each board open has a tab of its own. The tools are pen,
  line, arrow, box, ellipse, text, pin, erase and move, with eight
  colours and four widths; Board holds the owner's commands (Lock, Pin
  on Globus, Close) and Request this board. A right-click on the board
  has them too, with Send now, and on a mark offers to hide it. The
  board is 1024 by 768 units, scaled to the tab. Words take the width as
  their size. Closing a board's tab sends what waits on it.
- **Waiting, then sent.** What the operator draws waits, shown pale,
  until 20 s pass without drawing or Send now is pressed. It then goes
  as batches, App records kept in the plugin's data folder too. The line
  under the canvas says what waits, how many bytes it will take, what is
  on its way and where the board goes. A batch Ragtime couldn't send
  goes when it can, after a restart too.
- **The board's own rules.** Erase and Move work only on the
  operator's own marks. The owner can hide anyone's mark for everyone,
  lock the board (only the owner may draw then), unlock it, close it
  for good, and pin it on Globus or take the pin off.
- **Local only.** Who lists everyone who has drawn. Unticking a name
  hides that station's marks on this screen only.

Coming next: the Whiteboards layer on Globus.

## Installing

Telautograph needs Python 3.8 or later, and nothing else. In Ragtime,
open Settings > Plugins, press
Install plugin... and pick `plugins/python/telautograph/plugin.json` in
Ragtime's source tree; or, from a terminal there:

    python3 plugins/python/install.py plugins/python/telautograph

Either puts it in Ragtime's plugins folder with the `ragtime_plugin`
package beside it. Tick Telautograph in Settings > Plugins. It starts
the first time its submenu is used: right-click any callsign, then
Telautograph > New board... Installing again updates it and keeps its
boards.

## Trying it

    build/tests/ragtime_fake_air &
    build/app/ragtime --config a.conf --plugin plugins/python/telautograph

Right-click a callsign, then Telautograph > New board... With
`--app-bot telautograph`, one of the bench's bots draws: show it a
board and it signs it, and 90 s in it opens a board of its own.
`plugin.json`
runs `python3 main.py`. With a Ragtime that has no plugin tabs,
Telautograph still runs and keeps its boards, but shows nothing.

The tests need no window and no Ragtime (the SDK's `FakeRagtime` shows
the tabs, paints the board and plays the operator): run
`python3 -m unittest discover -s tests` in this folder. ctest runs them
too, as `ragtime_telautograph_test`.

## The bytes

Each App record's data starts with a type byte: 1 a batch, 2 an
invitation, 3 a summary, 4 copies, 5 a request. A reader skips a type
it doesn't know.

### Batches

Type 1 is a batch:

| Field | Size | Meaning |
| --- | --- | --- |
| type | 1 byte | `1`, a batch |
| owner | 2 bytes per 3 characters | The board owner's callsign, packed as Ragtime packs callsigns (PROTOCOL.md, "Fields") |
| board | 2 bytes | The owner's number for the board |
| batch | 2 bytes | The sender's own count of batches on this board, from 1 |
| entries | bits | Each entry: a 4-bit kind and its fields, most significant bit first |

The sender is in the record's header, so a batch doesn't name it. An
entry is known by (sender, batch, index), its index being its place in
the batch, from 0; at most 64 entries go in one batch. Kind 0, or fewer
than four bits left, ends the batch, so zero padding needs no count. A
reader keeps the entries before a kind it doesn't know, or before one
cut short.

| Kind | Entry | Fields after the kind |
| --- | --- | --- |
| 1 | Stroke | colour 3, width 2, points less one 6, first point (x 10, y 10), then each step: 2 bits saying how, then dx and dy signed in 3, 5 or 7 bits each, or (3) the next point whole |
| 2 | Shape | colour 3, width 2, shape 2 (line, arrow, box, ellipse), two points |
| 3 | Text | colour 3, size 2, a point, the words |
| 4 | Pin | a point, a locator, a note (words) |
| 5 | Erase | count less one 4, then each of the sender's own entries: batch 16, index 6 |
| 6 | Move | one of the sender's own entries (batch 16, index 6), dx and dy signed 11 bits each |
| 7 | Hide | owner only: anyone's entry: callsign packed, batch 16, index 6 |
| 8 | Open | owner only: version 4 (1), sealed 1, a locator, the title (words) |
| 9 | Lock | owner only: locked 1 (0 unlocks) |
| 10 | Close | owner only: nothing; the board takes no more entries |
| 11 | Place | owner only: a locator (none takes the pin off) |

A point is x then y, 10 bits each, on the 1024 by 768 canvas. Words are
a byte count (8 bits) and then that many bytes of HamText, Ragtime's
text table 0 (PROTOCOL.md, "Text coding"; at most 200 bytes, a title at
most 64). A locator is a flag bit, then when set the 25-bit number
Ragtime packs locators into. Colours are black, red, blue, green,
orange, purple, brown and grey. Widths are 2, 4, 8 and 14 units, and
text sizes 18, 28, 42 and 64.

A ten-point stroke takes about 13 bytes and a shape about 6, so one
record holds about fifteen strokes.

### Invitations, summaries, copies and tallies

These are whole bytes. A callsign is packed as in a batch, a number is
big-endian, and words are a byte count and HamText.

| Type | Record | Fields after the type |
| --- | --- | --- |
| 2 | Invitation | owner, board (2 bytes), the board's title (words, at most 64 bytes) |
| 3 | Summary | owner, board (2 bytes), a count of authors (1 byte), then for each author: the callsign, the highest batch number held (2 bytes), and a bitmap of batches 1 to that number less one, a bit each, most significant first, 1 for held, in whole bytes |
| 4 | Copies | a count (1 byte), then for each batch: its author's callsign, the time that orders it (4 bytes, Unix seconds), its length (1 byte) and the batch's bytes |
| 5 | Request | as a summary: owner, board, then what the asker holds |
| 6 | Tally | owner, board (2 bytes), the stamp (2 bytes), a count of authors (1 byte), then for each author, in callsign order: the callsign and the highest batch number held (2 bytes) |

An invitation goes to one station (the App record's `to`) with a
notice, "shows K7ABC the board “Field Day antenna”", which every Ragtime
shows (a board with no title known yet is "board K7ABC/1"). Summaries go only in a ragchew. A station that hears its
partner's summary of a board sends copies of the batches the partner
lacks, oldest first, and its own summary if it hasn't yet; the partner
then does the same. Copies carry batches others made, so each names
its author and its time, which the record's header can't.

A request goes on D2G to the board's owner (the App record's `to`),
with a notice, "asks K7ABC for the board “Field Day antenna”". When the
asker's summary won't fit one record, the authors it holds fewest
batches of are left out, and the owner sends all of theirs. The owner,
if its operator agrees, sends the batches the request lacks as copies
on D2G, to the asker with a notice, "sends W1AW the board “Field Day
antenna”", sealed when the board is.

A tally goes on D2G, unaddressed and with no notice, unsealed, a
minute after the board's last batch, from the station that sent that
batch; in a ragchew, into the stream 10 s after. It lists what the
sender holds and has sent (not batches of its own still waiting to
go). When it won't fit one record, the authors with the fewest batches
are left out, the owner's last. The stamp is the first two bytes of
SHA-256 over every batch held, written "author/number" (W1AW/3),
sorted by callsign and then number, joined by ";", in ASCII; 0 for a
board with no batches. Two stations holding the same batches have the
same stamp, whatever order they came in.

Telautograph's name on any of these notice lines is a link in
Ragtime: clicking it opens the board the record is about, or the
Boards list when this station doesn't hold that board
(`notice.opened`, docs/PLUGINS.md).

### What a board shows

Every station works a board out from the batches it holds, in one
order: the time, then the author's callsign, then the batch number. A
batch's time is its record's header time as the author sent it (for a
copy, the time the copy names), so the author waits to learn that time
from Ragtime (`send.state`'s `made`) before ordering its own batch by
it. Two stations holding the same batches show the same board, whatever
order they heard them in. A batch is at most 255 bytes wherever it goes,
so any batch fits one D2G record, or one copy in a ragchew. On a D2G
board a batch also leaves room for the few bytes a copy puts round it
(its author's callsign, the time, the length and the record's count),
so the owner can send any of them again as a copy on D2G. Sealing is Ragtime's
(the App record's sealed bit, PROTOCOL.md "Apps"), never in these bytes:
a sealed board says so in its Open entry, and the batches on it are the
same bytes sealed or not.

- Only the owner's first Open counts.
- Lock, Close, Hide and Place count only from the owner.
- Nothing counts after Close.
- While the board is locked, others' marks are kept apart, as after
  the lock, and never drawn.
- A board draws at most 2,000 marks, and counts any more as dropped.
