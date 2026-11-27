// Runs pipelines. See executor.h.
#include "executor.h"
#include <cerrno>
#include <csignal>
#include <fcntl.h>
#include <iostream>
#include <unistd.h>
using namespace std;

// Saves stdin and stdout, and puts them back when it goes out of scope (RAII).
// Used when a builtin runs inside the shell with a redirection, e.g. "pwd > out.txt":
// after the builtin, the shell's own stdin / stdout must come back.
class SavedStdio {
public:
    SavedStdio() {
        savedStdin = dup(STDIN_FILENO);
        savedStdout = dup(STDOUT_FILENO);
    }

    ~SavedStdio() {
        cout.flush();   // write out what the builtin printed before switching back
        dup2(savedStdin, STDIN_FILENO);
        dup2(savedStdout, STDOUT_FILENO);
        close(savedStdin);
        close(savedStdout);
    }

    // Must not be copied: stdin / stdout have to be restored exactly once.
    SavedStdio(const SavedStdio&) = delete;
    SavedStdio& operator=(const SavedStdio&) = delete;

private:
    int savedStdin;
    int savedStdout;
};

Executor::Executor(const BuiltinRegistry& builtinRegistry, JobManager& manager, bool isInteractive)
    : builtins(builtinRegistry), jobManager(manager) {
    interactive = isInteractive;
}

// The text of a pipeline for messages, e.g. "sleep 5 | wc -l".
string Executor::pipelineText(const Pipeline& pipeline) {
    string text;
    for (size_t i = 0; i < pipeline.commands.size(); i++) {
        if (i > 0) {
            text += " | ";
        }
        const vector<string>& args = pipeline.commands[i].args;
        for (size_t j = 0; j < args.size(); j++) {
            if (j > 0) {
                text += " ";
            }
            text += args[j];
        }
    }
    return text;
}

// ---------- redirection ----------

// Opens the files after < > >> and connects them to stdin / stdout.
// Returns false if a file can't be opened.
bool Executor::applyRedirections(const Command& command) {
    if (!command.inputFile.empty()) {
        int fd = open(command.inputFile.c_str(), O_RDONLY);
        if (fd < 0) {
            perror(command.inputFile.c_str());   // e.g. "in.txt: No such file or directory"
            return false;
        }
        dup2(fd, STDIN_FILENO);   // stdin now reads from the file
        close(fd);
    }

    if (!command.outputFile.empty()) {
        int flags = O_WRONLY | O_CREAT;
        if (command.append) {
            flags = flags | O_APPEND;   // >>  add to the end of the file
        } else {
            flags = flags | O_TRUNC;    // >   replace the file's contents
        }
        int fd = open(command.outputFile.c_str(), flags, 0644);
        if (fd < 0) {
            perror(command.outputFile.c_str());
            return false;
        }
        dup2(fd, STDOUT_FILENO);   // stdout now writes to the file
        close(fd);
    }
    return true;
}

// ---------- running commands ----------

// Runs a builtin inside the shell process itself. This is needed for builtins that
// change the shell, like cd, exit and fg.
void Executor::runBuiltinInShell(Builtin& builtin, const Command& command) {
    SavedStdio savedStdio;   // puts stdin / stdout back when this function ends
    if (applyRedirections(command)) {
        builtin.run(command.args);
    }
}

// Runs in a new child process before it starts its command.
void Executor::setUpChildProcess(pid_t processGroup, bool isForeground) {
    if (interactive) {
        // Join the job's process group. A group id of 0 means:
        // start a new group (this is the first command of the pipeline).
        setpgid(0, processGroup);
        if (isForeground) {
            jobManager.giveTerminalTo(getpgrp());
        }
    }

    // The shell ignores these signals, but the child should react to them normally.
    signal(SIGINT, SIG_DFL);
    signal(SIGQUIT, SIG_DFL);
    signal(SIGTSTP, SIG_DFL);
    signal(SIGTTIN, SIG_DFL);
    signal(SIGTTOU, SIG_DFL);
}

// Runs in the child process: sets up redirections, then runs the builtin
// or starts the program. The child process always ends inside this function.
void Executor::runCommandInChild(const Command& command) {
    if (!applyRedirections(command)) {
        _exit(1);
    }

    Builtin* builtin = builtins.find(command.args[0]);
    if (builtin != nullptr) {
        builtin->run(command.args);
        cout.flush();
        _exit(0);
    }

    // execvp needs the arguments as an array of C strings ending with NULL.
    vector<char*> argv;
    for (size_t i = 0; i < command.args.size(); i++) {
        argv.push_back(const_cast<char*>(command.args[i].c_str()));
    }
    argv.push_back(nullptr);

    execvp(argv[0], argv.data());

    // execvp only comes back here if it failed.
    if (errno == ENOENT) {
        cerr << command.args[0] << ": command not found\n";
    } else {
        perror(command.args[0].c_str());
    }
    _exit(127);
}

void Executor::run(const Pipeline& pipeline) {
    const Command& firstCommand = pipeline.commands[0];
    Builtin* builtin = builtins.find(firstCommand.args[0]);
    bool isSingleCommand = (pipeline.commands.size() == 1);

    // A builtin on its own runs inside the shell (cd must change the shell's folder).
    if (builtin != nullptr && isSingleCommand && !pipeline.background) {
        runBuiltinInShell(*builtin, firstCommand);
        return;
    }

    Job job;
    job.text = pipelineText(pipeline);

    // Read end of the pipe coming from the previous command (-1 = there is none).
    int previousReadEnd = -1;

    for (size_t i = 0; i < pipeline.commands.size(); i++) {
        bool isLastCommand = (i == pipeline.commands.size() - 1);

        // Every command except the last one writes into a new pipe,
        // which the next command reads from.
        int pipeEnds[2] = {-1, -1};   // [0] = read end, [1] = write end
        if (!isLastCommand) {
            if (pipe(pipeEnds) < 0) {
                perror("pipe");
                break;
            }
        }

        pid_t pid = fork();
        if (pid < 0) {
            perror("fork");
            if (!isLastCommand) {
                close(pipeEnds[0]);
                close(pipeEnds[1]);
            }
            break;
        }

        if (pid == 0) {
            // ----- child process -----
            setUpChildProcess(job.processGroup, !pipeline.background);

            if (previousReadEnd != -1) {
                dup2(previousReadEnd, STDIN_FILENO);   // read from the previous command
                close(previousReadEnd);
            }
            if (!isLastCommand) {
                dup2(pipeEnds[1], STDOUT_FILENO);      // write to the next command
                close(pipeEnds[0]);
                close(pipeEnds[1]);
            }
            runCommandInChild(pipeline.commands[i]);
        }

        // ----- parent (the shell) -----
        if (job.processGroup == 0) {
            job.processGroup = pid;   // the first process gives the group its id
        }
        if (interactive) {
            setpgid(pid, job.processGroup);   // also done here, in case the child hasn't done it yet
        }
        job.pids.push_back(pid);

        // The shell doesn't use the pipe itself. Its copies of the pipe ends must be
        // closed, otherwise the reading command would never see the end of the input.
        if (previousReadEnd != -1) {
            close(previousReadEnd);
        }
        if (isLastCommand) {
            previousReadEnd = -1;
        } else {
            close(pipeEnds[1]);
            previousReadEnd = pipeEnds[0];
        }
    }

    // If the loop stopped early because of an error, close the leftover pipe end.
    if (previousReadEnd != -1) {
        close(previousReadEnd);
    }
    if (job.pids.empty()) {
        return;   // nothing was started
    }

    if (pipeline.background) {
        jobManager.addBackgroundJob(job);
    } else {
        jobManager.giveTerminalTo(job.processGroup);
        jobManager.waitForForegroundJob(job);
    }
}
