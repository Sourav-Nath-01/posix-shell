// The builtin registry and the builtins cd, pwd, echo, exit, pinfo, search,
// history, jobs, fg and bg. (ls is in ls_command.cpp.)
#include "builtins.h"
#include "history.h"
#include "job_manager.h"
#include "utils.h"
#include <climits>
#include <cstdlib>
#include <dirent.h>
#include <fstream>
#include <iostream>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>
using namespace std;

// ---------- registry ----------

void BuiltinRegistry::add(const string& name, unique_ptr<Builtin> builtin) {
    builtins[name] = move(builtin);   // the registry now owns the builtin object
    builtinNames.push_back(name);
}

Builtin* BuiltinRegistry::find(const string& name) const {
    if (builtins.count(name) == 0) {
        return nullptr;
    }
    return builtins.at(name).get();
}

vector<string> BuiltinRegistry::names() const {
    return builtinNames;
}

// ---------- cd ----------

CdCommand::CdCommand(const string& homeFolder) {
    home = homeFolder;
}

void CdCommand::run(const vector<string>& args) {
    if (args.size() > 2) {
        cerr << "cd: Invalid arguments\n";
        return;
    }

    string target;
    if (args.size() == 1) {
        target = home;   // plain "cd" goes to the shell's home folder
    } else if (args[1] == "-") {
        if (previousDir.empty()) {
            cerr << "cd: OLDPWD not set\n";
            return;
        }
        target = previousDir;
        cout << target << "\n";
    } else {
        target = expandTilde(args[1], home);   // also handles "~" and "~/folder"
    }

    string currentDir = getCurrentDir();
    if (chdir(target.c_str()) != 0) {
        string message = "cd: " + target;
        perror(message.c_str());   // e.g. "cd: abc: No such file or directory"
        return;
    }
    previousDir = currentDir;   // only remembered when cd worked
}

// ---------- pwd, echo, exit ----------

void PwdCommand::run(const vector<string>&) {
    string currentDir = getCurrentDir();
    if (currentDir.empty()) {
        perror("pwd");
        return;
    }
    cout << currentDir << "\n";
}

// Prints the arguments separated by single spaces.
void EchoCommand::run(const vector<string>& args) {
    for (size_t i = 1; i < args.size(); i++) {
        if (i > 1) {
            cout << " ";
        }
        cout << args[i];
    }
    cout << "\n";
}

void ExitCommand::run(const vector<string>& args) {
    int exitCode = 0;
    if (args.size() > 1) {
        exitCode = atoi(args[1].c_str());
    }
    exit(exitCode);
}

// ---------- pinfo ----------

PinfoCommand::PinfoCommand(const string& homeFolder) {
    home = homeFolder;
}

// Prints a process's state, virtual memory and executable path.
// Everything comes from the files in /proc/<pid>/.
void PinfoCommand::run(const vector<string>& args) {
    string pid;
    if (args.size() > 1) {
        pid = args[1];
    } else {
        pid = to_string(getpid());   // no pid given: show the shell itself
    }

    if (!isNumber(pid)) {
        cerr << "pinfo: invalid pid '" << pid << "'\n";
        return;
    }

    // /proc/<pid>/stat is one line, like:
    //   1234 (sleep) S 1000 1234 1000 34816 1234 ...
    ifstream statFile("/proc/" + pid + "/stat");
    string statLine;
    getline(statFile, statLine);

    // The program name inside ( ) may contain spaces, so start reading after the last ')'.
    size_t nameEnd = statLine.rfind(')');
    if (nameEnd == string::npos) {
        cerr << "pinfo: no process with pid " << pid << "\n";
        return;
    }

    vector<string> fields;   // fields[0] is field number 3 of the stat line
    istringstream rest(statLine.substr(nameEnd + 1));
    string field;
    while (rest >> field) {
        fields.push_back(field);
    }
    if (fields.size() < 21) {
        cerr << "pinfo: no process with pid " << pid << "\n";
        return;
    }

    string status = fields[0];             // field 3:  R, S, Z, T ...
    string processGroup = fields[2];       // field 5:  the process's group
    string terminalGroup = fields[5];      // field 8:  the group in the foreground of the terminal
    string virtualMemory = fields[20];     // field 23: virtual memory size in bytes

    // "+" means the process is in the foreground of its terminal.
    if (processGroup == terminalGroup) {
        status += "+";
    }

    // /proc/<pid>/exe is a link to the program that the process is running.
    string executablePath = "(unavailable)";
    string exeLink = "/proc/" + pid + "/exe";
    char buffer[PATH_MAX];
    ssize_t length = readlink(exeLink.c_str(), buffer, sizeof(buffer));
    if (length >= 0) {
        executablePath = tildePath(string(buffer, length), home);
    }

    cout << "Process Status -- " << status << "\n";
    cout << "memory -- " << virtualMemory << "\n";
    cout << "Executable Path -- " << executablePath << "\n";
}

// ---------- search ----------

static bool isFolder(const string& path) {
    struct stat info;
    // lstat (not stat): don't follow links to folders, which could loop forever.
    if (lstat(path.c_str(), &info) != 0) {
        return false;
    }
    return S_ISDIR(info.st_mode);
}

// True if a file or folder named `target` exists anywhere inside `folderPath`.
static bool searchIn(const string& folderPath, const string& target) {
    DIR* folder = opendir(folderPath.c_str());
    if (folder == nullptr) {
        return false;   // can't open this folder (e.g. no permission): skip it
    }

    bool found = false;
    struct dirent* item = readdir(folder);
    while (item != nullptr && !found) {
        string name = item->d_name;
        if (name != "." && name != "..") {
            string itemPath = folderPath + "/" + name;
            if (name == target) {
                found = true;
            } else if (isFolder(itemPath)) {
                found = searchIn(itemPath, target);   // look inside the sub-folder
            }
        }
        item = readdir(folder);
    }

    closedir(folder);
    return found;
}

void SearchCommand::run(const vector<string>& args) {
    if (args.size() != 2) {
        cerr << "usage: search <name>\n";
        return;
    }
    if (searchIn(".", args[1])) {
        cout << "True\n";
    } else {
        cout << "False\n";
    }
}

// ---------- history ----------

HistoryCommand::HistoryCommand(const History& historyList) : history(historyList) {
}

// "history" shows the last 10 commands, "history 15" the last 15 (at most 20).
void HistoryCommand::run(const vector<string>& args) {
    size_t count = 10;
    if (args.size() > 1) {
        if (!isNumber(args[1])) {
            cerr << "history: " << args[1] << ": numeric argument required\n";
            return;
        }
        unsigned long requested = strtoul(args[1].c_str(), nullptr, 10);
        if (requested > History::MAX_SIZE) {
            count = History::MAX_SIZE;
        } else {
            count = requested;
        }
    }

    const vector<string>& entries = history.entries();
    size_t start = 0;
    if (entries.size() > count) {
        start = entries.size() - count;
    }
    for (size_t i = start; i < entries.size(); i++) {
        cout << entries[i] << "\n";
    }
}

// ---------- jobs, fg, bg (the work is done by the JobManager) ----------

JobsCommand::JobsCommand(JobManager& manager) : jobManager(manager) {
}

void JobsCommand::run(const vector<string>&) {
    jobManager.printJobs();
}

FgCommand::FgCommand(JobManager& manager) : jobManager(manager) {
}

void FgCommand::run(const vector<string>& args) {
    jobManager.bringToForeground(args);
}

BgCommand::BgCommand(JobManager& manager) : jobManager(manager) {
}

void BgCommand::run(const vector<string>& args) {
    jobManager.continueInBackground(args);
}
