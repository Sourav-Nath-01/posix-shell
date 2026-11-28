#ifndef EXECUTOR_H
#define EXECUTOR_H

#include "builtins.h"
#include "command.h"
#include "job_manager.h"
#include <string>
using namespace std;

// Runs pipelines:
//  - every command runs in its own child process (fork + execvp),
//  - commands are connected with pipe() + dup2(), files with open() + dup2(),
//  - foreground jobs are waited for and background jobs are handed to the JobManager.
class Executor {
public:
    Executor(const BuiltinRegistry& builtins, JobManager& jobManager, bool interactive);

    void run(const Pipeline& pipeline);

private:
    const BuiltinRegistry& builtins;
    JobManager& jobManager;
    bool interactive;

    bool applyRedirections(const Command& command);
    void runBuiltinInShell(Builtin& builtin, const Command& command);
    void setUpChildProcess(pid_t processGroup, bool isForeground);
    void runCommandInChild(const Command& command);
    string pipelineText(const Pipeline& pipeline);
};

#endif
