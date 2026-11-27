#ifndef BUILTINS_H
#define BUILTINS_H

#include <map>
#include <memory>
#include <string>
#include <vector>

class History;
class JobManager;

// Every builtin command is a class with a run() method.
// To add a new builtin: write a class like the ones below and register it in Shell.
class Builtin {
public:
    virtual ~Builtin() = default;
    virtual void run(const std::vector<std::string>& args) = 0;
};

// Finds builtins by name.
class BuiltinRegistry {
public:
    void add(const std::string& name, std::unique_ptr<Builtin> builtin);
    Builtin* find(const std::string& name) const;   // nullptr if it isn't a builtin
    std::vector<std::string> names() const;

private:
    std::map<std::string, std::unique_ptr<Builtin>> builtins;
    std::vector<std::string> builtinNames;
};

// ---------- the builtins ----------

class CdCommand : public Builtin {
public:
    explicit CdCommand(const std::string& home);
    void run(const std::vector<std::string>& args) override;
private:
    std::string home;
    std::string previousDir;   // for "cd -"
};

class PwdCommand : public Builtin {
public:
    void run(const std::vector<std::string>& args) override;
};

class EchoCommand : public Builtin {
public:
    void run(const std::vector<std::string>& args) override;
};

class ExitCommand : public Builtin {
public:
    void run(const std::vector<std::string>& args) override;
};

// ls [-a] [-l] [files or folders...]   (in ls_command.cpp)
class LsCommand : public Builtin {
public:
    explicit LsCommand(const std::string& home);
    void run(const std::vector<std::string>& args) override;
private:
    std::string home;
    void listFolder(const std::string& name, bool showHidden, bool longFormat);
};

class PinfoCommand : public Builtin {
public:
    explicit PinfoCommand(const std::string& home);
    void run(const std::vector<std::string>& args) override;
private:
    std::string home;
};

class SearchCommand : public Builtin {
public:
    void run(const std::vector<std::string>& args) override;
};

class HistoryCommand : public Builtin {
public:
    explicit HistoryCommand(const History& history);
    void run(const std::vector<std::string>& args) override;
private:
    const History& history;
};

class JobsCommand : public Builtin {
public:
    explicit JobsCommand(JobManager& jobManager);
    void run(const std::vector<std::string>& args) override;
private:
    JobManager& jobManager;
};

class FgCommand : public Builtin {
public:
    explicit FgCommand(JobManager& jobManager);
    void run(const std::vector<std::string>& args) override;
private:
    JobManager& jobManager;
};

class BgCommand : public Builtin {
public:
    explicit BgCommand(JobManager& jobManager);
    void run(const std::vector<std::string>& args) override;
private:
    JobManager& jobManager;
};

#endif
