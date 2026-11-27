# POSIX Shell in C++

[![CI](https://github.com/Sourav-Nath-01/posix-shell/actions/workflows/ci.yml/badge.svg)](https://github.com/Sourav-Nath-01/posix-shell/actions/workflows/ci.yml)

**Author:** Sourav Nath

<!-- Demo: record it with `vhs docs/demo.tape`, then replace this comment with:  ![demo](docs/demo.gif)  -->

An interactive Unix shell written in C++17 using only POSIX system calls — no readline or other libraries. It runs programs in the foreground and background, connects them with pipes, redirects input and output, expands `$VARIABLES` and `*.txt` wildcards, and has job control (Ctrl-Z, `jobs`, `fg`, `bg`). The line editor (arrow keys, history, TAB completion) is written from scratch on top of `termios`.

## Build and run

Needs only `g++` and `make` (plus Python 3 to run the interactive tests).

```
make           # builds ./shell
./shell        # start the shell
make test      # 67 automated checks
make release   # optimised binary that runs on Linux without extra libraries
```

Pushing a version tag (`git tag v1.0 && git push origin v1.0`) makes GitHub build and publish that binary on the Releases page.

## Features

| Feature | Examples |
|---|---|
| Prompt `user@host:folder>`, where `~` is the folder the shell started in | `sourav@ubuntu:~/src>` |
| Several commands per line, spaces/tabs anywhere, quotes | `ls -a ; cd test`, `echo "a   b"` |
| Variables and wildcards | `echo $HOME`, `cat src/*.cpp \| wc -l` |
| Built-ins: `cd` (`.` `..` `-` `~`), `pwd`, `echo`, `exit` | `cd -`, `cd ~/notes` |
| `ls` with `-a`, `-l` in any order; `-l` output matches GNU `ls -l` | `ls -l d1 -a d2`, `ls -la file.txt` |
| Background jobs print their PID; finished jobs are reported and reaped (no zombies) | `sleep 10 &` → `[1] 4321` |
| `pinfo [pid]`: status (`+` = foreground), virtual memory, executable path from `/proc` | `pinfo`, `pinfo 4321` |
| `search <name>` looks for a file or folder under the current folder | `search notes.txt` → `True` |
| Redirection `<`, `>`, `>>` (new files get mode 0644) | `sort < in.txt > out.txt` |
| Pipelines of any length, mixed with redirection and built-ins | `cat f \| head -7 \| tail -5 >> log.txt` |
| Ctrl-C stops the foreground job, Ctrl-Z pauses it, Ctrl-D exits | `jobs`, `fg %1`, `bg` |
| Line editing: ←/→, Home/End, Backspace/Delete, Ctrl-A/E/U/L | |
| `history [n]`: 20 commands kept across sessions, ↑/↓ to browse and edit them | `history 15` |
| TAB completes commands (built-ins and `$PATH`) and file/folder names | `ca<TAB>`, `cat src/ma<TAB>` |

## Design

`main()` creates one `Shell` object, which owns all the other parts:

```
Shell
 |-- LineEditor       reads keys in raw mode; uses History and Completer
 |-- Parser           line -> tokens -> pipelines ($VAR and *.txt are expanded)
 |-- Executor         fork/exec, pipes, redirections
 |-- JobManager       process groups, the terminal, jobs/fg/bg
 |-- BuiltinRegistry  name -> Builtin object (CdCommand, LsCommand, ...)
 `-- History          last 20 commands, saved to ~/.posix_shell_history
```

- **Builtins** share one interface, `Builtin::run(args)`. Adding a command means writing one new class and registering it; nothing else changes.
- **Pipelines:** every command is forked. Neighbours are joined with `pipe` + `dup2`, and `< > >>` files are opened and put on stdin/stdout before `execvp`. A builtin on its own (`cd`, `exit`, `fg` ...) runs inside the shell, because it has to change the shell itself.
- **Job control:** each pipeline gets its own process group, and the shell hands the terminal to the foreground group with `tcsetpgrp`. So Ctrl-C and Ctrl-Z reach only that job, never the shell or the background jobs. A job stopped with Ctrl-Z goes into the `JobManager`, and `fg`/`bg` resume it with `SIGCONT`.
- **No zombies:** before each prompt the shell collects finished background processes with `waitpid(-1, WNOHANG)` and prints `[n] Done ...`, like bash.
- **Line editor:** `RawModeGuard` switches the terminal to raw mode (no echo, no line buffering, Ctrl-C as a normal key) and restores it in its destructor (RAII). After every key the prompt and text are redrawn with ANSI escape codes. The editor works out rows and columns itself, so long lines that wrap can still be edited.
- **RAII** is also used by `SavedStdio`, which restores stdin/stdout after a builtin runs with a redirection (`pwd > out.txt`).

## Code layout

| File | What it does |
|---|---|
| `src/main.cpp` | Creates the `Shell` and runs it |
| `src/shell.cpp` | Main loop, prompt, registers the builtins |
| `src/line_editor.cpp` | `LineEditor` and `RawModeGuard`: keys, editing, history browsing, redrawing |
| `src/completer.cpp` | TAB completion of commands and file names |
| `src/parser.cpp` | Tokenizer and parser, `$VAR` and wildcard expansion |
| `src/executor.cpp` | Runs pipelines: fork, pipes, redirection |
| `src/job_manager.cpp` | Job table, foreground/background, terminal ownership |
| `src/builtins.cpp` | Builtin registry and `cd`, `pwd`, `echo`, `exit`, `pinfo`, `search`, `history`, `jobs`, `fg`, `bg` |
| `src/ls_command.cpp` | `ls` with `-a` / `-l` |
| `src/history.cpp` | Stores and saves the history |
| `src/utils.cpp` | Small shared helpers |
| `include/*.h` | One header per class (`shell.h` shows how they fit together) |

## Tests

- `tests/run_tests.sh` — 47 checks that pipe commands into the shell and compare the output, e.g. `ls -l` against the real `ls -l`.
- `tests/interactive_tests.py` — 20 checks that start the shell in a pseudo-terminal and type keys like a person: arrow keys, history, TAB, Ctrl-C, Ctrl-Z / `fg`, Ctrl-D.
- GitHub Actions runs both on every push (see the badge above).
