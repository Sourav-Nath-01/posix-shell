#ifndef BUILTINS_H
#define BUILTINS_H

#include <map>
#include <memory>
#include <string>
#include <vector>
using namespace std;

class History;
class JobManager;

// Every builtin command is a class with a run() method.
// To add a new builtin: write a class like the ones below and register it in Shell.
class Builtin {
public:
    virtual ~Builtin() = default;
    virtual void run(const vector<string>& args) = 0;
};

// Finds builtins by name.
class BuiltinRegistry {
public:
    void add(const string& name, unique_ptr<Builtin> builtin);
    Builtin* find(const string& name) const;   // nullptr if it isn't a builtin
    vector<string> names() const;

private:
    map<string, unique_ptr<Builtin>> builtins;
    vector<string> builtinNames;
};

// ---------- the builtins ----------

class CdCommand : public Builtin {
public:
    explicit CdCommand(const string& home);
    void run(const vector<string>& args) override;
private:
    string home;
    string previousDir;   // for "cd -"
};

class PwdCommand : public Builtin {
public:
    void run(const vector<string>& args) override;
};

class EchoCommand : public Builtin {
public:
    void run(const vector<string>& args) override;
};

class ExitCommand : public Builtin {
public:
    void run(const vector<string>& args) override;
};

// ls [-a] [-l] [files or folders...]   (in ls_command.cpp)
class LsCommand : public Builtin {
public:
    explicit LsCommand(const string& home);
    void run(const vector<string>& args) override;
private:
    string home;
    void listFolder(const string& name, bool showHidden, bool longFormat);
};

class PinfoCommand : public Builtin {
public:
    explicit PinfoCommand(const string& home);
    void run(const vector<string>& args) override;
private:
    string home;
};

class SearchCommand : public Builtin {
public:
    void run(const vector<string>& args) override;
};

class HistoryCommand : public Builtin {
public:
    explicit HistoryCommand(const History& history);
    void run(const vector<string>& args) override;
private:
    const History& history;
};

class JobsCommand : public Builtin {
public:
    explicit JobsCommand(JobManager& jobManager);
    void run(const vector<string>& args) override;
private:
    JobManager& jobManager;
};

class FgCommand : public Builtin {
public:
    explicit FgCommand(JobManager& jobManager);
    void run(const vector<string>& args) override;
private:
    JobManager& jobManager;
};

class BgCommand : public Builtin {
public:
    explicit BgCommand(JobManager& jobManager);
    void run(const vector<string>& args) override;
private:
    JobManager& jobManager;
};

#endif
