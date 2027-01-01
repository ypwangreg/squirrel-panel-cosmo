#!/bin/sh
# The finished program from outside: command line, HTTP, a real rime_deployer when there is one.
# check.sh [PROGRAM]
P=${1:-o/squirrel-panel.com}; H=$(dirname "$0"); D=$(mktemp -d); PID=; BAD=0; N=0
trap '[ -n "$PID" ] && kill $PID 2>/dev/null; rm -rf "$D"' EXIT
ok() { N=$((N + 1)); if [ "$1" -ne 0 ]; then BAD=$((BAD + 1)); echo "FAIL $2"; fi; }
has() { case $1 in *"$2"*) ok 0;; *) ok 1 "$3: $(printf %.200s "$1")";; esac; }
eq() { [ "$1" = "$2" ]; ok $? "$3: $1, not $2"; }
mkdir "$D/u"; cp "$H"/ice/*.yaml "$D/u"
run() { sh "$P" --frontend "${F:-ibus}" --user-dir "$D/u" "$@" 2>&1; }
has "$(sh "$P" --version)" 2.0.5 version
PE=$(od -An -tu4 -j60 -N4 "$P" | tr -d ' '); [ "$PE" -lt 65000 ]; ok $? "the PE header is at $PE: LiberNT looks at the first 64 KB"
eq "$(dd if="$P" bs=1 skip="$PE" count=2 2>/dev/null)" PE "PE header"
has "$(run --no-deploy --api /api/state '{}')" '"pageSize":5' state
has "$(run --no-deploy --api /api/state '{"a":')" "bad JSON" "bad JSON"
has "$(run --no-deploy --api /api/file/write '{"file":"../x.custom.yaml","text":"a: 1"}')" error "path outside"
[ ! -e "$D/x.custom.yaml" ]; ok $? "file outside was written"
run --no-deploy --no-browser > "$D/log" 2>&1 & PID=$!
i=0; while ! grep -q 'http://127' "$D/log" && [ $i -lt 100 ]; do sleep 0.1; i=$((i + 1)); done
U=$(sed -n 's/.*\(http:\/\/127[^ ]*\).*/\1/p' "$D/log" | head -1); C=${U#*#}; B=${U%%/#*}
st() { curl -s -m 10 -o "$D/out" -w '%{http_code}' "$@"; }
eq "$(st "$B/")" 200 page; has "$(curl -sI -m 5 "$B/"; curl -s -D - -o /dev/null -m 5 "$B/")" "default-src 'none'" CSP
eq "$(st "$B/nothing.js")" 404 "no such file"; eq "$(st --path-as-is "$B/../src/main.c")" 404 "path up"
eq "$(st -d '{}' "$B/api/state")" 403 "no token"
eq "$(st -d '{"code":"wrong"}' "$B/api/session")" 403 "wrong code"
eq "$(st -H 'Host: evil.example' -d "{\"code\":\"$C\"}" "$B/api/session")" 403 "other Host"
eq "$(st -H 'Origin: http://evil.example' -d "{\"code\":\"$C\"}" "$B/api/session")" 403 "other Origin"
eq "$(st -d "{\"code\":\"$C\"}" "$B/api/session")" 200 session; K=$(sed 's/.*"token":"\([^"]*\)".*/\1/' "$D/out")
eq "$(st -d "{\"code\":\"$C\"}" "$B/api/session")" 403 "code used twice"
eq "$(st -H "X-Token: $K" -d '{}' "$B/api/state")" 200 "with token"
eq "$(st -H "X-Token: ${K}x" -d '{}' "$B/api/state")" 403 "wrong token"
eq "$(st -H "X-Token: $K" -H 'Origin: http://evil.example' -d '{}' "$B/api/state")" 403 "token from elsewhere"
eq "$(st -H "X-Token: $K" -d '{}' "$B/api/quit")" 200 quit
i=0; while kill -0 $PID 2>/dev/null && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done; ! kill -0 $PID 2>/dev/null; ok $? "still running after quit"; PID=
if command -v rime_deployer > /dev/null; then
  printf 'patch:\n  # mine\n  schema_list:\n    - schema: luna_pinyin\n  menu/page_size: 7\n' > "$D/u/default.custom.yaml"; rm "$D/u/rime_ice.schema.yaml" "$D/u/default.yaml"
  OUT=$(run --api /api/deploy '{}'); [ -d "$D/u/build" ]; ok $? "deploy: $OUT"
  grep -q 'page_size: 7' "$D/u/build/default.yaml"; ok $? "page size in build"
  sleep 1.1  # librime compares whole seconds
  printf 'patch:\n  menu/page_size: [7\n' > "$D/u/default.custom.yaml"
  OUT=$(run --api /api/deploy '{}'); has "$OUT" '"issues":[{"file":"default.custom.yaml"' "a broken file is named"
else echo "no rime_deployer here: deployment not checked"; fi
echo "$((N - BAD)) program checks passed, $BAD failed"; [ $BAD -eq 0 ]
