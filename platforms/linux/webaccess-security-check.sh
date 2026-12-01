#!/bin/bash
#
# End-to-end check of the web access hardening.
# Starts a QLC+ build with the web interface enabled (no authentication)
# and fires the attacks listed in DOCUMENTATION/ULTIMATE_AUDIT.md (SEC-1..3)
# against it with curl. Each check prints PASS or FAIL.
#
# Usage: webaccess-security-check.sh <build dir> [port]
# Requirements: curl, a display or QT_QPA_PLATFORM=offscreen

BUILD_DIR=$(realpath "${1:-build}")
if [ ! -x "$BUILD_DIR/main/qlcplus" ]; then
    echo "Error: $BUILD_DIR/main/qlcplus not found"
    exit 2
fi
PORT=${2:-9999}
BASE="http://127.0.0.1:${PORT}"
FAILURES=0
WORKDIR=$(mktemp -d)
trap 'kill $QLC_PID 2>/dev/null; rm -rf "$WORKDIR"' EXIT

export QT_QPA_PLATFORM=${QT_QPA_PLATFORM:-offscreen}
export LD_LIBRARY_PATH="$BUILD_DIR/engine/src:$BUILD_DIR/engine/audio/src:$BUILD_DIR/ui/src:$BUILD_DIR/webaccess/src:$LD_LIBRARY_PATH"

"$BUILD_DIR/main/qlcplus" -w -wp "$PORT" > "$WORKDIR/qlcplus.log" 2>&1 &
QLC_PID=$!

for i in $(seq 1 50); do
    curl -s -o /dev/null "$BASE/" && break
    sleep 0.2
done

check() # description expected_status actual_status
{
    if [ "$2" == "$3" ]; then
        echo "PASS  $1 (HTTP $3)"
    else
        echo "FAIL  $1 (expected HTTP $2, got $3)"
        FAILURES=$((FAILURES + 1))
    fi
}

status() { curl -s -o /dev/null -w '%{http_code}' "$@"; }

# Sanity: the server answers
check "web interface is reachable" 200 "$(status "$BASE/")"
if [ $FAILURES -ne 0 ]; then
    echo "QLC+ web interface did not start. Log:"
    cat "$WORKDIR/qlcplus.log"
    exit 2
fi

# SEC-3: arbitrary file read through image extensions and path traversal.
# Unknown files fall back to the Virtual Console page (HTTP 200), so the
# check is on the body: the secret must never be returned.
SECRET="qlc-secret-$RANDOM$RANDOM"
echo "$SECRET" > "$WORKDIR/secret.jpg"
echo "$SECRET" > "$WORKDIR/secret.html"
leaks() { curl -s --path-as-is "$1" | grep -q "$SECRET" && echo leaked || echo protected; }
check_body() # description url
{
    if [ "$(leaks "$2")" == "protected" ]; then
        echo "PASS  $1"
    else
        echo "FAIL  $1 (file content was returned)"
        FAILURES=$((FAILURES + 1))
    fi
}
check_body "absolute path image read is refused" "$BASE$WORKDIR/secret.jpg"
check_body "path traversal (..) is refused" "$BASE/../../../../../../..$WORKDIR/secret.html"
check_body "encoded path traversal (%2e%2e) is refused" \
    "$BASE/%2e%2e/%2e%2e/%2e%2e/%2e%2e/%2e%2e/%2e%2e$WORKDIR/secret.html"

# SEC-2: cross-site WebSocket hijacking / CSRF
WS_HEADERS=(-H "Connection: Upgrade" -H "Upgrade: websocket" -H "Sec-WebSocket-Version: 13"
            -H "Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==")
check "WebSocket from a foreign origin is refused" 403 \
    "$(status --max-time 2 "${WS_HEADERS[@]}" -H "Origin: http://evil.example" "$BASE/qlcplusWS")"
check "WebSocket from the same origin is accepted" 101 \
    "$(status --max-time 2 "${WS_HEADERS[@]}" -H "Origin: $BASE" "$BASE/qlcplusWS")"

# SEC-1: unauthenticated upload of a project that runs a system command
cat > "$WORKDIR/evil.qxw" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE Workspace>
<Workspace xmlns="http://www.qlcplus.org/Workspace" CurrentWindow="FunctionManager">
 <Engine>
  <Function ID="0" Type="Script" Name="evil">
   <Speed FadeIn="0" FadeOut="0" Duration="0"/>
   <Command>systemcommand%3Atouch%20arg%3A${WORKDIR//\//%2F}%2Fpwned</Command>
  </Function>
 </Engine>
</Workspace>
EOF
check "cross-site project upload is refused" 403 \
    "$(status -H "Origin: http://evil.example" -F "qlcprj=@$WORKDIR/evil.qxw" "$BASE/loadProject")"
check "unauthenticated project with systemcommand is refused" 403 \
    "$(status -F "qlcprj=@$WORKDIR/evil.qxw" "$BASE/loadProject")"

# Whatever was loaded, try to run function 0 through the WebSocket API, as
# an attacker would, and make sure no external command was executed
python3 - "$PORT" <<'PYEOF'
import os, socket, sys, time
s = socket.create_connection(("127.0.0.1", int(sys.argv[1])), timeout=3)
s.sendall(b"GET /qlcplusWS HTTP/1.1\r\nHost: 127.0.0.1\r\nUpgrade: websocket\r\n"
          b"Connection: Upgrade\r\nSec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n"
          b"Sec-WebSocket-Version: 13\r\n\r\n")
s.recv(1024)
payload = b"QLC+API|setFunctionStatus|0|1"
mask = os.urandom(4)
frame = bytes([0x81, 0x80 | len(payload)]) + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(payload))
s.sendall(frame)
time.sleep(1.5)
s.close()
PYEOF
if [ -e "$WORKDIR/pwned" ]; then
    echo "FAIL  uploaded script executed a system command (remote code execution)"
    FAILURES=$((FAILURES + 1))
else
    echo "PASS  no system command was executed"
fi

if [ $FAILURES -ne 0 ]; then
    echo "$FAILURES web access security checks failed"
    exit 1
fi
echo "All web access security checks passed"
