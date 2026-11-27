#ifndef LINE_EDITOR_H
#define LINE_EDITOR_H

#include <string>
#include <termios.h>
#include <vector>

class Completer;
class History;

// Switches the terminal to "raw mode", and back again when it goes out of scope (RAII).
// In raw mode every key press reaches the program at once: nothing is echoed, there
// is no line buffering, and Ctrl-C / Ctrl-Z arrive as normal bytes instead of signals.
// The destructor restores the old settings, even if the function returns early.
class RawModeGuard {
public:
    RawModeGuard();
    ~RawModeGuard();

    // Must not be copied: the settings have to be restored exactly once.
    RawModeGuard(const RawModeGuard&) = delete;
    RawModeGuard& operator=(const RawModeGuard&) = delete;

private:
    struct termios originalSettings;
};

// A small replacement for GNU readline. It shows the prompt and lets the user
// edit the line: arrow keys, Home/End, Backspace/Delete, UP/DOWN for history,
// TAB for completion, Ctrl-C to cancel the line and Ctrl-D to exit.
class LineEditor {
public:
    LineEditor(const History& history, const Completer& completer);

    // Returns false when the user presses Ctrl-D on an empty line.
    bool readLine(const std::string& prompt, std::string& line);

private:
    const History& history;
    const Completer& completer;

    // The line being edited
    std::string prompt;
    std::string buffer;           // the text typed so far
    size_t cursor = 0;            // cursor position inside buffer
    size_t historyIndex = 0;      // history entry shown (== number of entries: the new line)
    std::string unfinishedLine;   // what was typed before pressing UP
    int cursorRow = 0;            // screen row of the cursor, counted from the prompt's row

    int readKey();
    void handleEditingKey(int key);
    void deleteBeforeCursor();
    void deleteAtCursor();
    void showOlderCommand();
    void showNewerCommand();
    void completeWord();
    void replaceWord(size_t wordStart, const std::string& newWord);
    void showMatches(const std::vector<std::string>& matches);
    void moveToEndOfInput();
    void redraw();
};

#endif
