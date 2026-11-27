// Keeps track of jobs and of who owns the terminal. See job_manager.h.
#include "job_manager.h"
#include <cerrno>
#include <csignal>
#include <cstring>
#include <iostream>
#include <sys/wait.h>
#include <unistd.h>
using namespace std;

JobManager::JobManager(bool isInteractive) {
    interactive = isInteractive;
    memset(&shellTerminalModes, 0, sizeof(shellTerminalModes));
}

// ---------- the terminal ----------

void JobManager::takeTerminal() {
    // If the shell was started in the background, wait until it is in the foreground.
    while (tcgetpgrp(STDIN_FILENO) != getpgrp()) {
        kill(-getpgrp(), SIGTTIN);
    }

    // Ctrl-C, Ctrl-\ and Ctrl-Z must not end or stop the shell itself,
    // and the shell must not be stopped for using the terminal.
    signal(SIGINT, SIG_IGN);
    signal(SIGQUIT, SIG_IGN);
    signal(SIGTSTP, SIG_IGN);
    signal(SIGTTIN, SIG_IGN);
    signal(SIGTTOU, SIG_IGN);

    // Put the shell in its own process group and take control of the terminal.
    setpgid(0, 0);
    shellProcessGroup = getpgrp();
    tcsetpgrp(STDIN_FILENO, shellProcessGroup);

    // Remember the terminal settings, to put them back after every job.
    tcgetattr(STDIN_FILENO, &shellTerminalModes);
}

// The process group that owns the terminal receives Ctrl-C, Ctrl-Z and keyboard input.
void JobManager::giveTerminalTo(pid_t processGroup) {
    if (interactive) {
        tcsetpgrp(STDIN_FILENO, processGroup);
    }
}

// ---------- starting and waiting ----------

void JobManager::addBackgroundJob(Job job) {
    job.id = nextJobId();
    jobs.push_back(job);
    cout << "[" << job.id << "] " << job.processGroup << "\n";   // e.g. "[1] 4321"
}

// Waits until every process of the job has finished, or until the job is stopped
// with Ctrl-Z. A stopped job is kept in the jobs list so fg / bg can resume it.
void JobManager::waitForForegroundJob(Job job) {
    bool killedByCtrlC = false;

    while (!job.pids.empty()) {
        pid_t pid = job.pids[0];
        int status = 0;
        // WUNTRACED: also come back when the process is stopped, not only when it ends.
        pid_t result = waitpid(pid, &status, WUNTRACED);

        if (result < 0 && errno == EINTR) {
            continue;   // the wait was interrupted by a signal: wait again
        }
        if (result > 0 && WIFSTOPPED(status)) {
            job.stopped = true;   // Ctrl-Z
            break;
        }
        if (result > 0 && WIFSIGNALED(status) && WTERMSIG(status) == SIGINT) {
            killedByCtrlC = true;
        }
        job.pids.erase(job.pids.begin());   // this process has finished
    }

    // The job has finished or stopped: the shell takes the terminal back.
    giveTerminalTo(shellProcessGroup);
    if (interactive) {
        // A program may have changed the terminal settings (e.g. vim): put ours back.
        tcsetattr(STDIN_FILENO, TCSADRAIN, &shellTerminalModes);
    }

    if (job.stopped) {
        if (job.id == 0) {
            job.id = nextJobId();   // a new job gets a number (a job resumed by fg keeps its number)
        }
        jobs.push_back(job);
        cout << "\n[" << job.id << "] Stopped  " << job.text << "\n";
    } else if (killedByCtrlC && interactive) {
        cout << "\n";   // so the next prompt doesn't start on the "^C" line
    }
}

// ---------- background jobs ----------

// Records that one background process has finished or stopped.
void JobManager::updateJob(pid_t pid, int status) {
    for (Job& job : jobs) {
        for (size_t i = 0; i < job.pids.size(); i++) {
            if (job.pids[i] != pid) {
                continue;
            }
            if (WIFSTOPPED(status)) {
                job.stopped = true;
            } else {
                job.pids.erase(job.pids.begin() + i);   // the process has finished
            }
            return;
        }
    }
}

// Collects finished background processes, so they don't stay behind as zombies,
// and reports the jobs whose processes have all finished.
void JobManager::reapFinishedJobs() {
    int status;
    // WNOHANG: don't wait; only collect processes that have already finished or stopped.
    pid_t pid = waitpid(-1, &status, WNOHANG | WUNTRACED);
    while (pid > 0) {
        updateJob(pid, status);
        pid = waitpid(-1, &status, WNOHANG | WUNTRACED);
    }

    vector<Job> remainingJobs;
    for (const Job& job : jobs) {
        if (job.pids.empty()) {
            cout << "[" << job.id << "] Done  " << job.text << "\n";
        } else {
            remainingJobs.push_back(job);
        }
    }
    jobs = remainingJobs;
}

// ---------- jobs, fg, bg ----------

void JobManager::printJobs() {
    reapFinishedJobs();
    for (const Job& job : jobs) {
        string state = "Running";
        if (job.stopped) {
            state = "Stopped";
        }
        cout << "[" << job.id << "] " << state << "  " << job.text << "\n";
    }
}

// fg: bring a job to the foreground and wait for it.
void JobManager::bringToForeground(const vector<string>& args) {
    int index = findJob(args);
    if (index == -1) {
        return;
    }
    Job job = jobs[index];
    jobs.erase(jobs.begin() + index);

    cout << job.text << "\n";
    job.stopped = false;
    giveTerminalTo(job.processGroup);
    continueJob(job);
    waitForForegroundJob(job);
}

// bg: let a stopped job continue in the background.
void JobManager::continueInBackground(const vector<string>& args) {
    int index = findJob(args);
    if (index == -1) {
        return;
    }
    Job& job = jobs[index];
    job.stopped = false;
    continueJob(job);
    cout << "[" << job.id << "] " << job.text << " &\n";
}

// ---------- helpers ----------

// The next free job number: one more than the highest number in use.
int JobManager::nextJobId() const {
    int highest = 0;
    for (const Job& job : jobs) {
        if (job.id > highest) {
            highest = job.id;
        }
    }
    return highest + 1;
}

// Finds the job named in "fg", "fg 2" or "fg %2" (no number = the most recent job).
// Returns its position in the jobs list, or -1 if there is no such job.
int JobManager::findJob(const vector<string>& args) const {
    if (jobs.empty()) {
        cerr << args[0] << ": no current job\n";
        return -1;
    }
    if (args.size() < 2) {
        return jobs.size() - 1;
    }

    string wanted = args[1];
    if (!wanted.empty() && wanted[0] == '%') {
        wanted = wanted.substr(1);
    }
    for (size_t i = 0; i < jobs.size(); i++) {
        if (to_string(jobs[i].id) == wanted) {
            return i;
        }
    }
    cerr << args[0] << ": " << args[1] << ": no such job\n";
    return -1;
}

// Sends SIGCONT to every process of the job, so a stopped job runs again.
void JobManager::continueJob(const Job& job) {
    for (pid_t pid : job.pids) {
        kill(pid, SIGCONT);
    }
}
