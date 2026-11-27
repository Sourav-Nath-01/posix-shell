// The shell's main loop. See shell.h for how the parts fit together.
#include "shell.h"
#include "utils.h"
#include <climits>
#include <clocale>
#include <cstdlib>
#include <iostream>
#include <pwd.h>
#include <unistd.h>
using namespace std;

// Colour codes for the prompt.
const string GREEN = "\x1b[32m";
const string BLUE = "\x1b[34m";
const string RESET_COLOUR = "\x1b[0m";

// The folder the shell starts in becomes its home folder (~).
static string startFolder() {
    string folder = getCurrentDir();
    if (folder.empty()) {
        return "/";
    }
    return folder;
}

// History is saved in the user's real home folder, so it is the same
// no matter which folder the shell is started from.
static string historyFilePath() {
    const char* homeVariable = getenv("HOME");
    if (homeVariable == nullptr) {
        return ".posix_shell_history";
    }
    return string(homeVariable) + "/.posix_shell_history";
}

// The parts are created in the order they are declared in shell.h.
Shell::Shell()
    : home(startFolder()),
      interactive(isatty(STDIN_FILENO)),
      history(historyFilePath()),
      jobManager(interactive),
      completer(builtins),
      lineEditor(history, completer),
      executor(builtins, jobManager, interactive) {
    setlocale(LC_COLLATE, "");   // sort ls output the same way as the system's ls
    registerBuiltins();
    if (interactive) {
        jobManager.takeTerminal();
    }
}

void Shell::registerBuiltins() {
    builtins.add("cd", make_unique<CdCommand>(home));
    builtins.add("pwd", make_unique<PwdCommand>());
    builtins.add("echo", make_unique<EchoCommand>());
    builtins.add("ls", make_unique<LsCommand>(home));
    builtins.add("pinfo", make_unique<PinfoCommand>(home));
    builtins.add("search", make_unique<SearchCommand>());
    builtins.add("history", make_unique<HistoryCommand>(history));
    builtins.add("exit", make_unique<ExitCommand>());
    builtins.add("jobs", make_unique<JobsCommand>(jobManager));
    builtins.add("fg", make_unique<FgCommand>(jobManager));
    builtins.add("bg", make_unique<BgCommand>(jobManager));
}

// Builds the prompt, e.g.  sourav@ubuntu:~/src>
string Shell::makePrompt() const {
    string username = "user";
    struct passwd* userInfo = getpwuid(getuid());
    if (userInfo != nullptr) {
        username = userInfo->pw_name;
    }

    char hostname[HOST_NAME_MAX + 1] = "";
    gethostname(hostname, sizeof(hostname));

    string folder = tildePath(getCurrentDir(), home);

    return GREEN + username + "@" + hostname + BLUE + ":" + folder + RESET_COLOUR + "> ";
}

// Reads the next command line. Returns false when there is no more input (Ctrl-D).
bool Shell::readNextLine(string& line) {
    if (interactive) {
        return lineEditor.readLine(makePrompt(), line);
    }
    // Commands come from a file or a pipe, e.g.  ./shell < commands.txt
    if (getline(cin, line)) {
        return true;
    }
    return false;
}

int Shell::run() {
    string line;
    while (true) {
        jobManager.reapFinishedJobs();   // report background jobs that have finished

        if (!readNextLine(line)) {
            break;
        }
        history.add(line);

        vector<Pipeline> pipelines;
        if (!parser.parse(line, pipelines)) {
            continue;   // syntax error (the message is already printed)
        }
        for (const Pipeline& pipeline : pipelines) {
            executor.run(pipeline);
        }
    }

    if (interactive) {
        cout << "exit\n";
    }
    return 0;
}
