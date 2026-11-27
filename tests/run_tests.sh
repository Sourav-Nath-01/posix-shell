#!/usr/bin/env bash
# Feeds commands to the shell (non-interactive mode) and compares the output.
# Usage: make test

BIN="$(cd "$(dirname "$0")/.." && pwd)/shell"
WORK=$(cd "$(mktemp -d)" && pwd -P)
trap 'rm -rf "$WORK"' EXIT
export HOME="$WORK/home" LC_ALL=C     # keep history and ls output independent of the user
mkdir -p "$HOME" "$WORK/d1/inner" "$WORK/d2"
cd "$WORK" || exit 1
printf 'b\na\nc\n' > f.txt
touch d1/inner/deep.txt d2/.hidden

pass=0 fail=0
report() {   # report <name> <ok?> <input> <expected> <got>
    if [ "$2" = 1 ]; then pass=$((pass + 1)); return; fi
    fail=$((fail + 1))
    printf 'FAIL: %s\n  input:    %s\n  expected: %s\n  got:      %s\n' "$1" "$3" "$4" "$5"
}
check() {    # check <name> <input> <expected output>
    local out; out=$(printf '%s\n' "$2" | "$BIN" 2>&1)
    report "$1" "$([ "$out" = "$3" ] && echo 1)" "$2" "$3" "$out"
}
check_re() { # check_re <name> <input> <regex the output must match>
    local out; out=$(printf '%s\n' "$2" | "$BIN" 2>&1)
    report "$1" "$([[ $out =~ $3 ]] && echo 1)" "$2" "$3" "$out"
}

# parsing
check "spaces and tabs"        $'echo   a \t  b'                 'a b'
check "quotes keep spaces"     'echo "a   b" '\''c'\'''         'a   b c'
check "semicolons"             'echo a ;   ; echo b'            $'a\nb'
check "blank line"             '   '                            ''
check "syntax error"           'ls |'                           "syntax error near '|'"
check "unknown command"        'nosuchcmd'                      'nosuchcmd: command not found'

# cd / pwd
check "cd and ~"               $'cd d1\npwd\ncd ~\npwd'         "$WORK/d1"$'\n'"$WORK"
check "cd with no args"        $'cd d1/inner\ncd\npwd'          "$WORK"
check "cd -"                   $'cd d1\ncd -'                   "$WORK"
check "cd .."                  $'cd d1/inner\ncd ..\npwd'       "$WORK/d1"
check "cd too many args"       'cd d1 d2'                       'cd: Invalid arguments'

# ls (compared with the real ls)
check "ls"                     'ls'                             "$(ls -1)"
check "ls -l"                  'ls -l'                          "$(ls -l)"
check "ls -la dir"             'ls -la d1'                      "$(ls -la d1)"
check "ls flags after name"    'ls d2 -a -l'                    "$(ls -al d2)"
check "ls two dirs"            'ls -la d1 d2'                   "$(ls -la d1 d2)"
check "ls a file"              'ls -l f.txt'                    "$(ls -l f.txt)"
check "ls ~"                   $'cd d1\nls ~'                   "$(ls -1)"

# redirection and pipes
check "> and <"                $'echo hi > o.txt\ncat < o.txt'  'hi'
check ">> appends"             $'echo x > o.txt\necho y >> o.txt\ncat o.txt'  $'x\ny'
check "no spaces"              'cat f.txt|sort>s.txt;cat s.txt' $'a\nb\nc'
check "missing input file"     'cat < nope.txt'                 'nope.txt: No such file or directory'
check "3-stage pipe"           'cat f.txt | sort | head -2'     $'a\nb'
check "pipe with >>"           $'echo x > p.txt\ncat f.txt | wc -l >> p.txt\ncat p.txt'  $'x\n3'
check "quoted grep in pipe"    'ls | grep ".txt"'               "$(ls | grep '.txt')"
check "builtin in pipe"        'echo hi | wc -c'                '3'
check "spec example"           'ls | grep txt > out.txt; cat < f.txt | wc -l > lines.txt; cat lines.txt'  '3'

# wildcards and variables
check "wildcard"               'echo *.txt'                     "$(echo *.txt)"
check "wildcard in a folder"   'ls d1/*'                        "$(ls d1/*)"
check "wildcard in a pipe"     'cat f*.txt | wc -l'             '3'
check "no match stays as is"   'echo nomatch*'                  'nomatch*'
check "quoted wildcard"        'echo "*.txt"'                   '*.txt'
check "variable"               'echo $HOME'                     "$HOME"
check "variable in quotes"     'echo "home=$HOME"'              "home=$HOME"
check "single quotes keep \$"  "echo '\$HOME'"                  '$HOME'
check "unset variable"         'echo a $NO_SUCH_VARIABLE b'     'a b'
check "cd to a variable"       $'cd $HOME\npwd'                 "$HOME"

# background jobs
check_re "background job"      $'sleep 0.3 &\njobs\nsleep 0.5\necho next' \
         $'^\\[1\\] [0-9]+\n\\[1\\] Running  sleep 0\\.3\n\\[1\\] Done  sleep 0\\.3\nnext$'
check_re "& then ;"            'sleep 0.1 & ; echo fg'          $'^\\[1\\] [0-9]+\nfg$'

# search / pinfo
check "search file"            'search deep.txt'                'True'
check "search folder"          'search inner'                   'True'
check "search missing"         'search nope'                    'False'
check_re "pinfo"               'pinfo'                          $'^Process Status -- R\\+?\nmemory -- [0-9]+\nExecutable Path -- .*shell$'
check "pinfo bad pid"          'pinfo abc'                      "pinfo: invalid pid 'abc'"

# history (kept in $HOME, 20 max, repeats skipped, survives restarts)
rm -f "$HOME/.posix_shell_history"
check "history"                $'echo a\necho a\nhistory'       $'a\na\necho a\nhistory'
check "history across runs"    'history 2'                      $'history\nhistory 2'
check "history keeps 20"       "$(for i in $(seq 25); do echo "true $i"; done; echo 'history 30 | wc -l')"  '20'

echo "$pass passed, $fail failed"
[ "$fail" = 0 ]
