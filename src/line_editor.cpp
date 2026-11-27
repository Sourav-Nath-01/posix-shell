// A small line editor built on termios (a replacement for GNU readline). See line_editor.h.
//
// How it works: the terminal is put in raw mode, so we get every key press at once.
// We keep the typed text in `buffer` and, after every key, draw the prompt and the
// text again using ANSI escape codes (e.g. "\x1b[J" clears the screen below the cursor).
#include "line_editor.h"
#include "completer.h"
#include "history.h"
#include <cerrno>
#include <iostream>
#include <poll.h>
#include <sys/ioctl.h>
#include <unistd.h>
using namespace std;

// ---------- key codes ----------
// Normal keys are their ASCII code. Ctrl + a letter gives 1..26 (Ctrl-A = 1, Ctrl-B = 2 ...).
const int CTRL_A = 1;
const int CTRL_C = 3;
const int CTRL_D = 4;
const int CTRL_E = 5;
const int CTRL_H = 8;       // some terminals send this for Backspace
const int TAB_KEY = 9;
const int ENTER_LF = 10;    // '\n'
const int CTRL_L = 12;
const int ENTER_CR = 13;    // '\r' (what Enter sends in raw mode)
const int CTRL_U = 21;
const int ESCAPE = 27;
const int BACKSPACE = 127;

// Special keys get numbers above 255, so they can't be mixed up with normal characters.
const int KEY_UP = 1000;
const int KEY_DOWN = 1001;
const int KEY_RIGHT = 1002;
const int KEY_LEFT = 1003;
const int KEY_HOME = 1004;
const int KEY_END = 1005;
const int KEY_DELETE = 1006;
const int KEY_UNKNOWN = 1007;

// More matches than this are not listed (pressing TAB on an empty line would list thousands).
const size_t MAX_MATCHES_TO_LIST = 100;

// ---------- small helpers ----------

// Writes text straight to the terminal (not through cout's buffer).
static void writeText(const string& text) {
    size_t written = 0;
    while (written < text.size()) {
        ssize_t result = write(STDOUT_FILENO, text.c_str() + written, text.size() - written);
        if (result <= 0) {
            return;   // can't write to the terminal: give up
        }
        written += result;
    }
}

// Reads one byte from the keyboard. Returns false if the input is closed.
static bool readByte(char& byte) {
    while (true) {
        ssize_t result = read(STDIN_FILENO, &byte, 1);
        if (result == 1) {
            return true;
        }
        if (result < 0 && errno == EINTR) {
            continue;   // interrupted by a signal: try again
        }
        return false;
    }
}

// Reads one byte, but only if it arrives within 100 ms. The bytes of an escape
// sequence (like UP = ESC [ A) arrive together; a single ESC key press has nothing after it.
static bool readByteWithTimeout(char& byte) {
    struct pollfd input;
    input.fd = STDIN_FILENO;
    input.events = POLLIN;
    input.revents = 0;
    if (poll(&input, 1, 100) <= 0) {
        return false;
    }
    return readByte(byte);
}

// Width of the terminal in characters.
static int terminalWidth() {
    struct winsize size;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &size) == 0 && size.ws_col > 0) {
        return size.ws_col;
    }
    return 80;
}

// How many characters the text takes on screen. Colour codes like "\x1b[32m" take none.
static int visibleLength(const string& text) {
    int length = 0;
    bool insideColourCode = false;
    for (char c : text) {
        if (c == '\x1b') {
            insideColourCode = true;
        } else if (insideColourCode) {
            bool isLetter = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
            if (isLetter) {
                insideColourCode = false;   // a colour code ends with a letter, e.g. 'm'
            }
        } else {
            length++;
        }
    }
    return length;
}

// The longest beginning that all words share: {"alpha.txt", "alnum.txt"} -> "al"
static string commonPrefix(const vector<string>& words) {
    string prefix = words[0];
    for (const string& word : words) {
        size_t length = 0;
        while (length < prefix.size() && length < word.size() && prefix[length] == word[length]) {
            length++;
        }
        prefix = prefix.substr(0, length);
    }
    return prefix;
}

// The name to show in a list of matches: "src/main.cpp" -> "main.cpp", "src/lib/" -> "lib/"
static string displayName(const string& match) {
    string withoutLastSlash = match;
    bool isFolder = (!match.empty() && match.back() == '/');
    if (isFolder) {
        withoutLastSlash = match.substr(0, match.size() - 1);
    }

    size_t slash = withoutLastSlash.rfind('/');
    if (slash == string::npos) {
        return match;
    }
    return match.substr(slash + 1);
}

// ---------- raw mode ----------

RawModeGuard::RawModeGuard() {
    tcgetattr(STDIN_FILENO, &originalSettings);

    struct termios raw = originalSettings;
    raw.c_lflag &= ~ECHO;     // don't print the keys (we draw the line ourselves)
    raw.c_lflag &= ~ICANON;   // give us every key at once, not a whole line after Enter
    raw.c_lflag &= ~ISIG;     // Ctrl-C and Ctrl-Z arrive as keys instead of signals
    raw.c_lflag &= ~IEXTEN;   // Ctrl-V arrives as a key
    raw.c_iflag &= ~IXON;     // Ctrl-S and Ctrl-Q arrive as keys
    raw.c_iflag &= ~ICRNL;    // Enter arrives as '\r'
    raw.c_cc[VMIN] = 1;       // read() waits until at least 1 byte has arrived
    raw.c_cc[VTIME] = 0;      // ... however long that takes

    // TCSADRAIN: switch after all output is written, and keep keys typed in advance.
    tcsetattr(STDIN_FILENO, TCSADRAIN, &raw);
}

RawModeGuard::~RawModeGuard() {
    tcsetattr(STDIN_FILENO, TCSADRAIN, &originalSettings);
}

// ---------- the editor ----------

LineEditor::LineEditor(const History& historyList, const Completer& wordCompleter)
    : history(historyList), completer(wordCompleter) {
}

bool LineEditor::readLine(const string& promptText, string& line) {
    cout.flush();           // show anything the shell printed before the prompt
    RawModeGuard rawMode;   // raw mode until this function returns

    prompt = promptText;
    buffer = "";
    cursor = 0;
    cursorRow = 0;
    historyIndex = history.entries().size();
    unfinishedLine = "";
    redraw();

    while (true) {
        int key = readKey();

        if (key == ENTER_CR || key == ENTER_LF) {
            moveToEndOfInput();
            writeText("\r\n");
            line = buffer;
            return true;
        }
        if (key == CTRL_C) {
            moveToEndOfInput();
            writeText("^C\r\n");
            line = "";        // an empty line: the shell just shows a new prompt
            return true;
        }
        if (key == CTRL_D && buffer.empty()) {
            return false;     // Ctrl-D on an empty line: exit the shell
        }

        handleEditingKey(key);
        redraw();
    }
}

// Reads one key press. Arrow keys and some others arrive as "escape sequences",
// e.g. UP is the 3 bytes  ESC [ A. They are turned into one key code here.
int LineEditor::readKey() {
    char c;
    if (!readByte(c)) {
        return CTRL_D;   // the input was closed: treat it like Ctrl-D
    }
    if (c != ESCAPE) {
        return (unsigned char)c;
    }

    char first;
    char second;
    if (!readByteWithTimeout(first) || !readByteWithTimeout(second)) {
        return KEY_UNKNOWN;   // a single ESC press: ignore it
    }

    if (first == '[' && second >= '0' && second <= '9') {
        // Sequences like  ESC [ 3 ~  (Delete),  ESC [ 1 ~  (Home),  ESC [ 4 ~  (End)
        char last;
        if (!readByteWithTimeout(last) || last != '~') {
            return KEY_UNKNOWN;
        }
        if (second == '1' || second == '7') return KEY_HOME;
        if (second == '4' || second == '8') return KEY_END;
        if (second == '3') return KEY_DELETE;
        return KEY_UNKNOWN;
    }

    if (first == '[' || first == 'O') {
        if (second == 'A') return KEY_UP;
        if (second == 'B') return KEY_DOWN;
        if (second == 'C') return KEY_RIGHT;
        if (second == 'D') return KEY_LEFT;
        if (second == 'H') return KEY_HOME;
        if (second == 'F') return KEY_END;
    }
    return KEY_UNKNOWN;
}

void LineEditor::handleEditingKey(int key) {
    if (key == BACKSPACE || key == CTRL_H) {
        deleteBeforeCursor();
    } else if (key == KEY_DELETE || key == CTRL_D) {
        deleteAtCursor();
    } else if (key == KEY_LEFT) {
        if (cursor > 0) {
            cursor--;
        }
    } else if (key == KEY_RIGHT) {
        if (cursor < buffer.size()) {
            cursor++;
        }
    } else if (key == KEY_HOME || key == CTRL_A) {
        cursor = 0;
    } else if (key == KEY_END || key == CTRL_E) {
        cursor = buffer.size();
    } else if (key == KEY_UP) {
        showOlderCommand();
    } else if (key == KEY_DOWN) {
        showNewerCommand();
    } else if (key == TAB_KEY) {
        completeWord();
    } else if (key == CTRL_U) {
        buffer.erase(0, cursor);   // delete everything before the cursor
        cursor = 0;
    } else if (key == CTRL_L) {
        writeText("\x1b[H\x1b[2J");   // move to the top-left corner and clear the screen
        cursorRow = 0;
    } else if (key >= 32 && key < 256) {
        buffer.insert(cursor, 1, (char)key);   // a normal character
        cursor++;
    }
    // Any other key (Ctrl-Z, unknown escape sequences ...) is ignored.
}

void LineEditor::deleteBeforeCursor() {
    if (cursor > 0) {
        buffer.erase(cursor - 1, 1);
        cursor--;
    }
}

void LineEditor::deleteAtCursor() {
    if (cursor < buffer.size()) {
        buffer.erase(cursor, 1);
    }
}

// ---------- history (UP / DOWN) ----------

// UP: show the previous (older) command. At the oldest command, stay there.
void LineEditor::showOlderCommand() {
    const vector<string>& entries = history.entries();
    if (historyIndex == 0) {
        return;
    }
    if (historyIndex == entries.size()) {
        unfinishedLine = buffer;   // remember what was being typed, for DOWN
    }
    historyIndex--;
    buffer = entries[historyIndex];
    cursor = buffer.size();
}

// DOWN: show the next (newer) command, and after the newest one the line
// that was being typed. At that point DOWN does nothing more.
void LineEditor::showNewerCommand() {
    const vector<string>& entries = history.entries();
    if (historyIndex >= entries.size()) {
        return;
    }
    historyIndex++;
    if (historyIndex == entries.size()) {
        buffer = unfinishedLine;
    } else {
        buffer = entries[historyIndex];
    }
    cursor = buffer.size();
}

// ---------- TAB completion ----------

// One match: complete it. Several matches: fill in the part they all share,
// or, if there is nothing to fill in, list them all.
void LineEditor::completeWord() {
    size_t wordStart = 0;
    vector<string> matches = completer.complete(buffer, cursor, wordStart);
    string typedWord = buffer.substr(wordStart, cursor - wordStart);

    if (matches.empty()) {
        writeText("\a");   // beep: nothing matches
        return;
    }

    if (matches.size() == 1) {
        string completion = matches[0];
        bool isFolder = (completion.back() == '/');
        if (!isFolder) {
            completion += " ";   // a finished word: add a space so the user can go on typing
        }
        replaceWord(wordStart, completion);
        return;
    }

    string shared = commonPrefix(matches);
    if (shared.size() > typedWord.size()) {
        replaceWord(wordStart, shared);
    } else {
        showMatches(matches);
    }
}

// Replaces the text from wordStart up to the cursor with newWord.
void LineEditor::replaceWord(size_t wordStart, const string& newWord) {
    buffer.replace(wordStart, cursor - wordStart, newWord);
    cursor = wordStart + newWord.size();
}

// Prints the matches below the line. (readLine then draws the prompt and the line again.)
void LineEditor::showMatches(const vector<string>& matches) {
    size_t savedCursor = cursor;
    moveToEndOfInput();

    string output = "\r\n";
    if (matches.size() > MAX_MATCHES_TO_LIST) {
        output += "(" + to_string(matches.size()) + " possibilities - type a few more letters)";
    } else {
        for (const string& match : matches) {
            output += displayName(match) + "  ";
        }
    }
    output += "\r\n";
    writeText(output);

    cursor = savedCursor;
    cursorRow = 0;   // the prompt now starts on a new row
}

// ---------- drawing ----------

// Puts the cursor after the last character, so that what is printed next
// appears below the input instead of on top of it.
void LineEditor::moveToEndOfInput() {
    cursor = buffer.size();
    redraw();
}

// Draws the prompt and the text again and puts the cursor in the right place.
// A long line wraps onto several rows of the screen, so rows and columns are
// worked out from the terminal's width.
void LineEditor::redraw() {
    int width = terminalWidth();
    int promptWidth = visibleLength(prompt);
    string output;

    // 1. Go back to the row where the prompt starts and clear everything below.
    if (cursorRow > 0) {
        output += "\x1b[" + to_string(cursorRow) + "A";   // move up
    }
    output += "\r";        // go to the start of the row
    output += "\x1b[J";    // clear from here to the end of the screen

    // 2. Write the prompt and the text.
    output += prompt + buffer;

    // 3. If the text ends exactly at the right edge, the terminal doesn't move to
    //    the next row by itself yet. Do it now, so the counting below stays right.
    int endPosition = promptWidth + (int)buffer.size();
    if (endPosition % width == 0) {
        output += "\r\n";
    }

    // 4. Move the cursor from the end of the text to where it belongs.
    int endRow = endPosition / width;
    int cursorPosition = promptWidth + (int)cursor;
    int newCursorRow = cursorPosition / width;
    int newCursorColumn = cursorPosition % width;

    if (endRow > newCursorRow) {
        output += "\x1b[" + to_string(endRow - newCursorRow) + "A";   // move up
    }
    output += "\r";
    if (newCursorColumn > 0) {
        output += "\x1b[" + to_string(newCursorColumn) + "C";   // move right
    }

    cursorRow = newCursorRow;
    writeText(output);
}
