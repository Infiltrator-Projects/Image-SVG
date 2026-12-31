#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Check the actual X11 window of the published viewer. No file decoding here."""
from pathlib import Path
from subprocess import CalledProcessError, Popen, check_output
import sys
import time
import gi
gi.require_version("Gdk", "3.0")
gi.require_version("Gtk", "3.0")
from gi.repository import Gdk, Gtk
Gtk.init([])


def window():
    ids = check_output(["xdotool", "search", "--onlyvisible", "--name", "^Image Viewer"], text=True)
    raw = check_output(["xdotool", "getwindowgeometry", "--shell", ids.splitlines()[0]], text=True)
    geo = dict(line.split("=") for line in raw.splitlines())
    area = [int(geo[k]) for k in ("X", "Y", "WIDTH", "HEIGHT")]
    return Gdk.pixbuf_get_from_window(Gdk.get_default_root_window(), *area)


def check(frame):
    data = frame.get_pixels()
    width, height = frame.get_width(), frame.get_height()
    stride, channels = frame.get_rowstride(), frame.get_n_channels()

    def rgb(x, y):
        i = int(y)*stride + int(x)*channels
        return data[i:i+3]

    if sys.argv[1] == "coast":
        # Check five separate features. Leave room for different frame extents.
        targets = [(50, 50, (139, 123, 154)), (445, 100, (255, 234, 148)),
                   (50, 280, (22, 104, 131)), (570, 280, (25, 42, 70)),
                   (494, 145, (207, 73, 69))]
        for w in range(560, min(width, 740)+1, 4):
            for offset in range(-16, 17, 4):
                for u, v, expected in targets:
                    seen = rgb(width/2+(u-320)*w/640, height/2+offset+(v-180)*w/640)
                    if len(seen) != 3 or max(abs(a-b) for a, b in zip(seen, expected)) > 10:
                        break
                else:
                    return True
        return False
    raise ValueError("unknown fixture")

target = Path(sys.argv[3])
target.parent.mkdir(parents=True, exist_ok=True)
with Popen(["/Programs/image-viewer", sys.argv[2]]) as process:
    try:
        for attempt in range(50):
            if process.poll() is not None:
                raise RuntimeError("viewer exited before displaying the file")
            time.sleep(.1)
            try:
                frame = window()
            except CalledProcessError:
                continue
            if frame is not None and frame.get_width() >= 560 and frame.get_height() >= 400:
                if check(frame):
                    frame.savev(str(target), "png", [], [])
                    print("Verified displayed image", Path(sys.argv[2]).name, target)
                    break
        else:
            raise RuntimeError("viewer did not display the expected pixels")
    finally:
        process.terminate()
