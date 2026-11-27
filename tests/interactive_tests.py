#!/usr/bin/env python3
"""
Tests the interactive parts of the shell: the line editor (arrow keys, history,
TAB completion), Ctrl-C / Ctrl-Z / Ctrl-D and job control.

The shell runs inside a pseudo-terminal (pty), so it behaves exactly as if a
person were typing into a real terminal.

Usage:  python3 tests/interactive_tests.py      (or: make test)
"""
import os
import pty
import re
import select
import shutil
import signal
import sys
import tempfile
import time

SHELL = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "shell"))

# Keys, as the terminal sends them to the program
ENTER = "\r"
UP = "\x1b[A"
DOWN = "\x1b[B"
LEFT = "\x1b[D"
END = "\x1b[F"
BACKSPACE = "\x7f"
TAB = "\t"
CTRL_C = "\x03"
CTRL_D = "\x04"
CTRL_Z = "\x1a"

COLOUR_AND_CURSOR_CODES = re.compile(r"\x1b\[[0-9;]*[A-Za-z]")


class Terminal:
    """Runs the shell in a pseudo-terminal, so we can type keys and read the screen."""

    def __init__(self, folder):
        self.pid, self.fd = pty.fork()
        if self.pid == 0:
            # Child process: becomes the shell.
            os.chdir(folder)
            os.environ["HOME"] = folder   # keeps the history file inside the test folder
            os.execv(SHELL, [SHELL])
        self.output = ""

    def screen(self):
        """The output since the last key press, without colour and cursor codes."""
        return COLOUR_AND_CURSOR_CODES.sub("", self.output)

    def type(self, keys):
        """Sends key presses to the shell and forgets the output seen so far."""
        self.output = ""
        os.write(self.fd, keys.encode())

    def screen_after(self, marker):
        """The part of the screen after the last `marker` ("" if the marker isn't there)."""
        screen = self.screen()
        position = screen.rfind(marker)
        if position == -1:
            return ""
        return screen[position + len(marker):]

    def wait_for(self, text, after=None, timeout=5):
        """Waits until `text` appears on the screen (only looking after `after`, if given).
        Returns False after `timeout` seconds."""
        end_time = time.time() + timeout
        while True:
            if after is None:
                visible = self.screen()
            else:
                visible = self.screen_after(after)
            if text in visible:
                return True
            time_left = end_time - time.time()
            if time_left <= 0:
                return False
            ready, _, _ = select.select([self.fd], [], [], time_left)
            if ready:
                try:
                    self.output += os.read(self.fd, 4096).decode(errors="replace")
                except OSError:
                    return False   # the shell has exited

    def run(self, command):
        """Types a command, waits until it has finished and the next prompt is
        shown, and returns the screen. A marker is printed after the command;
        "tr" makes it lower case, so it can't be confused with the typed text."""
        self.type(command + " ; echo FINISHED | tr A-Z a-z" + ENTER)
        self.wait_for("> ", after="finished")
        return self.screen()

    def has_exited(self, timeout=3):
        end_time = time.time() + timeout
        while time.time() < end_time:
            pid, _ = os.waitpid(self.pid, os.WNOHANG)
            if pid != 0:
                return True
            time.sleep(0.05)
        return False

    def close(self):
        try:
            os.kill(self.pid, signal.SIGKILL)
            os.waitpid(self.pid, 0)
        except (ProcessLookupError, ChildProcessError):
            pass


passed = 0
failed = 0


def check(terminal, name, ok):
    global passed, failed
    if ok:
        passed += 1
        return
    failed += 1
    print("FAIL:", name)
    print("  screen:", repr(terminal.screen()[-300:]))


def main():
    folder = tempfile.mkdtemp()
    with open(os.path.join(folder, "alpha.txt"), "w") as f:
        f.write("a\n")
    with open(os.path.join(folder, "alnum.txt"), "w") as f:
        f.write("b\n")
    with open(os.path.join(folder, "unique_file.txt"), "w") as f:
        f.write("unique content\n")
    os.mkdir(os.path.join(folder, "subdir"))

    t = Terminal(folder)
    background_pids = []
    try:
        check(t, "prompt appears", t.wait_for("> "))

        # ----- typing and editing -----
        t.type("echo hello | tr a-z A-Z" + ENTER)
        check(t, "type a command and press Enter", t.wait_for("HELLO"))

        t.type("echo abX" + BACKSPACE + "c | tr a-z A-Z" + ENTER)
        check(t, "Backspace", t.wait_for("ABC"))

        t.type("echo xz" + LEFT + "y" + END + " | tr a-z A-Z" + ENTER)
        check(t, "LEFT arrow, insert in the middle, END", t.wait_for("XYZ"))

        # ----- history -----
        t.type(UP + ENTER)
        check(t, "UP runs the last command again", t.wait_for("XYZ"))

        t.type(UP + UP + ENTER)
        check(t, "UP twice runs an older command", t.wait_for("ABC"))

        t.type("echo typed" + UP + DOWN + " | tr a-z A-Z" + ENTER)
        check(t, "DOWN brings back the unfinished line", t.wait_for("TYPED"))

        t.type(UP + " | tr T X" + ENTER)
        check(t, "a command from history can be edited", t.wait_for("XYPED"))

        # ----- TAB completion -----
        t.type("cat uni" + TAB + ENTER)
        check(t, "TAB completes a file name", t.wait_for("unique content"))

        t.type("cat a" + TAB)
        check(t, "TAB fills in the shared part", t.wait_for("cat al"))
        t.type(TAB)
        check(t, "TAB lists all matches", t.wait_for("alnum.txt  alpha.txt"))
        t.type(CTRL_C)
        t.wait_for("^C")

        t.type("ech" + TAB + "hi | tr a-z A-Z" + ENTER)
        check(t, "TAB completes a command name", t.wait_for("HI"))

        t.type("cd sub" + TAB + ENTER)
        check(t, "TAB completes a folder name", t.wait_for(":~/subdir>"))
        t.type("cd" + ENTER)
        t.wait_for(":~>")

        # ----- Ctrl-C at the prompt -----
        t.type("half typed" + CTRL_C)
        t.wait_for("^C")
        screen = t.run("echo ok | tr a-z A-Z")
        check(t, "Ctrl-C throws away the typed line", "OK" in screen and "not found" not in screen)

        # ----- Ctrl-Z, jobs, fg -----
        t.type("sleep 30" + ENTER)
        time.sleep(0.5)
        t.type(CTRL_Z)
        check(t, "Ctrl-Z stops the running job", t.wait_for("Stopped  sleep 30"))

        screen = t.run("jobs")
        check(t, "jobs lists the stopped job", "Stopped  sleep 30" in screen)

        t.type("fg" + ENTER)
        t.wait_for("sleep 30")
        time.sleep(0.5)
        t.type(CTRL_C)
        t.wait_for("^C")
        time.sleep(0.3)
        screen = t.run("jobs")
        check(t, "fg + Ctrl-C ends the job", "sleep 30" not in screen.replace("jobs ;", ""))

        # ----- Ctrl-C only reaches the foreground job -----
        screen = t.run("sleep 40 &")
        found = re.search(r"\[\d+\] (\d+)", screen)
        if found:
            background_pids.append(int(found.group(1)))
        t.type("sleep 41" + ENTER)
        time.sleep(0.5)
        t.type(CTRL_C)
        t.wait_for("^C")
        time.sleep(0.3)
        screen = t.run("jobs")
        check(t, "Ctrl-C does not kill background jobs", "Running  sleep 40" in screen)

        # ----- Ctrl-D (the last t.run() waited for the prompt) -----
        t.type(CTRL_D)
        check(t, "Ctrl-D prints exit", t.wait_for("exit"))
        check(t, "Ctrl-D ends the shell", t.has_exited())
    finally:
        t.close()
        for pid in background_pids:
            try:
                os.kill(pid, signal.SIGKILL)
            except ProcessLookupError:
                pass
        shutil.rmtree(folder, ignore_errors=True)

    print(f"{passed} passed, {failed} failed (interactive)")
    sys.exit(1 if failed else 0)


if __name__ == "__main__":
    main()
