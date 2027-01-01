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
        for w in range(794, min(width, 896)+1, 2):
            for offset in range(-16, 17, 4):
                for u, v, expected in targets:
                    seen = rgb(width/2+(u-320)*w/640, height/2+offset+(v-180)*w/640)
                    if len(seen) != 3 or max(abs(a-b) for a, b in zip(seen, expected)) > 22:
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
        from tempfile import TemporaryDirectory
        import shutil

        def key(*args):
            return check_output(["xdotool", *args], text=True, timeout=6).strip()

        with TemporaryDirectory() as temp:
            folder=Path(temp)
            shutil.copyfile(sys.argv[2],folder/'photo without extension')
            (folder/('00-wrong'+Path(sys.argv[2]).suffix)).write_text('plain text')
            main=key('search','--onlyvisible','--name','^Image Viewer').splitlines()[0]
            key('windowfocus','--sync',main)
            key('key','ctrl+o')
            dialog=key('search','--sync','--onlyvisible','--name','^Open image$').splitlines()[0]
            key('windowfocus','--sync',dialog)
            key('key','ctrl+l')
            key('type','--delay','10',str(folder))
            key('key','Return')
            time.sleep(.25)
            assert '/System/Libraries/FileRequester.so' in Path('/proc/%d/maps'%process.pid).read_text()
            pos=dict(line.split('=') for line in key('getwindowgeometry','--shell',dialog).splitlines())
            x0,y0,ww,hh=[int(pos[k]) for k in ('X','Y','WIDTH','HEIGHT')]
            for retry in range(45):
                time.sleep(.08)
                snap=Gdk.pixbuf_get_from_window(Gdk.get_default_root_window(),x0,y0,ww,hh)
                raw=snap.get_pixels()
                stride=snap.get_rowstride()
                step=snap.get_n_channels()
                # The sunset and the sea should both be visible in one 60 px thumbnail.
                found=[]
                for yy in range(65,min(hh-40,220)):
                    for xx in range(16,105):
                        a=yy*stride+xx*step
                        r,g,b=raw[a:a+3]
                        if r>210 and g>165 and b<200:
                            start=a+17*stride
                            if any(raw[start-d*step]<70 and 65<raw[start-d*step+1]<160 and
                                   raw[start-d*step+2]>95 for d in range(0,min(xx,31))):
                                found.append((xx,yy))
                if found:
                    snap.savev(str(target.with_name(target.stem+'-thumbnail.png')), 'png', [], [])
                    break
            else:
                raise AssertionError('Missing image provider thumbnail in FileRequester')
            xx,yy=found[0]
            key('mousemove',str(x0+xx),str(y0+yy))
            key('click','1')
            time.sleep(.2)
            selected=Gdk.pixbuf_get_from_window(Gdk.get_default_root_window(),x0,y0,ww,hh)
            selected.savev(str(target.with_name(target.stem+'-preview.png')),'png',[],[])
            key('key','Return')
            for attempt in range(35):
                time.sleep(.1)
                if not process.poll() and check(window()) and '/System/Libraries/FileRequester.so' not in Path('/proc/%d/maps'%process.pid).read_text():
                    break
            else: raise AssertionError('Could not open the thumbnail selection')
            print('Verified the installed shared requester and extensionless thumbnail selection')
    finally:
        process.terminate()
