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
    images      com.kryonos.imagetest: every picture is compared pixel by pixel with the same pattern
    api         com.kryonos.apitest
    crypto      com.kryonos.cryptotest
    benchmark   com.kryonos.benchmark, only reports the scores

The exit code is 0 when everything passed. Needs pyserial.
"""

import argparse
import base64
import json
import os
import re
import struct
import sys
import time
import zlib

import serial

APPS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "test")
START = 30  # seconds a board may take to start
TRANSFER_BLOCK = 64  # bytes, as in src/Kernel/Services/TestConsole.cpp


class BoardError(Exception):
    pass


class Board:
    """The board's end of the serial line: one command, one answer, and whatever else is printed meanwhile."""

    def __init__(self, port, baud, log):
        self.serial = serial.Serial()
        self.serial.port, self.serial.baudrate, self.serial.timeout = port, baud, 0.05
        self.serial.dtr = self.serial.rts = False  # or opening the port would hold the chip in reset
        self.serial.open()
        self.log = log
        self.rest = b""
        self.number = 0

    def lines(self, seconds):
        """The lines the board prints within the given time."""
        end = time.time() + seconds
        while time.time() < end:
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
        try:
            self.serial.write(f"#{self.number} {command}\n".encode())
        except serial.SerialException:
            pass  # lines() opens the port again, and the command is repeated
        return rf"\[TEST\] #{self.number} (ok|failed)(.*)"

    def ask(self, command, attempts=5):
        """Sends a command and returns the text after "ok", or None if the board could not do it."""
        for attempt in range(attempts):
            match = self.wait_for(self.send(command, again=attempt > 0), 4)
            if match:
                return match[2].strip() if match[1] == "ok" else None
        raise BoardError(f'no answer to "{command}"')

    def restart(self):
        self.serial.rts = True
        time.sleep(0.15)
        self.serial.rts = False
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

    def install(self, app):
        """Copies a test app to the board, only the files that differ. Returns True if there were any."""
        changed = False
        for folder, _, files in os.walk(os.path.join(APPS, app)):
            for file in sorted(files):
                with open(os.path.join(folder, file), "rb") as f:
                    data = f.read()
                inside = os.path.relpath(os.path.join(folder, file), APPS).replace(os.sep, "/")
                path = "/local/apps/" + inside
                if self.ask("check " + path) == f"{len(data)} {zlib.crc32(data)}":
                    continue
                changed = True
                print(f"  copying {inside}")
                for _ in range(3):
                    if self.copy(data, path):
                        break
                else:
                    raise BoardError(f"{inside} could not be copied")
        return changed

    def copy(self, data, path):
        if not self.wait_for(self.send(f"receive {path} {len(data)}"), 5):
            return False
        for offset in range(0, len(data), TRANSFER_BLOCK):
            self.serial.write(data[offset:offset + TRANSFER_BLOCK])
            match = self.wait_for(rf"\[TEST\] #{self.number} (ok|failed)", 5)
            if not match or match[1] == "failed":
                return False
        return self.ask("check " + path) == f"{len(data)} {zlib.crc32(data)}"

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
        board.ask("tap 5 5")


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
            time.sleep(0.4)
            answer = board.send("press Allow Once")  # there may be another one
    report(False, "API suite", "did not finish")


def suite_crypto(board, report, save):
    board.run("com.kryonos.cryptotest")
    speed = board.wait_for(r"\[CryptoTest\] Benchmark: (.*)", 20)
    match = board.wait_for(r"\[CryptoTest\] Decrypted Text: .*Match: (\w+)", 20)
    report(speed is not None, "SHA-256", speed[1] if speed else "did not finish")
    report(match is not None and match[1] == "true", "AES-256-CBC there and back")


def suite_benchmark(board, report, save):
    board.run("com.kryonos.benchmark")
    match = board.wait_for(r"\[KryonBench\] (.*)", 120)
    report(match is not None, "KryonBench 3D", match[1] if match else "did not finish")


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
    low = ("Connections", "Display Settings", "Keyboard Light", "Battery & Power", "Manage Apps",
           "Permissions Mgr", "Time & Region", "About Device", "Backup & Restore", "System Updates")
    tall = ("Connections", "Display", "Keyboard", "Battery", "Apps",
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


SUITES = {"screens": (suite_screens, None), "images": (suite_images, "com.kryonos.imagetest"),
          "api": (suite_api, "com.kryonos.apitest"), "crypto": (suite_crypto, "com.kryonos.cryptotest"),
          "benchmark": (suite_benchmark, "com.kryonos.benchmark")}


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

    report = Report()
    board = Board(arguments.port, arguments.baud, log)
    try:
        print(board.restart())
        for name in names:
            if SUITES[name][1]:
                board.install(SUITES[name][1])
        for name in names:
            print(name)
            try:
                SUITES[name][0](board, report, arguments.save)
            except BoardError as error:
                report(False, name, str(error))
        board.restart()
    except BoardError as error:
        report(False, "board", str(error))
    print(f"{report.failed} failed" if report.failed else "Everything passed")
    return 1 if report.failed else 0


if __name__ == "__main__":
    sys.exit(main())
