#!/usr/bin/env python3
"""
KryonOS board test
------------------
Usage:
    python tools/board_test.py --port <serial port> [--save <folder>] [suite ...]

Runs the test apps on a connected board, answers their permission requests, reads the screen back and says
what passed. The board needs an image with the test console, see test/README.md.

Suites (all of them when none is named):
    screens     opens every page of the settings and leaves it with the button that is drawn on it
    home        the pages of the home screen, by finger and by keys, with enough apps for some pages
    keys        the back key leads from each page of the settings where the BACK button on it leads
    images      com.kryonos.imagetest: every picture is compared pixel by pixel with the same pattern
    installer   the App Installer replaces apps and single files, and loses none
    api         com.kryonos.apitest
    notifications  com.kryonos.notificationtest: they are seen over every kind of picture, and leave it as it was
    crypto      com.kryonos.cryptotest
    permissions com.kryonos.permissiontest: "Deny", "Allow Once" and "Always Allow" do what they say
    sound       tones and files are played, and what reaches the codec is recorded and measured
    volume      the one in the settings: half of it, after a restart, and off
    microphone  com.kryonos.microphonetest: a recording is made, fetched and measured
    benchmark   com.kryonos.benchmark, only reports the scores
    emulator    com.kryonos.emulatortest: a game's speed, also while the app draws, its sound, and a tone after it
    frames      com.kryonos.frametest and its .wasm twin: whole frames as fast as they go, and what is drawn right after one
    bluetooth   switched on and off in the settings again and again, and once without enough memory
    leftovers   com.kryonos.leftovertest.wasm: what an app has switched on is off when it has ended
    webassembly com.kryonos.benchmark.wasm and .aot run to their end
    mistakes    com.kryonos.mistaketest: absurd numbers, wrong pins, endless waits and too little memory do not stop the system

The exit code is 0 when everything passed. Needs pyserial.
"""

import argparse
import array
import base64
import json
import math
import os
import re
import signal
import struct
import sys
import time
import zlib

import serial

TESTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "test")
APPS = [os.path.join(TESTS, "JS-Runtime-Apps"), os.path.join(TESTS, "WAMR-Runtime-Apps")]
START = 100  # seconds a board may take to start. A USB hub can need more than a minute to find it again
TRANSFER_BLOCK = 64  # bytes, as in src/Kernel/Services/TestConsole.cpp


class BoardError(Exception):
    pass


class Board:
    """The board's end of the serial line: one command, one answer, and whatever else is printed meanwhile."""

    def __init__(self, port, baud, log):
        self.serial = serial.Serial()
        self.serial.port, self.serial.baudrate, self.serial.timeout = port, baud, 0.05
        # Both on, as the system leaves them. RTS alone resets the chip, and switching them off one after
        # the other does that for a moment, each time the port is opened.
        self.serial.dtr = self.serial.rts = True
        self.serial.open()
        self.log = log
        self.rest = b""
        self.number = 0
        self.command = b""  # the last one

    def lines(self, seconds):
        """The lines the board prints within the given time."""
        end = time.time() + seconds
        nudge = time.time() + 2
        while time.time() < end:
            if time.time() > nudge:
                # A line of exactly 64 bytes fills a USB packet, and the computer waits for the rest. So the last command
                # is sent again: the board does not do it a second time but repeats its answer.
                nudge = time.time() + 2
                try:
                    self.serial.write(self.command)
                except (serial.SerialException, OSError):
                    pass
            try:
                if not self.serial.is_open:
                    self.serial.open()
                self.rest += self.serial.read(max(1, self.serial.in_waiting))
            except (serial.SerialException, OSError):  # a USB port goes away while the board restarts
                self.serial.close()
                time.sleep(0.3)
            while b"\n" in self.rest:
                line, self.rest = self.rest.split(b"\n", 1)
                line = line.decode("utf-8", "replace").strip()
                if self.log and "[TEST] row" not in line:
                    self.log.write(time.strftime("%H:%M:%S ") + line + "\n")
                    self.log.flush()
                if "Guru Meditation" in line or "abort() was called" in line or "assert failed" in line:
                    raise BoardError("the board crashed: " + line)
                if "[TEST] finger" in line:
                    print("  note  a finger is on the screen: what follows may fail because of it", flush=True)
                yield line

    def wait_for(self, pattern, seconds):
        for line in self.lines(seconds):
            match = re.search(pattern, line)
            if match:
                return match
        return None

    def send(self, command, again=False):
        """Sends a command with a number and returns what its answer looks like. Sent again under the same
        number, the board does not do it a second time but repeats the answer that was lost."""
        self.number += not again
        if self.log:
            self.log.write(time.strftime("%H:%M:%S ") + f"> #{self.number} {command}\n")
            self.log.flush()
        self.command = f"#{self.number} {command}\n".encode()
        try:
            self.serial.write(self.command)
        except serial.SerialException:
            pass  # lines() opens the port again, and the command is repeated
        return rf"\[TEST\] #{self.number} (ok|failed)(.*)"

    def ask(self, command, attempts=10):  # of 4 s: with a weak signal the updates page takes half a minute
        """Sends a command and returns the text after "ok", or None if the board could not do it."""
        for attempt in range(attempts):
            match = self.wait_for(self.send(command, again=attempt > 0), 4)
            if match:
                return match[2].strip() if match[1] == "ok" else None
        raise BoardError(f'no answer to "{command}"')

    def restart(self):
        """Resets the chip and waits until the system answers."""
        self.command = b""  # it would be new to the board
        self.serial.dtr = False
        time.sleep(0.15)
        self.serial.dtr = True
        self.wait_for(r"KryonOS Booting", 5)
        end = time.time() + START
        while time.time() < end:
            match = self.wait_for(self.send("info"), 1)
            if match:
                self.width, self.height = map(int, re.search(r"screen (\d+)x(\d+)", match[2]).groups())
                return match[2].strip()
        raise BoardError("no answer. Is an image with the test console on the board?")

    def state(self):
        return int(re.search(r"state (\d+)", self.ask("info"))[1])

    def screen(self, x, y, w, h):
        """A part of the screen: a list of rows, each a list of RGB565 colours."""
        rows = {}
        for _ in range(3):
            self.read_rows(f"screen {x} {y} {w} {h}", rows)
            if sorted(rows) == list(range(h)) and all(len(row) == w for row in rows.values()):
                return [rows[i] for i in range(h)]
        raise BoardError("the screen arrived incomplete")

    def read_rows(self, command, rows):
        end = self.send(command)
        while True:
            line = next(self.lines(5), None)
            if line is None or re.search(end, line):
                return
            match = re.search(r"\[TEST\] row (\d+) ((?:[A-Za-z0-9+/]{4})*[A-Za-z0-9+/=]{4})$", line)
            if match:
                runs = base64.b64decode(match[2])
                row = []
                for i in range(0, len(runs) - 2, 3):
                    row += [runs[i + 1] << 8 | runs[i + 2]] * runs[i]
                rows[int(match[1])] = row

    def sound(self, ms, what=""):
        """Records for that long and plays "tone <frequency> <ms>" or a file meanwhile. Returns the measured sample rate, the
        samples the codec got for the speaker, and those from its microphone. None: no sound here."""
        for _ in range(3):
            end = self.send(f"sound {ms} {what}".strip())
            rate, frames, pieces = 0, 0, {}
            for line in self.lines(ms / 1000 + 20):
                match = re.search(r"\[TEST\] samples (\d+) ((?:[A-Za-z0-9+/]{4})*[A-Za-z0-9+/=]{4})$", line)
                if match:
                    pieces[int(match[1])] = base64.b64decode(match[2])
                    continue
                match = re.search(rf"\[TEST\] #{self.number} sound (\d+) (\d+)", line)
                if match:
                    rate, frames = int(match[1]), int(match[2])
                    continue
                match = re.search(end, line)
                if match and match[1] == "failed":
                    if "no sound" in match[2]:
                        return None
                    raise BoardError(f"sound {ms} {what}{match[2]}")
                if match:
                    break
            samples = array.array("h", b"".join(pieces[i] for i in sorted(pieces)))
            if sys.byteorder == "big":
                samples.byteswap()
            if frames and len(samples) == frames * 2:
                return rate, samples[0::2], samples[1::2]
        raise BoardError("the recording arrived incomplete")

    def get(self, path):
        """Fetches a file from the board."""
        for _ in range(3):
            end = self.send("send " + path)
            pieces = {}
            for line in self.lines(60):
                match = re.search(r"\[TEST\] bytes (\d+) ([A-Za-z0-9+/]+=*)$", line)
                if match and len(match[2]) % 4 == 0:
                    pieces[int(match[1])] = base64.b64decode(match[2])
                    continue
                match = re.search(end, line)
                if match and match[1] == "failed":
                    raise BoardError(f"{path}{match[2]}")
                if match:
                    data = b"".join(pieces[i] for i in sorted(pieces))
                    if len(data) == int(match[2]):
                        return data
                    break
        raise BoardError(f"{path} arrived incomplete")

    def press(self, text, seconds=5):
        """Presses a text on the screen, which may still have to appear. False if it does not."""
        end = time.time() + seconds
        while self.ask("press " + text) is None:
            if time.time() > end:
                return False
        return True

    def wait_for_text(self, text, seconds):
        """Waits until a text is on the screen, without pressing it."""
        end = time.time() + seconds
        while self.ask("find " + text) is None:
            if time.time() > end:
                return False
            time.sleep(0.5)
        return True

    def install(self, app, place="/local/apps/"):
        """Copies a test app to the board, only the files that differ. Returns True if there were any."""
        changed = False
        for path, data in files_of(app, place):
            changed |= self.put(data, path)
        return changed

    def has(self, data, path):
        """True if the file on the board has this content."""
        return self.ask("check " + path) == f"{len(data)} {zlib.crc32(data)}"

    def put(self, data, path):
        """Copies a file to the board if it differs from the one there. Returns True if it did."""
        if self.has(data, path):
            return False
        print(f"  copying {path}")
        for _ in range(3):
            if self.copy(data, path):
                return True
        raise BoardError(f"{path} could not be copied")

    def copy(self, data, path):
        if not self.wait_for(self.send(f"receive {path} {len(data)}"), 5):
            return False
        for offset in range(0, len(data), TRANSFER_BLOCK):
            self.serial.write(data[offset:offset + TRANSFER_BLOCK])
            match = self.wait_for(rf"\[TEST\] #{self.number} (ok|failed)", 5)
            if not match or match[1] == "failed":
                return False
        return self.has(data, path)

    def run(self, app):
        self.restart()
        if self.ask(f"run /local/apps/{app}") is None:
            raise BoardError(f"{app} does not start")


class Report:
    def __init__(self):
        self.failed = 0

    def __call__(self, passed, what, details=""):
        self.failed += not passed
        print(("  pass  " if passed else "  FAIL  ") + what + (": " + details if details else ""), flush=True)


def files_of(app, place):
    """The files of a test app: where they are on the board when the app is in that place, and what is in them."""
    apps = next(folder for folder in APPS if os.path.isdir(os.path.join(folder, app)))
    for folder, _, files in os.walk(os.path.join(apps, app)):
        for file in sorted(files):
            with open(os.path.join(folder, file), "rb") as f:
                yield place + os.path.relpath(os.path.join(folder, file), apps).replace(os.sep, "/"), f.read()


def rgb(colour):
    """RGB565 as eight bits for each colour."""
    r, g, b = colour >> 11, colour >> 5 & 0x3F, colour & 0x1F
    return r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2


def save_png(path, rows):
    data = b"".join(b"\0" + b"".join(bytes(rgb(colour)) for colour in row) for row in rows)

    def chunk(kind, body):
        return struct.pack(">I", len(body)) + kind + body + struct.pack(">I", zlib.crc32(kind + body))
    with open(path, "wb") as f:
        f.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", len(rows[0]), len(rows), 8, 2, 0, 0, 0)) +
                chunk(b"IDAT", zlib.compress(data)) + chunk(b"IEND", b""))


def wrong_pixels(picture, reference, tolerance):
    """The places where the two differ by more than the tolerance in one of the three colours."""
    return [(x, y) for y, (a, b) in enumerate(zip(picture, reference)) for x, (p, q) in enumerate(zip(a, b))
            if p != q and max(abs(i - j) for i, j in zip(rgb(p), rgb(q))) > tolerance]


# ----------------------------------------------------------------------------
# SUITES
# ----------------------------------------------------------------------------
def suite_home(board, report, save):
    """Turns the pages of the home screen in every way. Small apps fill some more pages for it."""
    TOP, DOCK, APPS = 28, 24, 34  # the bars of the home screen, as in LauncherUI.cpp, and enough apps for three pages
    left, right, middle = 20, board.width - 20, board.height // 2

    def page():
        return board.ask(f"sum 0 {TOP} {board.width} {board.height - TOP - DOCK}")

    def after(command):
        """The page that is shown after a command, when nothing moves any more."""
        board.ask(command)
        time.sleep(1.4)
        return page()

    def arrow(x):
        return f"tap {x} {board.height - DOCK // 2} 80"

    def folder(i):
        return f"/local/apps/com.kryonos.page{i:02}"

    try:
        for i in range(APPS):
            board.put(json.dumps({"name": f"Page {i:02}", "version": "1.0", "main": "main.js", "package": f"com.kryonos.page{i:02}"}).encode(),
                      folder(i) + "/app.json")
        board.restart()
        time.sleep(1)
        pages = [page()]
        while len(pages) < 9 and (following := after(arrow(right))) != pages[-1]:
            pages.append(following)
        report(len(pages) >= 3 and len(set(pages)) == len(pages), "Every page is another one", f"{len(pages)} pages")
        back = [after(arrow(left)) for _ in pages[1:]]
        report(back == pages[-2::-1], "Turned back, each page looks as before",
               " ".join("same" if a == b else "different" for a, b in zip(back, pages[-2::-1])))
        moved = [after(f"swipe {right} {middle} {left} {middle} 400"), after(f"swipe {left} {middle} {right} {middle} 400")]
        report(moved == [pages[1], pages[0]], "A finger moves the pages")
        report(after(f"swipe {left} {middle} {right} {middle} 400") == pages[0], "There is nothing before the first page")

        board.ask(arrow(right) + " 0")
        time.sleep(0.12)  # the page is on its way when the next finger comes, on a place without an icon
        report(after(f"tap {board.width // 2} {TOP + 1} 40 0") == pages[1], "A page that a finger stops goes on afterwards")
        after(arrow(left))

        once, moved = after("key right"), [after("key right"), after("key left"), after("key left")]
        report(moved[1] == once and len({once, *moved, pages[0]}) == 4, "The keys move a frame that leaves nothing behind")
        for _ in range(5):  # no screen has more rows
            framed = after("key down")
        report(framed != pages[1] and [after(arrow(left)), after(arrow(right))] == pages[:2], "They turn the page, too, and a finger takes the frame away")

        after(arrow(left))
        board.press("Settings", 5)
        time.sleep(0.5)
        board.press("EXIT", 5)
        time.sleep(1)
        report(page() == pages[0], "After the settings it is as before")
    finally:
        for i in range(APPS):
            board.ask("delete " + folder(i))


def suite_images(board, report, save):
    board.run("com.kryonos.imagetest")
    pages, last = 0, None
    while True:
        match = board.wait_for(r"\[ImageTest\] (?:done, (\d+) pages|(\{.*\}))", 30)
        if not match:
            return report(False, "the app goes on", f"stopped after page {pages}")
        if match[1]:
            return report(pages == int(match[1]), "every page was seen", f"{pages} of {match[1]}")
        page = json.loads(match[2])
        if page["number"] == last:
            continue  # said again while the last touch was on its way
        last = page["number"]
        pages += 1

        if page["mustRefuse"]:
            picture = board.screen(*page["picture"])
            untouched = len({colour for row in picture for colour in row}) == 1
            report(not page["drawn"] and untouched, page["page"],
                   "refused" if not page["drawn"] else "reported as drawn")
        elif not page["drawn"]:
            report(not page["mustDraw"], page["page"], "refused" + ("" if page["mustDraw"] else ", wider than the screen"))
        else:
            picture, reference = board.screen(*page["picture"]), board.screen(*page["reference"])
            wrong = wrong_pixels(picture, reference, page["tolerance"])
            colours = len({colour for row in reference for colour in row})
            passed = len(wrong) == page["wrongPixels"] and colours >= 7  # an empty reference would equal an empty picture
            details = f"{len(wrong)} of {len(picture) * len(picture[0])} pixels wrong"
            if wrong and not page["wrongPixels"]:
                x, y = wrong[0]
                details += f", the first at {x},{y}: {rgb(picture[y][x])} instead of {rgb(reference[y][x])}"
            report(passed, page["page"], details if not passed else "" if not page["wrongPixels"] else "sees one wrong pixel")
            if save or not passed:
                name = re.sub(r"[^a-z0-9]+", "_", page["page"].lower()).strip("_") + ".png"
                save_png(os.path.join(save or ".", name), picture + [[0] * len(picture[0])] * 4 + reference)
        board.ask(f"tap {board.width // 2} {board.height // 2}")


def suite_api(board, report, save):
    board.run("com.kryonos.apitest")
    end = time.time() + 90
    answered = 0
    answer = board.send("press Allow Once")
    while time.time() < end:
        match = board.wait_for(r"\[ApiTest\] (FAIL .*|\d+ tests, .* (\d+) failed)|" + answer, 5)
        if not match:
            board.send("press Allow Once", again=True)
        elif match[2]:
            print(f"  {answered} permission requests allowed")
            return report(match[2] == "0", "API suite", match[1])
        elif match[1]:
            report(False, match[1][5:])
        else:
            answered += match[3] == "ok"
            time.sleep(0.8)  # until this press is over: the next one would take its place
            answer = board.send("press Allow Once")  # there may be another one
    report(False, "API suite", "did not finish")


def suite_notifications(board, report, save):
    """Reads the top of the screen before, during and after a notification, for each way an app can draw."""
    CARD_W, CARD_TOP, CARD_H, ROWS = 224, 8, 42, 64  # as in src/Kernel/Services/NotificationManager.h
    BESIDE = 8  # columns to look at on both sides
    left = BESIDE
    whole = []  # the card as it is over the simplest picture. Over every other one it has to look the same.

    def top():
        return board.screen(max(8, (board.width - CARD_W) // 2) - BESIDE, 0, CARD_W + 2 * BESIDE, ROWS)

    def card(picture):
        return [row[left:left + CARD_W] for row in picture[CARD_TOP:CARD_TOP + CARD_H]]

    def different(picture, expected):
        return sum(p != q for a, b in zip(picture, expected) for p, q in zip(a, b))

    def without_card(picture):
        return [row[:left] + row[left + CARD_W:] if CARD_TOP <= y < CARD_TOP + CARD_H else row for y, row in enumerate(picture)]

    def tap():
        board.ask(f"tap {board.width // 2} {board.height // 2}")

    for app, kind in ("com.kryonos.notificationtest", ""), ("com.kryonos.notificationtest.wasm", "WebAssembly: "):
        board.run(app)
        while True:
            match = board.wait_for(r"\[NotificationTest\] (?:done|no memory for: (.*)|picture: (.*))", 30)
            if not match:
                report(False, kind + "the app goes on", "")
                break
            if match[1]:
                print(f"        {kind}{match[1]}: no memory for it on this board")
                continue
            if not match[2]:
                break
            before = top()
            tap()
            shown = board.wait_for(r"\[NotificationTest\] (shown|waited)", 10)
            during = top()
            tap()
            if shown and shown[1] == "waited":
                remains = different(during, before)
                report(not remains, kind + match[2], f"{remains} pixels are different after them" * bool(remains))
                continue
            over = board.wait_for(r"\[NotificationTest\] over", 15)
            after = top()
            tap()
            if not whole and different(card(during), card(before)) > CARD_W * CARD_H * 0.95:
                whole = card(during)
            wrong = different(card(during), whole) if whole else CARD_W * CARD_H
            beside = different(without_card(during), without_card(before))
            remains = different(after, before)
            faults = [f"{wrong} of {CARD_W * CARD_H} pixels of it are wrong"] * bool(wrong) + \
                     [f"{beside} pixels beside it are different"] * bool(beside) + \
                     [f"{remains} pixels are different when it is gone"] * bool(remains)
            passed = shown and over and not faults
            report(passed, kind + match[2], ", ".join(faults))
            if save or not passed:
                name = re.sub(r"[^a-z0-9]+", "_", (kind + match[2]).lower()).strip("_") + ".png"
                line = [[0xF81F] * (CARD_W + 2 * BESIDE)] * 2
                save_png(os.path.join(save or ".", name), before + line + during + line + after)


def suite_crypto(board, report, save):
    board.run("com.kryonos.cryptotest")
    speed = board.wait_for(r"\[CryptoTest\] Benchmark: (.*)", 20)
    match = board.wait_for(r"\[CryptoTest\] Decrypted Text: .*Match: (\w+)", 20)
    report(speed is not None, "SHA-256", speed[1] if speed else "did not finish")
    report(match is not None and match[1] == "true", "AES-256-CBC there and back")


def suite_permissions(board, report, save):
    app = "com.kryonos.permissiontest"

    def run(button):
        """Lets the app write a file outside its folder, and presses that button when the system asks. Returns what
        the app was told, and what is stored for it afterwards."""
        board.ask(f"run /local/apps/{app}")
        place = board.wait_for(r"\[PermissionTest\] button (\d+) (\d+)", 8)
        if place:
            board.ask(f"tap {place[1]} {place[2]} 1000")  # a finger that stays until the question is there
            time.sleep(1.6)
        asked = board.press(button, 3) if button else False
        match = board.wait_for(r"\[PermissionTest\] storage (\w+)", 8)
        time.sleep(1)  # back to the home screen
        return ("asked, " if asked else "not asked, ") + (match[1] if match else "no answer") + \
               ", stored: " + (board.ask(f"permissions {app}") or "?")

    def check(what, button, expected):
        result = run(button)
        report(result == expected, what, "" if result == expected else result)

    board.restart()
    board.ask(f"permissions {app} location")  # as if this had been allowed earlier
    check("Deny", "Deny", "asked, denied, stored: location")
    check("Allow Once", "Allow Once", "asked, allowed, stored: location")
    check("Once is enough until the next start", None, "not asked, allowed, stored: location")
    board.restart()
    check("Always Allow keeps what was allowed before", "Always Allow", "asked, allowed, stored: location,storage")
    board.restart()
    check("Always is remembered after a restart", None, "not asked, allowed, stored: location,storage")
    board.ask(f"permissions {app} none")


def suite_installer(board, report, save):
    app, name = "com.kryonos.imagetest", "Picture Test"
    apps, card = "/local/apps/", "/sd/board_test/"

    def press(text, seconds=15):
        if not board.press(text, seconds):
            raise BoardError(f'"{text}" is not on the screen')
        time.sleep(0.8)  # until this press is over: the next one would take its place

    def choose(text):
        """Presses an entry of the list, which may be longer than the screen."""
        for _ in range(80):
            if board.ask("press " + text) is not None:
                return time.sleep(0.8)
            press("DN")
        raise BoardError(f'"{text}" is not in the list')

    def install(place, *entries):
        """Goes to an entry and installs it over the one that is there."""
        board.restart()
        for text in "Installer", place:
            press(text)
        for entry in entries:
            choose(entry)
        for text in "Install", "Yes", "OK":
            press(text, 60)

    def check(what):
        wrong = [os.path.basename(path) for path, data in files_of(app, apps) if not board.has(data, path)]
        report(not wrong, what, f"{len(wrong)} files are missing or different: " + " ".join(wrong) if wrong else "")

    board.restart()
    press("Installer")  # a small screen has "App" in a line of its own
    press("Help / Guide")
    board.ask(f"tap {board.width // 2} {board.height - 60}")  # above the button
    time.sleep(0.8)
    stays = board.ask("find BACK") is not None
    leaves = stays and board.press("BACK") and board.press("Internal Storage", 3)
    report(leaves, "Help and its BACK button", "" if leaves else "BACK does not react" if stays else "any touch leads back")

    if board.ask(f"receive {card}board_test.js 0") is None:  # the suite api tells a card without files from no card
        print("  no file can be written to an SD card, so no app is installed")
        return
    if any(board.ask(f"check /local/{folder}config_install_sd.txt") != "0 0" for folder in ("", "system/")):
        print("  apps go to the SD card on this board: nothing is installed, so that the card stays as it is")
        return
    board.install(app, card)
    board.install(app)
    board.put(b"// an older version\n", f"{apps}{app}/main.js")
    install("SD Card", "board_test", name)
    check("An app from the SD card replaces an older one")
    board.install(app)
    install("Internal Storage", "apps", name)
    check("An app that is installed again from its own folder stays")
    choose(name)  # the same questions by key: Enter takes the first button, back the last one
    board.ask("key back")
    closed = installed = board.wait_for_text("SEL", 3)
    if closed:
        choose(name)
        for answer in "Install", "Yes", "OK":
            installed = installed and board.wait_for_text(answer, 60)
            board.ask("key enter")
            time.sleep(0.8)
    report(closed and installed and board.wait_for_text("SEL", 5), "Its questions can be answered by key",
           "" if installed else "Enter does not install it" if closed else "the back key does not close them")

    old, new, other = b"var version = 1;\n", b"var version = 2;\n", b"var other = 1;\n"
    board.put(old, apps + "board_test.js")
    board.put(other, apps + "board_test_other.js")
    board.put(new, card + "board_test.js")
    install("SD Card", "board_test", "board_test.js")
    arrived, kept = board.has(new, apps + "board_test.js"), board.has(other, apps + "board_test_other.js")
    report(arrived and kept, "A single file replaces the one of the same name",
           "" if arrived and kept else "it is not the new one" if kept else "another app is gone")
    for path in card[:-1], apps + "board_test.js", apps + "board_test_other.js":
        board.ask("delete " + path)
    board.install(app)


def suite_microphone(board, report, save):
    app = "com.kryonos.microphonetest"
    recording = f"/local/apps/{app}/recording.wav"

    def state(text, seconds=8):
        return board.wait_for(r"\[Recorder\] " + text, seconds)

    def fetch():
        """The recording's header and samples."""
        data = board.get(recording)
        if len(data) < 44 + 3 * 3200 or len(data) % 2:
            raise BoardError(f"the recording has only {len(data)} bytes")
        samples = array.array("h", data[44:])
        if sys.byteorder == "big":
            samples.byteswap()
        return struct.unpack("<4sI8sIHHIIHH4sI", data[:44]), samples

    board.ask(f"permissions {app} none")
    board.run(app)
    there = state(r"microphone: \w+")
    if there and there[0].endswith("false"):
        if board.sound(200) is not None:  # a codec that hears itself has one
            return report(False, "The microphone is there", "")
        print("  no microphone on this board")
        return
    denied = board.press("Deny") and state("Not allowed to listen") and state("level without permission: 0")
    report(denied, "Deny", "")
    board.press("EXIT")
    board.wait_for(r"\[TEST\] app ended", 5)
    board.ask(f"run /local/apps/{app}")
    asked = state("microphone: true") and board.press("Deny")
    report(asked and state("Not allowed to listen"), "The next start of the app asks again", "")
    denied = board.press("RECORD") and board.press("Deny") and state("Not recorded")
    report(denied and not state("Recording", 1.5), "Deny records nothing", "")
    asked = board.press("RECORD") and board.press("Allow Once")
    report(asked and state("Recording"), "RECORD asks again", "")

    # The tone sets the sample rate that the microphone has to share to 44.1 kHz
    time.sleep(1.5)
    board.press("TONE")
    level = state(r"highest level: (\d+)")
    report(level and int(level[1]) > 0, "The level is shown once it is allowed", level[1] if level else "")
    report(state("Ready"), "Recording ends", "")
    header, samples = fetch()
    length = len(samples) / 16000
    good = header[0] == b"RIFF" and header[4:10] == (1, 1, 16000, 32000, 2, 16) and header[11] == len(samples) * 2
    report(good and length == 5, "WAV file", f"{length:.2f} s, header {'right' if good else header}")
    if save:
        with open(os.path.join(save, "recording.wav"), "wb") as f:
            f.write(board.get(recording))
    pieces = [samples[i:i + 1600] for i in range(1600, len(samples) - 1600, 1600)]
    report(all(loudness(p) > 0 for p in pieces), "Something is heard all the time",
           f"level {min(map(loudness, pieces)):.0f} to {max(map(loudness, pieces)):.0f}")
    # Whether a speaker is connected is not known here, so this is no failure
    heard = [p for p in pieces if purity(p, 3000, 16000) > 0.5]
    print(f"        the tone of 3000 Hz for 1.0 s is heard for {len(heard) / 10:.1f} s")

    began = board.press("RECORD") and state("Recording")
    time.sleep(1)
    board.press("STOP")
    report(began and state("Ready", 20), "STOP", "")
    header, samples = fetch()
    report(0.5 < len(samples) / 16000 < 4 and header[11] == len(samples) * 2, "Its length is in the header",
           f"{len(samples) / 16000:.2f} s")
    board.press("PLAY")
    report(state("Playing") and state("Ready"), "PLAY", "")

    # A sound leaves its sample rate behind. If the microphone does not notice, five seconds are over too early.
    board.put(wav(24000, [(600, 300)]), recording)
    began = board.press("PLAY") and state("Playing") and state("Ready") and board.press("RECORD") and state("Recording")
    start = time.time()
    ended = began and state("Ready", 12)
    took = time.time() - start
    report(ended and took > 4.5, "Five seconds after a sound of 24 kHz", f"took {took:.1f} s")
    board.press("EXIT")


def suite_benchmark(board, report, save):
    board.run("com.kryonos.benchmark")
    board.press("RUN ALL BENCHMARKS")
    match = board.wait_for(r"\[KryonBench\] (.*)", 120)
    report(match is not None, "KryonBench 3D", match[1] if match else "did not finish")


def suite_emulator(board, report, save):
    board.run("com.kryonos.emulatortest")
    started = board.wait_for(r"\[EmulatorTest\] (\{.*started.*\})", 15)
    for _ in range(3):  # the first second is not a full one
        stats = started and board.wait_for(r"\[EmulatorTest\] (\{.*fps.*\})", 5)
    fps = json.loads(stats[1])["fps"] if stats else 0
    # A Game Boy makes 59.7. The JC8048W550C reaches 56: its display reads the same PSRAM all the time.
    report(55 <= fps <= 61, "The game runs at its own speed", f"{fps:.1f} pictures in a second")
    sound = board.sound(600) if fps else None
    if sound:
        rate, played, _ = sound
        piece = played[len(played) // 2:len(played) // 2 + rate // 50]  # a short one: the frequency is not exact
        purest = max(range(100, 5000, 50), key=lambda frequency: purity(piece, frequency, rate))
        report(purest == 1000 and loudness(piece) > 100, "Its tone of 1000 Hz", f"{purest} Hz, level {loudness(piece):.0f}")
    for _ in range(2):  # the first second is not a full one
        stats = fps and board.wait_for(r'\[EmulatorTest\] (\{.*"drawing":true.*\})', 8)
    fps = json.loads(stats[1])["fps"] if stats else 0
    report(55 <= fps <= 61, "The app draws at the same time", f"{fps:.1f} pictures in a second")
    board.ask(f"tap {board.width // 2} {board.height // 2}")
    report(board.wait_for(r"\[TEST\] app ended", 10) is not None, "It ends", "")
    if sound:
        rate, played, _ = board.sound(800, "tone 880 500")
        lasts = sections(played, rate, (880,))
        report(480 <= lasts[880] <= 520, "A tone after it has the right pitch", f"880 Hz for {lasts[880]} ms")

    if board.ask("back") is None:
        print("  no back button on this board")
        return
    board.restart()  # the button is not pressed any more
    middle = 0, board.height // 4, board.width, board.height // 2
    home = board.screen(*middle)
    board.ask("run /local/apps/com.kryonos.emulatortest")
    started = board.wait_for(r"\[EmulatorTest\] (\{.*fps.*\})", 10)
    board.send("back 500")
    ended = started and board.wait_for(r"\[TEST\] app ended", 5)
    time.sleep(1)
    # An app that is ended this way has no chance to stop the game itself
    wrong = sum(p != q for a, b in zip(home, board.screen(*middle)) for p, q in zip(a, b))
    report(ended and not wrong, "The back button ends it too", f"{wrong} pixels of the home screen are wrong" * bool(wrong))


def suite_frames(board, report, save):
    """Whole frames of an app one after the other, and squares that it draws over the last one without waiting. The same in
    both runtimes."""
    SQUARES, SIDE, RED = 8, 12, 0xF800  # as in the two apps
    for app, runtime in ("com.kryonos.frametest", "JavaScript"), ("com.kryonos.frametest.wasm", "WebAssembly"):
        board.run(app)
        match = board.wait_for(r"\[FrameTest\] (?:ms for (\d+) frames: (\d+)|no memory)", 60)
        if match and not match[1]:
            print(f"        {runtime}: no memory for a frame on this board")
            continue
        if not match:
            report(False, runtime, "did not finish")
            continue
        time.sleep(0.5)
        hidden = 0
        for i in range(SQUARES):
            rows = board.screen(board.width - 2 * SIDE, i * board.height // SQUARES, SIDE, SIDE)
            hidden += any(colour != RED for row in rows for colour in row)
        report(not hidden, f"{runtime}: what is drawn after a frame is over it",
               f"{hidden} of {SQUARES} squares are hidden" if hidden else f"{1000 * int(match[1]) / int(match[2]):.1f} frames a second")
        board.ask(f"tap {board.width // 2} {board.height // 2}")
        report(bool(board.wait_for(r"\[TEST\] app ended", 10)), "It ends")


def suite_leftovers(board, report, save):
    """An app switches Bluetooth and a PWM output on, creates a texture and ends. Afterwards both have to be off, and the
    place of the texture and the memory free. So has the memory of a 3D picture whose app is ended by the back button."""
    MARGIN = 4096  # what may stay taken, as after any app

    def memory(kind="heap"):
        return int(re.search(kind + r" (\d+)", board.ask("info"))[1])

    board.restart()
    time.sleep(1)
    before = memory("psram")
    board.ask("run /local/apps/com.kryonos.cube3d")
    time.sleep(3)
    during = memory("psram") if before else 0
    if not before:
        print("        no PSRAM for a 3D picture")
    elif board.send("back 500") and board.wait_for(r"\[TEST\] app ended", 5):
        time.sleep(1)
        after = memory("psram")
        report(after > before - 32768, "The memory of a 3D picture is free after its app", f"{before} bytes before, {during} meanwhile, {after} after")
    else:
        print("        no back button on this board")

    def ran(what):
        """What the app says about Bluetooth, the output, and the number of textures"""
        match = board.wait_for(rf"\[LeftoverTest\] {what} (\d) (\d) (\d)", 20)
        return (match[1] == "1", match[2] == "1", int(match[3])) if match else (None, None, None)

    app = "com.kryonos.leftovertest.wasm"
    board.run(app)
    if ran("found")[:2] != (False, False):  # from before. Then the app only switches them off
        board.run(app)
    on = ran("on")
    if on[0] is None:
        return report(False, "Bluetooth and a PWM output", "the app does not switch them on")
    board.wait_for(r"\[TEST\] app ended", 20)
    time.sleep(1)
    after = memory()
    board.ask(f"run /local/apps/{app}")  # without a restart
    found = ran("found")
    board.wait_for(r"\[TEST\] app ended", 20)
    time.sleep(1)
    if on[0]:
        report(found[0] is False, "Bluetooth is off after the app that has switched it on")
    if on[1]:
        report(found[1] is False, "The PWM output is off after it")
    report(found[2] == 0, "The place of its texture is free again")
    board.restart()
    time.sleep(1)
    fresh = memory()
    report(after > fresh - MARGIN, "Its memory is free again", f"{fresh} bytes after a start, {after} after the app")


def suite_bluetooth(board, report, save):
    """Bluetooth is switched on and off again and again in the settings. Every time it has to work, and to give its memory back. Then it
    is switched on without enough memory: the board has to refuse that, and to do it when the memory is there again."""
    TIMES = 4

    def memory():
        return int(re.search(r"heap (\d+)", board.ask("info"))[1])

    def switch():
        """Presses the button and returns what the board says about it."""
        low = board.height < 280  # as in SettingsUI::drawBluetooth()
        board.ask(f"tap {board.width // 2} {136 + 18 if low else 156 + 21}")
        match = board.wait_for(r"\[BluetoothEngine\] (Initialized|BLE radio turned OFF|Insufficient|Failed)", 20)
        time.sleep(0.8)  # until this press is over
        return match[1] if match else "no answer"

    board.restart()
    time.sleep(1)
    for text in "Settings", "Connections", "Bluetooth Settings":
        if not board.press(text):
            return report(False, f'"{text}" is on the screen')
        time.sleep(0.8)
    board.ask("light 5")  # a radio that starts and a bright display together need more current than some USB hubs can give
    left, said, needs = [], [], 0
    for _ in range(TIMES):
        before = memory()
        said.append(switch())
        if said[-1] == "Initialized":
            needs = max(needs, before - memory())
        said.append(switch())
        if said[-2:] != ["Initialized", "BLE radio turned OFF"]:
            break
        left.append(memory())
    works = len(left) == TIMES
    report(works, f"It can be switched on and off {TIMES} times", "" if works else ", ".join(said))
    if not works:
        return
    report(left[-1] > left[0] - 2048, "Its memory is free again every time", ", ".join(map(str, left)) + " bytes")
    board.ask(f"take {memory() - needs // 2}")
    said = switch()
    report(said in ("Insufficient", "Failed"), f"With half of the {needs} bytes that it needs it stays off", said)
    board.ask("take 0")
    report(switch() == "Initialized", "With the memory back it can be switched on")
    switch()
    report(memory() > left[-1] - 2048, "And its memory is free again", f"{memory()} bytes")
    board.restart()  # with the display as bright as before


def suite_webassembly(board, report, save):
    """The same benchmark twice. Compiled for another processor, or too large for this board, it is its .wasm that runs."""
    for app, what in (("com.kryonos.benchmark.wasm", "KryonBench 3D as .wasm"),
                      ("com.kryonos.benchmark.aot", "KryonBench 3D, compiled")):
        board.run(app)
        started = board.press("RUN ALL BENCHMARKS", 8)
        if not started and board.press("Run .wasm"):
            print("        not enough fast memory for the compiled program, the .wasm is offered")
            started = board.press("RUN ALL BENCHMARKS", 8)
        done = started and board.wait_for_text("BACK TO MENU", 120)
        if save and done:
            save_png(os.path.join(save, app.split(".", 2)[2].replace(".", "_") + ".png"),
                     board.screen(0, 0, board.width, board.height))
        board.ask(f"tap {board.width - 15} 12")
        ended = board.wait_for(r"\[TEST\] app ended", 10)
        report(bool(done and ended), what, "" if done and ended else "does not end" if done else "did not finish")


def suite_screens(board, report, save):
    board.restart()
    SETTINGS = 1

    def press(text, seconds=3):
        """Presses a text and returns the page the system shows afterwards, or None if the text is not there."""
        before = board.state()
        end = time.time() + seconds
        while board.ask("press " + text) is None:  # the page may still be drawing
            if time.time() > end:
                return None
        while time.time() < end:
            time.sleep(0.2)
            if board.state() != before:
                break
        time.sleep(0.4)
        return board.state()

    if press("Settings") != SETTINGS:
        return report(False, "Settings opens")
    display = ("Display, Sound",) * 2 if board.ask("find Display, Sound") else ("Display Settings", "Display")
    low = ("Connections", display[0], "Keyboard Light", "Battery & Power", "Manage Apps",
           "Permissions Mgr", "Time & Region", "About Device", "Backup & Restore", "System Updates")
    tall = ("Connections", display[1], "Keyboard", "Battery", "Apps",
            "Permissions", "Time", "About", "Backup", "Updates")
    for page in low if board.height < 280 else tall:  # as SettingsUI::draw() labels them
        opened = press(page, 6)
        if opened in (None, SETTINGS):
            report(False, page, "is not there" if opened is None else "does not open")
            continue
        back = press("BACK", 20)
        report(back == SETTINGS, page, "" if back == SETTINGS else "no BACK button" if back is None else "BACK does not react")
        if save or back != SETTINGS:
            name = re.sub(r"[^a-z]+", "_", page.lower())
            save_png(os.path.join(save or ".", f"{name}.png"), board.screen(0, 0, board.width, board.height))
        if back != SETTINGS:
            board.restart()
            press("Settings")
    report(press("EXIT") == 0, "EXIT leads home")

    if board.ask("back") is None:
        print("  no back button on this board")
        return

    def back():
        """Presses the button and returns the page that is shown afterwards."""
        time.sleep(0.3)
        board.ask("back")
        time.sleep(1)
        return board.state()

    pages = press("Settings"), press(low[7] if board.height < 280 else tall[7], 6), back(), back(), back()
    report(pages[0] == SETTINGS and pages[1] not in (None, SETTINGS) and pages[2:] == (SETTINGS, 0, 0),
           "The back button leads from a page to the settings, home, and no further", "states " + " ".join(map(str, pages)))
    for app, what in (("com.kryonos.permissiontest", "a JavaScript app"), ("com.kryonos.benchmark.wasm", "a WebAssembly app")):
        board.ask(f"run /local/apps/{app}")
        time.sleep(3)
        board.send("back 500")  # the app may have ended before the answer comes
        ended = board.wait_for(r"\[TEST\] app ended", 5)
        report(ended, "The back button ends " + what, "" if ended else "it goes on")
        if not ended:
            board.restart()


def suite_keys(board, report, save):
    """The back key has to lead from each page of the settings where the BACK button on it leads, and out of the help."""
    low = board.height < 280
    pages = [(page,) for page in (("Keyboard Light", "Battery & Power", "Time & Region", "About Device", "Backup & Restore", "System Updates")
                                  if low else ("Keyboard", "Battery", "Time", "About", "Backup", "Updates"))]
    pages += [("Permissions Mgr" if low else "Permissions",), ("Connections",), ("Connections", "WiFi Settings"),
              ("Connections", "Bluetooth Settings"), ("Connections", "GPS Location Services"),
              ("Connections", "WiFi Settings", "Saved (" if low else "Saved Networks ("),
              ("Manage Apps" if low else "Apps",), ("Manage Apps" if low else "Apps", "Manage Apps"),
              ("Manage Apps" if low else "Apps", "Default apps > Home app")]

    def after(command, seconds=20):
        """The page that is shown after it, or None if the board could not do it"""
        before, end = board.state(), time.time() + seconds
        while board.ask(command) is None:  # the page may still be drawing
            if time.time() > end:
                return None
        for _ in range(8):
            time.sleep(0.2)
            if board.state() != before:
                break
        time.sleep(0.3)
        return board.state()

    def walk(page):
        """Opens it from the home screen. Returns whether it is there."""
        for _ in range(4):
            if board.state() == 0:
                break
            after("key back")
        else:
            board.restart()
        return after("press Settings") and all(after("press " + text, 6) for text in page)

    board.restart()
    for page in pages:
        led = []
        for way in "press BACK", "key back":
            if not walk(page):
                break
            led.append((board.state(), after(way)))
        if len(led) < 2:
            print(f"        {' > '.join(page)}: cannot be opened at the moment")
            continue
        report(led[0] == led[1] and led[0][0] != led[0][1], " > ".join(page),
               "" if led[0] == led[1] else f"from {led[0][0]} the button leads to {led[0][1]}, the key to {led[1][1]}")

    board.restart()  # the help has pages inside of it: Enter leads to a text in three steps, the back key home in four
    page = after("press Help")
    for _ in range(3):
        after("key enter")
    text = page and board.state() == page and board.ask("find DN") is not None and board.ask("find SEL") is None
    for _ in range(4):
        after("key back")
    report(text and board.state() == 0, "Help: Enter leads to a text, and the back key home",
           "" if text and board.state() == 0 else "the back key does not lead out" if text else "there is no text")

    # A search for networks ends in a list that stays until somebody closes it. The key of the console does not reach it
    if board.ask("back 1") is None:
        return
    board.ask("light 5")  # the radio and a bright display together need more than some USB hubs give
    if not (walk(("Connections", "WiFi Settings")) and board.press("Scan Nearby") and board.wait_for_text("Select Network", 20)):
        print("        The list of networks: there is none at the moment")
        return
    page = board.state()
    board.ask("back")
    time.sleep(1)
    report(board.state() == page and board.ask("find Select Network") is None, "The back button closes the list of networks")


def loudness(samples):
    middle = sum(samples) / len(samples)
    return math.sqrt(sum((s - middle) ** 2 for s in samples) / len(samples))


def purity(samples, frequency, rate):
    """Which part of the sound is a sine of this frequency: 0 to 1 (Goertzel's algorithm)."""
    middle = sum(samples) / len(samples)
    k = 2 * math.cos(2 * math.pi * frequency / rate)
    s1 = s2 = energy = 0.0
    for sample in samples:
        s1, s2 = (sample - middle) + k * s1 - s2, s1
        energy += (sample - middle) ** 2
    return 2 * (s1 * s1 + s2 * s2 - k * s1 * s2) / (len(samples) * energy) if energy else 0.0


def sections(samples, rate, frequencies):
    """How long each of the frequencies can be heard, in ms, looking at 5 ms at a time."""
    step = rate // 200
    result = dict.fromkeys(frequencies, 0)
    for i in range(0, len(samples) - step + 1, step):
        piece = samples[i:i + step]
        if loudness(piece) > 100:
            best = max(frequencies, key=lambda f: purity(piece, f, rate))
            if purity(piece, best, rate) > 0.7:
                result[best] += 5
    return result


def wav(rate, parts):
    """A mono WAV file with one tone after the other, each given as (frequency, ms)."""
    samples = array.array("h")
    for frequency, ms in parts:
        samples.extend(round(8000 * math.sin(2 * math.pi * frequency * i / rate)) for i in range(rate * ms // 1000))
    if sys.byteorder == "big":
        samples.byteswap()
    data = samples.tobytes()
    return (b"RIFF" + struct.pack("<I", 36 + len(data)) + b"WAVEfmt " +
            struct.pack("<IHHIIHH", 16, 1, 1, rate, rate * 2, 2, 16) + b"data" + struct.pack("<I", len(data)) + data)


def suite_volume(board, report, save):
    """The volume in the settings: what a sound is like at half of it, after a restart, and switched off."""
    def level():
        if not (recorded := board.sound(400, "tone 1000 300")):
            return None
        rate, played, _ = recorded
        parts = [loudness(played[i:i + rate // 50]) for i in range(0, len(played) - rate // 50, rate // 50)]
        return sorted(parts)[-5]  # of 20 ms in the tone, without its ends

    def choose(name):
        for text in "Settings", "Display, Sound":
            board.press(text)
            time.sleep(0.5)
        return board.press(name, 3)

    def volume(expected):
        """Is it the volume now? A press is handled a moment after its answer."""
        end = time.time() + 3
        while board.ask("volume") != expected:
            if time.time() > end:
                return False
            time.sleep(0.1)
        return True

    board.restart()
    time.sleep(4.5)
    full = level()
    report(bool(choose("50%")) and volume("50"), "The settings change the volume")
    half = level()
    board.restart()
    time.sleep(4.5)
    kept = level()
    report(volume("50"), "It is kept over a restart")
    report(bool(choose("Off")) and volume("0"), "They switch the sound off")
    off = level()
    if full is None:
        print("  no sound on this board, or none that comes back")
        return
    report(0.23 < half / full < 0.27 and abs(kept - half) < half * 0.02 and off < 5, "Half of it is a quarter of the level, and Off is silent",
           f"levels {full:.0f}, {half:.0f}, {kept:.0f} after a restart, {off:.0f}")


def suite_sound(board, report, save):
    slow, mp3 = "/local/test_tones.wav", "/local/test_tone.mp3"
    board.put(wav(24000, [(600, 400), (1500, 100)]), slow)
    with open(os.path.join(TESTS, "sounds", "tone_800hz.mp3"), "rb") as f:
        board.put(f.read(), mp3)
    board.restart()
    time.sleep(4.5)  # the start-up sound lasts 3.8 s
    silence = board.sound(200)
    if not silence:
        print("  no sound on this board, or none that comes back")
        return
    rate, played, heard = silence
    report(loudness(played) < 5, "silence", f"level {loudness(played):.0f}")

    # The first tone comes after a sound of 24 kHz, like the one at every start
    for frequency in (880, 440, 1700):
        rate, played, heard = board.sound(800, f"tone {frequency} 500")
        lasts = sections(played, rate, (frequency, frequency * 24000 / 44100))
        report(480 <= lasts[frequency] <= 520, f"tone of {frequency} Hz for 500 ms",
               ", ".join(f"{f:.0f} Hz for {ms} ms" for f, ms in lasts.items() if ms) or "not heard")

    rate, played, heard = board.sound(900, slow)
    lasts = sections(played, rate, (600, 1500))
    report(abs(rate - 24000) < 240 and lasts[600] >= 380 and lasts[1500] >= 90, "WAV of 24 kHz to its end",
           f"at {rate} Hz: {lasts[600]} of 400 ms and {lasts[1500]} of the last 100 ms")

    rate, played, heard = board.sound(900, mp3)
    lasts = sections(played, rate, (800, 800 * 24000 / 44100))
    report(abs(rate - 44100) < 441 and lasts[800] >= 480, "MP3 of 44.1 kHz after it", f"at {rate} Hz: {lasts[800]} of 500 ms")

    rate, played, heard = board.sound(400, "notification")
    lasts = sections(played, rate, (2200, 2200 * 24000 / 44100))
    report(60 <= lasts[2200] <= 100, "A notification with a sound", f"2200 Hz for {lasts[2200]} ms")

    # Whether a speaker is connected is not known here, so this is no failure. Small ones are loudest at 3 kHz.
    rate, played, heard = board.sound(800, "tone 3000 500")
    middle = heard[len(heard) // 3:len(heard) * 2 // 3]
    print(f"        the microphone hears the tone: {100 * purity(middle, 3000, rate):.0f} % of a level of {loudness(middle):.0f}")


def suite_mistakes(board, report, save):
    """What goes wrong in an app has to end in an error or in nothing, but never in a system that stands still. Each part is a
    start of the app. If one fails, the board is restarted for the next one."""
    APP = "com.kryonos.mistaketest"
    LONGEST = 1500  # ms for one drawing function with an absurd number
    MARGIN = 4096   # bytes that may stay taken, as after any app

    def start(part):
        board.copy(part.encode(), f"/local/apps/{APP}/part.txt")
        board.ask(f"run /local/apps/{APP}")

    def said(pattern, seconds):
        return board.wait_for(r"\[MistakeTest\] " + pattern, seconds)

    def ended(seconds=5):
        return board.wait_for(r"\[TEST\] app ended", seconds) is not None

    def numbers():
        start("numbers")
        name = "nothing"
        while match := said(r"(?:draws (\w+)|longest (\d+) ms, (\w+))", 20):
            if match[2]:
                return int(match[2]) <= LONGEST and ended(), f"{match[2]} ms at most, in {match[3]}()"
            name = match[1]
        return False, f"{name}() does not come back"

    def depths():
        start("depths")
        name = "nothing"
        while match := said(r"(?:tries (\w+)|depths (\d+), errors (\d+))", 60):
            if match[2]:
                return match[2] == match[3] and ended(), f"{match[3]} of {match[2]} end in an error"
            name = match[1]
        return False, f"it does not come back from {name}"

    def pins():
        start("pins")
        match = said(r"pins (\d+), taken (.*)", 10)
        return bool(match) and match[2] == "none" and ended(), f"{match[1]} pins, taken: {match[2]}" if match else "no answer"

    def left(part):
        start(part)
        if not said("waits", 10):
            return False, "the app does not start"
        time.sleep(1)
        if board.ask("back 300") is None:  # the corner is for boards without that button
            board.ask(f"tap {board.width - 15} 15 300")
        return ended(), ""

    def memory():
        def free():
            return int(re.search(r"heap (\d+)", board.ask("info"))[1])
        start("nothing")  # the first app after a start may leave something behind for good. That is not meant here
        said("no such part", 10)
        ended()
        time.sleep(1)
        before = free()
        start("memory")
        if not board.wait_for("OUT OF MEMORY", 120):
            return False, "no message"
        time.sleep(1)
        board.ask(f"tap {board.width - 20} 15")  # the X of the message
        if not ended():
            return False, "the message does not close"
        time.sleep(1)
        after = free()
        return after > before - MARGIN, f"{before} bytes before, {after} after"

    def little_memory(app, bytes_left, held=0):
        """Starts an app while only that much internal memory is free, as with WiFi and Bluetooth in use. If asked for,
        the back button is still held for that many ms"""
        too_much = int(re.search(r"heap (\d+)", board.ask("info"))[1]) - bytes_left
        if board.ask(f"take {too_much}") is None:
            raise BoardError(f"{too_much} bytes cannot be taken away")
        if held:
            board.ask(f"back {held}")
        board.ask(f"run /local/apps/{app}")

    def task():
        little_memory("com.kryonos.frametest.wasm", 16000)
        refused = board.wait_for("Failed to create pthread", 5)
        time.sleep(1)
        message = board.state() == 2  # it stays until somebody closes it
        board.ask("take 0")
        if not refused:
            return False, "the app has started"
        if not message:
            return False, "no message"
        board.ask(f"tap {board.width - 20} 15")
        return ended(), ""

    def held():
        if board.ask("back 1") is None:
            return None, "no back button on this board"
        little_memory("com.kryonos.frametest.wasm", 16000, held=1500)
        refused = board.wait_for("Failed to create pthread", 5)
        time.sleep(2.5)
        message = board.state() == 2
        board.ask("take 0")
        if not refused:
            return False, "the app has started"
        if not message:
            return False, "it closes the message"
        board.ask("back")
        return ended(), ""

    def game():
        little_memory("com.kryonos.emulatortest", 8000)
        match = board.wait_for(r'\[EmulatorTest\] .*"started":(\w+)', 15)
        board.ask("take 0")
        time.sleep(1)
        if board.state() == 2:
            board.ask(f"tap {board.width // 2} {board.height // 2}")  # ends the game, and the app with it
        return bool(match) and match[1] == "false", f"started: {match[1]}" if match else "no answer"

    def network():
        start("network")
        match = said(r"server (\w+)", 20)
        return bool(match) and match[1] == "true" and ended(), "" if match else "no answer"

    def dialog(part, expected):
        start(part)
        if not said("asks", 10):
            return False, "the app does not start"
        time.sleep(1.2)
        if board.ask("back 250") is None:
            return None, "no back button on this board"
        answer = said("answer (.*)", 5)
        if not answer:
            return False, "it stays open"
        if not said("goes on", 5):
            return False, "the app behind it ends, too"
        return answer[1] == expected and ended(), f"the answer is {answer[1]}"

    board.restart()
    board.ask(f"permissions {APP} none")
    for what, check in (("Drawing with absurd numbers", numbers), ("Pins that an app cannot have", pins),
                        ("Calls within calls without an end", depths),
                        ("An endless delay() can be left", lambda: left("delay")),
                        ("An endless delayMicroseconds() can be left", lambda: left("delayMicroseconds")),
                        ("An app that only waits can be left", lambda: left("loop")),
                        ("An app that only computes can be left", lambda: left("compute")),
                        ("An app that catches every error can be left", lambda: left("computeAndCatch")),
                        ("An app that takes all the memory ends with a message", memory),
                        ("A WebAssembly app without memory for its task says so", task),
                        ("A back button that is still held does not close that message", held),
                        ("A game without memory for its tasks is not started", game),
                        ("A server and a WebSocket before WiFi was ever on", network),
                        ("The back button closes the file dialog", lambda: dialog("file", "null")),
                        ("The back button closes the keyboard", lambda: dialog("text", '"kept"')),
                        ('The back button means "Deny"', lambda: dialog("permission", '"denied"'))):
        try:
            good, details = check()
        except BoardError as error:
            good, details = False, str(error)
        if good is None:
            print(f"        {what}: {details}")
        else:
            report(bool(good), what, details)
        if not good:
            time.sleep(5)  # it may be restarting already
            board.restart()
        time.sleep(1)


# Each with the test apps that it needs
SUITES = {"screens": (suite_screens, "com.kryonos.permissiontest", "com.kryonos.benchmark.wasm"),
          "home": (suite_home,),
          "keys": (suite_keys,),
          "images": (suite_images, "com.kryonos.imagetest"),
          "installer": (suite_installer, "com.kryonos.imagetest"),
          "api": (suite_api, "com.kryonos.apitest"),
          "crypto": (suite_crypto, "com.kryonos.cryptotest"),
          "notifications": (suite_notifications, "com.kryonos.notificationtest", "com.kryonos.notificationtest.wasm"),
          "permissions": (suite_permissions, "com.kryonos.permissiontest"),
          "sound": (suite_sound,),
          "volume": (suite_volume,),
          "microphone": (suite_microphone, "com.kryonos.microphonetest"),
          "benchmark": (suite_benchmark, "com.kryonos.benchmark"),
          "emulator": (suite_emulator, "com.kryonos.emulatortest"),
          "frames": (suite_frames, "com.kryonos.frametest", "com.kryonos.frametest.wasm"),
          "bluetooth": (suite_bluetooth,),
          "leftovers": (suite_leftovers, "com.kryonos.leftovertest.wasm", "com.kryonos.cube3d"),
          "webassembly": (suite_webassembly, "com.kryonos.benchmark.wasm", "com.kryonos.benchmark.aot"),
          "mistakes": (suite_mistakes, "com.kryonos.mistaketest", "com.kryonos.frametest.wasm", "com.kryonos.emulatortest")}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("suites", nargs="*", metavar="suite", choices=[*SUITES, []], help=", ".join(SUITES))
    parser.add_argument("--port", required=True)
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--save", metavar="FOLDER", help="keep every picture that was compared, and the board's output")
    arguments = parser.parse_args()
    names = arguments.suites or list(SUITES)
    if arguments.save:
        os.makedirs(arguments.save, exist_ok=True)
    log = open(os.path.join(arguments.save, "serial.log"), "w", encoding="utf-8") if arguments.save else None

    signal.signal(signal.SIGTERM, lambda *_: sys.exit(1))  # so that the end below is reached then, too
    report = Report()
    board = Board(arguments.port, arguments.baud, log)
    volume = None
    try:
        print(board.restart())
        volume = board.ask("volume")  # the user's. The tests compare levels, so they need all of it
        for name in names:
            for app in SUITES[name][1:]:
                board.install(app)
        for name in names:
            print(name)
            try:
                if volume:
                    board.ask("volume 100")
                SUITES[name][0](board, report, arguments.save)
            except BoardError as error:
                report(False, name, str(error))
    except BoardError as error:
        report(False, "board", str(error))
    finally:  # whatever happened: no test app goes on
        try:
            if volume:
                board.ask("volume " + volume)
            board.restart()
        except BoardError as error:
            report(False, "board", str(error))
    print(f"{report.failed} failed" if report.failed else "Everything passed")
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
