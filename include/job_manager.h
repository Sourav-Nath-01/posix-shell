#ifndef JOB_MANAGER_H
#define JOB_MANAGER_H

#include <string>
#include <sys/types.h>
#include <termios.h>
#include <vector>

// A pipeline started by the shell, e.g. "sleep 5 | wc &".
struct Job {
    int id = 0;               // job number shown as [1], [2] ...
    pid_t processGroup = 0;   // all processes of the job are in this group
    std::vector<pid_t> pids;  // processes of the job that are still running
    std::string text;         // the command line, for messages like "[1] Done  sleep 5"
    bool stopped = false;     // true after Ctrl-Z
};

// Keeps track of background and stopped jobs, and decides who owns the terminal.
//
// Every job has its own process group. The group that owns the terminal receives
// Ctrl-C, Ctrl-Z and keyboard input. So the shell gives the terminal to a job while
// it runs in the foreground, and takes it back when the job ends or is stopped.
class JobManager {
public:
    explicit JobManager(bool interactive);

    void takeTerminal();                    // called once when the shell starts
    void giveTerminalTo(pid_t processGroup);
    void addBackgroundJob(Job job);
    void waitForForegroundJob(Job job);     // until it finishes or is stopped with Ctrl-Z
    void reapFinishedJobs();                // called before each prompt

    // The jobs, fg and bg commands
    void printJobs();
    void bringToForeground(const std::vector<std::string>& args);
    void continueInBackground(const std::vector<std::string>& args);

private:
    bool interactive;
    pid_t shellProcessGroup = 0;
    struct termios shellTerminalModes;      // restored after every foreground job
    std::vector<Job> jobs;                  // background jobs and stopped jobs

    int nextJobId() const;
    int findJob(const std::vector<std::string>& args) const;
    void updateJob(pid_t pid, int status);
    void continueJob(const Job& job);
};

#endif
