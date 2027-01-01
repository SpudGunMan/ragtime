Ragtime for Windows
===================

Ragtime is a plain, friendly chat and file-transfer client for Data2G,
the HF data modem by Andrew Rodland, KC2G. https://github.com/baitisj/ragtime

This is a portable build: there is no installer. Unzip the folder anywhere
and run ragtime.exe. To remove Ragtime, delete the folder, the settings
under HKEY_CURRENT_USER\Software\Ragtime and the folder %APPDATA%\Ragtime,
and the key Ragtime's notifications are listed under,
HKEY_CURRENT_USER\Software\Classes\AppUserModelId\AG7EW.Ragtime.

You need data2g-host
--------------------

Ragtime is only a front end. It talks over TCP to a data2g-host that you
run yourself, on this computer or another one on your network; Ragtime
never starts it, never bundles it, and never plays to the sound card. Its
Ear (View > Ear) only records, alongside data2g-host, from the input
data2g-host records from (or one you pick, or the default recording
device), in Windows' shared mode. It keys the rig only if you tick Key
the rig in Settings > Rig.
Get Data2G from https://github.com/arodland/Data2G and follow its own
instructions to run data2g-host with your radio.

In Ragtime, open Settings > Station and give your callsign and locator, and
the data2g-host address and ports. The defaults (127.0.0.1, KISS port
8100, command port 8300, session data on 8301) match data2g-host's own.

The gearshift's figures
-----------------------

The gearshift (Settings > Gearshift, Ctrl+G) picks a Data2G mode from the
modes' sensitivity thresholds, which data2g-host gives Ragtime when it
connects. With a modem that gives none, Ragtime still chats; it just sends
in the modem's own mode.

Where things go
---------------

  Settings          HKEY_CURRENT_USER\Software\Ragtime
  Ragtime's files   %APPDATA%\Ragtime (the files log, the chat history)
  Received files    Documents\Ragtime received (Settings > Station)

Notifications
-------------

On Windows 10 and later, a message heard while Ragtime is in the
background comes as one of Windows' own notifications. Windows keeps it in
the notification centre until you clear it. After the first one, Ragtime
is listed in Windows' Settings > System > Notifications, where you can
silence it or turn it off. Settings in Ragtime chooses whether every
message on D2G makes one, or only those addressed to you.

Pictures
--------

The picture button beside the floppy disk sends a picture: JPEG, PNG,
GIF, BMP, TIFF, WebP, HEIC or JPEG 2000 from disk, shrunk to the size you
pick and coded as JPEG 2000 to fit the airtime you allow. Pictures come
from the air only as JPEG 2000. The ones you send are kept in
%APPDATA%\Ragtime\sent-pictures.

Voice
-----

The microphone button beside the picture button opens the microphone
deck: hold Push to talk (or the space bar) to record a voice message for
the net or the station you're in a session with, and let go to send it.
It needs sotto.dll, which comes in this folder: keep it beside
ragtime.exe. The radio's sound card is never
offered as a microphone or speaker. The clips you send are kept in
%APPDATA%\Ragtime\sent-voice.

Ragtime is MIT licensed: see LICENSE.txt. It includes wxWidgets
(https://wxwidgets.org, the wxWindows Library Licence), Hamlib
(https://hamlib.github.io, LGPL 2.1), OpenJPEG (https://www.openjpeg.org,
BSD), libwebp (https://chromium.googlesource.com/webm/libwebp, BSD),
libde265 and libheif (https://github.com/strukturag, LGPL 3) and RNNoise
(https://github.com/xiph/rnnoise, BSD), each under its licence in the
licences folder. Voice messages are coded with sotto
(https://github.com/baitisj/sotto, MIT, with KISS FFT by Mark Borgerding,
BSD), in sotto.dll beside ragtime.exe: Ragtime loads it when it starts and
works without it, with no voice coding, so you can swap in your own build. Ragtime's source and the recipe that
builds this zip (packaging/windows/make-zip.sh) are at
https://github.com/baitisj/ragtime, to build it with your own copies of
these libraries.
