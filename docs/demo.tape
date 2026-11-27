# Records the demo GIF for the README.
#
# Easiest: run the "Record demo" workflow on GitHub (Actions tab), then
# download the "demo-gif" artifact and save it as docs/demo.gif.
#
# Or locally:
# 1. Install vhs: https://github.com/charmbracelet/vhs
# 2. Build the shell:  make
# 3. Record:           vhs docs/demo.tape      (creates docs/demo.gif)

Output docs/demo.gif

Set Shell "bash"
Set FontSize 18
Set Width 1100
Set Height 650
Set TypingSpeed 60ms

Hide
Type "clear && ./shell" Enter
Sleep 500ms
Show

# Variables, wildcards and pipes
Type "echo Hello $USER" Enter
Sleep 1s
Type "cat src/*.cpp | wc -l" Enter
Sleep 1.5s
Type "ls -l src | head -4" Enter
Sleep 2s

# TAB completion and the UP arrow (TAB adds the space after "makefile")
Type "cat mak"
Sleep 500ms
Tab
Sleep 500ms
Type "| head -3" Enter
Sleep 1.5s
Up
Sleep 1s
Ctrl+C

# Job control: Ctrl-Z, jobs, bg
Type "sleep 100" Enter
Sleep 1s
Ctrl+Z
Sleep 1s
Type "jobs" Enter
Sleep 1s
Type "bg" Enter
Sleep 1s
Type "jobs" Enter
Sleep 1.5s

# Process info and history
Type "pinfo" Enter
Sleep 1.5s
Type "history 5" Enter
Sleep 2s
