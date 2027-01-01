#!/usr/bin/env bash
# JMAP fixture server for Pavillion tests.
#
# Bash, socat, the openssl CLI, and jq. Started and stopped by `make test`
# through scripts/run-fixture.sh; the URL and test CA reach the Unity runner
# through PAV_FIXTURE_URL, PAV_FIXTURE_CA, and PAV_FIXTURE_HTTP
# (build/fixture-state.txt holds the https port on line 1, the CA path on
# line 2, and the http port on line 3).
#
# socat terminates TLS and forks one `jmapfix.sh --handle` per connection.
# Each connection carries one request and is closed after the response.
# The handler reads the whole Content-Length body before it writes a
# response. Leaving those bytes unread makes close() send RST. Windows
# then discards the response that was already sent, and curl reports
# CURLE_PARTIAL_FILE with 0 bytes. Linux usually still delivers it.
# The body lands in a mktemp file under build/. A missing file after that
# read is an empty body, not a second wait on stdin.
# A large body has the same race the other way: if the handler exits
# before socat has read the pipe, Windows drops the unread tail. The
# 3 MiB route writes a checked file, sends it in small blocks, and waits
# before the handler exits.
# State shared across requests lives in build/fixture-run/ and is reset on
# every start: proxy-cut (flag file), events.count, blobs/<blobId>, and
# mailstate.json (Identity and Mailbox objects, changed by Mailbox/set).
# A directory lock covers the read-modify-write. socat forks one process
# per connection, so the lock cannot live in memory.
# A parallel Unity worker prefixes every path with /w/<id>. The handler
# strips that prefix, uses build/fixture-run/<id>, seeds that directory on
# first use, and writes Session URLs with the same prefix. A request with
# no prefix still uses build/fixture-run. Windows jq is a native binary, so
# a --arg value that starts with / is rewritten as a Windows path. Session
# rewrite passes the worker id and lets jq write /w/<id>.
#
# Scripted cases (query parameters on the request URL):
#
#   ?error=401           -> HTTP 401 with WWW-Authenticate
#   ?error=429           -> HTTP 429 with Retry-After: 1
#   ?error=503           -> HTTP 503 with Retry-After: 1
#   ?error=cannotCalculateChanges -> on POST /jmap/api, every method call
#                           answers the cannotCalculateChanges error
#   ?error=stateMismatch -> same, with stateMismatch
#   ?slow=1              -> delay the response by 2 seconds
#   ?proxy=cut           -> set the cut and close without responding
#   ?proxy=restore       -> clear the cut, then serve the request
#   ?emails=N            -> on GET /jmap/session, a1's Inbox then has N generated
#                           messages (0 clears them). Capped at 5000.
#   ?contacts=1          -> on GET /jmap/session, advertise JMAP Contacts.
#                           Mail tests leave this off so a contacts walk does
#                           not ride every mailbox cycle. Contacts tests set it.
#   ?cid=1               -> on GET /jmap/session, e0 is a Content-ID letter and
#                           blob b0 is that raw message.
#   ?remote=1            -> on GET /jmap/session, e0's HTML names one image on
#                           this fixture host. A later download of b0 is that
#                           raw message, even if an earlier test left a blob.
#   ?challenge=1         -> on GET /jmap/session, e0's HTML names one image
#                           that answers 403 with cf-mitigated: challenge.
#   ?redirect=1          -> on GET /jmap/session, e0's HTML names one http
#                           image that answers 301 to the https pixel. A later
#                           download of b0 is that raw message.
#   ?hop=1               -> on GET /jmap/session, e0's HTML names one https
#                           image that answers 302 to a relative Location on
#                           the same host. A later download of b0 is that raw
#                           message.
#   ?emailHold=1|0       -> on POST /jmap/proxy, hold or release Email/query
#                           pages whose position is past 0. A held page waits
#                           up to 15 seconds.
#   ?emailDelta=1|0      -> on POST /jmap/proxy, save or delete
#                           build/fixture-run/email-delta.json. A saved body
#                           has to be a JSON object. Account a1 reads that
#                           file on Email, Thread, and Mailbox calls. A missing
#                           file is an empty object, and a mailbox-only object
#                           does not change Email/changes.
#   ?pushFail=1|0        -> on POST /jmap/proxy, refuse or restore EventSource
#   ?pushDrop=1          -> on POST /jmap/proxy, close the held EventSource
#   ?pushState=1         -> on POST /jmap/proxy, send one StateChange on the stream
#
# A method call whose arguments carry "__error": "cannotCalculateChanges" or
# "stateMismatch" answers that error for that call only.
#
# While the cut is set every request is closed without a response, except
# POST /jmap/proxy and any request carrying proxy=restore.
#
# Routes:
#   GET  /.well-known/jmap     -> 302 to https://<Host>/jmap/session
#   GET  /rel/well-known      -> 307, lowercase `location: /jmap/session` (relative, like Stalwart)
#   GET  /rel/insecure        -> 302 to http://<Host>/jmap/session (not https)
#   GET  /html                -> 200 text/html page (a portal, not a session)
#   GET  /xhost               -> 302 to https://localhost:<port>/authcheck (another host)
#   GET  /authcheck           -> Session only when no Authorization header came; else 400
#   GET  /jmap/session         -> Session for the Host's domain (test-a.local
#                                 when the Host is not a fixture domain)
#   POST /jmap/api             -> Identity/Mailbox get, changes, and set,
#                                 Email/set, and AddressBook/ContactCard get,
#                                 query, changes, and ContactCard/set.
#                                 Email/get and Email/changes merge those
#                                 Email/set patches. Other methods stay canned
#                                 unless an overlay is saved.
#                                 The jq program is tests/support/jmap-api.jq,
#                                 read with jq -f. A body that names no
#                                 AddressBook/ or ContactCard/ method uses
#                                 tests/support/jmap-api-mail.jq. Windows
#                                 cannot take either program on the command
#                                 line. Recorded fixtures load once into
#                                 build/fixture-recorded.json.
#   GET  /jmap/events          -> held EventSource; StateChange on demand; drops
#   POST /jmap/upload          -> store the body, return a blobId
#   GET  /img/pixel.png        -> a 1x1 PNG
#   GET  /img/moved.png        -> 301 to https://127.0.0.1:<https>/img/pixel.png
#   GET  /img/hop.png          -> 302 to a relative Location for /img/pixel.png
#   GET  /bytes/3m             -> 3 MiB of zeros from a checked file, for the memory body cap
#   GET  /jmap/download/<id>   -> the stored blob bytes, including the
#                                 /<account>/<blob>/<name> form the client
#                                 builds when downloadUrl has no placeholders
#   POST /jmap/proxy?cut=1     -> set the cut; ?restore=1 clears it
#   POST /jmap/proxy?emailReset=1 -> clear Email/set patches, Email state, and the trace.
#                                 Session GET does not reset those: sync.now
#                                 fetches the Session again, and a reset there
#                                 would undo another client's Email/set.
#   OPTIONS *                  -> 204 with CORS headers
#
# tests/support/fixtures/*.json holds recorded responses from record.sh.
# A file with method, arguments, and response is served when that method
# call's arguments match. Every other call, including the scripted Mailbox
# and Identity state, is unchanged. A file with no method is ignored.

set -u
set -f
export LC_ALL=C

self_dir=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
self="$self_dir/$(basename -- "$0")"
root=$(CDPATH='' cd -- "$self_dir/../.." && pwd)
build="$root/build"
run="$build/fixture-run"
worker_prefix=""
ca_dir="$build/test-ca"
key_file="$ca_dir/test-ca.key"
cert_file="$ca_dir/test-ca.crt"
state_file="$build/fixture-state.txt"

DOMAINS="test-a.local test-b.local"
# id email name
ACCOUNTS="a1 andrew@test-a.local Andrew
a2 alice@test-a.local Alice
b1 bob@test-b.local Bob
b2 carol@test-b.local Carol
b3 dave@test-b.local Dave"

# JSON in the same byte form as a default json.dumps: ", " and ": "
# separators, non-ASCII escaped as lowercase \uXXXX.
JQ_LIB='
def hex4: [(. / 4096 | floor) % 16, (. / 256 | floor) % 16, (. / 16 | floor) % 16, . % 16]
  | map("0123456789abcdef"[.:.+1]) | join("");
def asc: explode | map(
    if . < 128 then [.] | implode
    elif . < 65536 then "\\u" + hex4
    else (. - 65536) as $v
      | "\\u" + ((55296 + ($v / 1024 | floor)) | hex4)
      + "\\u" + ((56320 + ($v % 1024)) | hex4)
    end) | join("");
def py0: if type == "object" then
    "{" + ([to_entries[] | (.key | tojson) + ": " + (.value | py0)] | join(", ")) + "}"
  elif type == "array" then "[" + (map(py0) | join(", ")) + "]"
  else tojson end;
def py: py0 | asc;
'

# ---------------------------------------------------------------- responses

reason() {
  case "$1" in
    100) echo "Continue" ;;
    200) echo "OK" ;;
    204) echo "No Content" ;;
    301) echo "Moved Permanently" ;;
    302) echo "Found" ;;
    307) echo "Temporary Redirect" ;;
    400) echo "Bad Request" ;;
    401) echo "Unauthorized" ;;
    403) echo "Forbidden" ;;
    404) echo "Not Found" ;;
    429) echo "Too Many Requests" ;;
    501) echo "Not Implemented" ;;
    503) echo "Service Unavailable" ;;
    *) echo "Unknown" ;;
  esac
}

status_line() {
  printf 'HTTP/1.1 %s %s\r\nServer: PavillionFixture/0.1\r\nDate: %s\r\n' \
    "$1" "$(reason "$1")" "$(date -u '+%a, %d %b %Y %H:%M:%S GMT')"
}

# send_json CODE BODY [HEADER-LINE...]
send_json() {
  local code=$1 body=$2 h
  shift 2
  status_line "$code"
  printf 'Content-Type: application/json\r\nContent-Length: %s\r\nConnection: close\r\n' "${#body}"
  for h in "$@"; do printf '%s\r\n' "$h"; done
  printf '\r\n%s' "$body"
}

# send_error CODE MESSAGE EXPLANATION (HTML error page, as for 400 and 501)
send_error() {
  local body
  body=$(printf '<!DOCTYPE HTML>\n<html lang="en">\n    <head>\n        <meta charset="utf-8">\n        <title>Error response</title>\n    </head>\n    <body>\n        <h1>Error response</h1>\n        <p>Error code: %s</p>\n        <p>Message: %s.</p>\n        <p>Error code explanation: %s - %s.</p>\n    </body>\n</html>' "$1" "$2" "$1" "$3")
  body="$body"$'\n'
  status_line "$1"
  printf 'Connection: close\r\nContent-Type: text/html;charset=utf-8\r\nContent-Length: %s\r\n\r\n%s' "${#body}" "$body"
}

not_found() {
  send_json 404 '{"error": {"code": "notFound", "description": "not found"}}'
}

# --------------------------------------------------------------- the server

session_json() {
  local domain=$1 list
  list=$(printf '%s\n' "$ACCOUNTS" | while read -r id email name; do
    case "$email" in (*"@$domain") printf '%s\t%s\t%s\n' "$id" "$email" "$name" ;; esac
  done)
  printf '%s' "$list" | jq -R -s -r --arg domain "$domain" "$JQ_LIB"'
    [split("\n")[] | select(length > 0) | split("\t") | {id: .[0], email: .[1], name: .[2]}] as $acc
    | {
        apiUrl: "https://\($domain)/jmap/api",
        downloadUrl: "https://\($domain)/jmap/download",
        uploadUrl: "https://\($domain)/jmap/upload",
        eventSourceUrl: "https://\($domain)/jmap/events",
        state: "state-1",
        primaryAccounts: {mail: (if ($acc | length) > 0 then $acc[0].id else "" end)},
        accounts: (reduce $acc[] as $a ({}; .[$a.id] = {
          name: $a.name, isPersonal: true, isReadOnly: false,
          username: $a.email, from: $a.email,
          accountCapabilities: {
            "urn:ietf:params:jmap:mail": {},
            "urn:ietf:params:jmap:submission": {},
            "urn:ietf:params:jmap:calendars": {},
            "urn:ietf:params:jmap:filenode": {}
          }
        })),
        capabilities: {
          "urn:ietf:params:jmap:mail": {
            maxSizeAttachment: 26214400, maxConcurrentUpload: 6,
            maxConcurrentDownload: 6, maxSizeRequest: 10485760,
            maxSizeUpload: 26214400, maxCallsInRequest: 64,
            maxObjectsInGet: 500, maxObjectsInSet: 500, maxObjectsInQuery: 500,
            collapsable: false, maxScheduledSends: 0
          },
          "urn:ietf:params:jmap:submission": {},
          "urn:ietf:params:jmap:calendars": {},
          "urn:ietf:params:jmap:filenode": {}
        },
        limits: {
          maxSizeRequest: 10485760, maxSizeUpload: 26214400,
          maxConcurrentRequests: 64, maxCallsInRequest: 64,
          maxObjectsInGet: 500, maxObjectsInSet: 500, maxObjectsInQuery: 500,
          collapsable: false, maxScheduledSends: 0
        }
      } | py'
}

socat_pid=""
http_pid=""

stop_server() {
  trap - TERM INT HUP EXIT
  if [ -n "$http_pid" ]; then
    if command -v pkill >/dev/null 2>&1; then pkill -TERM -P "$http_pid" 2>/dev/null || true; fi
    kill -TERM "$http_pid" 2>/dev/null || true
    wait "$http_pid" 2>/dev/null || true
  fi
  if [ -n "$socat_pid" ]; then
    if command -v pkill >/dev/null 2>&1; then pkill -TERM -P "$socat_pid" 2>/dev/null || true; fi
    kill -TERM "$socat_pid" 2>/dev/null || true
    wait "$socat_pid" 2>/dev/null || true
  fi
  exit 0
}

serve() {
  local d i port httpport ready

  for tool in socat openssl jq curl; do
    command -v "$tool" >/dev/null 2>&1 || { echo "jmapfix: $tool is required" >&2; exit 1; }
  done
  [ -f "$self_dir/jmap-api.jq" ] || { echo "jmapfix: jmap-api.jq is required" >&2; exit 1; }
  [ -f "$self_dir/jmap-api-mail.jq" ] || { echo "jmapfix: jmap-api-mail.jq is required" >&2; exit 1; }

  bash "$self_dir/testca.sh" "$ca_dir" || exit 1

  rm -rf "$run"
  rm -f "$build/fixture-access.log"
  mkdir -p "$run/blobs"
  seed_contact_photo "$run/blobs/photo1"
  seed_mailstate > "$run/mailstate.json" || { echo "jmapfix: mail state failed" >&2; exit 1; }
  load_recorded "$root/tests/support/fixtures" "$build/fixture-recorded.json"
  for d in $DOMAINS; do
    session_json "$d" > "$run/session-$d.json" || { echo "jmapfix: session JSON failed" >&2; exit 1; }
  done

  trap stop_server TERM INT HUP EXIT

  ready=0
  for _ in $(seq 1 50); do
    port=$(( 20000 + RANDOM % 30000 ))
    socat OPENSSL-LISTEN:"$port",bind=127.0.0.1,reuseaddr,fork,cert="$cert_file",key="$key_file",verify=0 \
      EXEC:"$BASH $self --handle" 2>>"$run/socat.log" &
    socat_pid=$!
    for i in $(seq 1 50); do
      kill -0 "$socat_pid" 2>/dev/null || break
      if curl -sk --max-time 1 -o /dev/null "https://127.0.0.1:$port/jmap/session"; then
        ready=1
        break
      fi
      sleep 0.1
    done
    [ "$ready" = 1 ] && break
    kill "$socat_pid" 2>/dev/null || true
    wait "$socat_pid" 2>/dev/null || true
    socat_pid=""
  done
  [ "$ready" = 1 ] || { echo "jmapfix: could not listen on a free port" >&2; exit 1; }

  printf '%s\n' "$port" > "$run/https-port"
  ready=0
  for _ in $(seq 1 50); do
    httpport=$(( 20000 + RANDOM % 30000 ))
    [ "$httpport" = "$port" ] && continue
    socat TCP-LISTEN:"$httpport",bind=127.0.0.1,reuseaddr,fork \
      EXEC:"$BASH $self --handle" 2>>"$run/socat.log" &
    http_pid=$!
    for i in $(seq 1 50); do
      kill -0 "$http_pid" 2>/dev/null || break
      if curl -s --max-time 1 -o /dev/null "http://127.0.0.1:$httpport/img/pixel.png"; then
        ready=1
        break
      fi
      sleep 0.1
    done
    [ "$ready" = 1 ] && break
    kill "$http_pid" 2>/dev/null || true
    wait "$http_pid" 2>/dev/null || true
    http_pid=""
  done
  [ "$ready" = 1 ] || { echo "jmapfix: could not listen on a free http port" >&2; exit 1; }
  printf '%s\n' "$httpport" > "$run/mail-http"

  printf '%s\n%s\n%s\n' "$port" "$cert_file" "$httpport" > "$state_file.tmp"
  mv "$state_file.tmp" "$state_file"
  echo "JMAP fixture server listening on https://127.0.0.1:$port"
  wait "$socat_pid"
}

# ------------------------------------------------------- one request handler

query=""

# qget KEY: first non-blank value of KEY in the query string, URL-decoded.
qget() {
  local pair v IFS='&'
  for pair in $query; do
    case "$pair" in
      "$1="*)
        v=${pair#*=}
        [ -n "$v" ] || continue
        v=${v//+/ }
        printf '%b' "${v//%/\\x}"
        return 0
        ;;
    esac
  done
  return 1
}

is_cut() { [ -f "$run/proxy-cut" ]; }

serve_events() {
  local n=0
  if [ -f "$run/push-fail" ]; then
    echo x >> "$run/events.count"
    send_error 503 "EventSource refused" "push is unavailable"
    exit 0
  fi
  status_line 200
  printf 'Content-Type: text/event-stream\r\nCache-Control: no-cache\r\nConnection: keep-alive\r\n\r\n'
  echo x >> "$run/events.count"
  printf ': open\n\n' || exit 0
  while true; do
    is_cut && exit 0
    if [ -f "$run/push-drop" ]; then
      rm -f "$run/push-drop"
      exit 0
    fi
    if [ -f "$run/push-state" ]; then
      rm -f "$run/push-state"
      printf 'event: StateChange\ndata: {"@type":"StateChange","changed":{"a1":{"Email":"em-2","Thread":"th-2","Mailbox":"mbx-2"},"a2":{"Email":"em-2"}}}\n\n' || exit 0
    fi
    n=$((n + 1))
    if [ $((n % 20)) -eq 0 ]; then
      printf ': ping\n\n' || exit 0
    fi
    sleep 0.1
  done
}

synth_fixture_blob() {
  local blob=$1 n kind host http html tmp
  case "$blob" in
    b[0-9]*) n=${blob#b} ;;
    *) return 1 ;;
  esac
  kind=""
  host="localhost"
  http=""
  if [ -f "$run/mail-kind" ]; then kind=$(tr -d '\n' < "$run/mail-kind"); fi
  if [ -f "$run/mail-host" ]; then host=$(tr -d '\n' < "$run/mail-host"); fi
  if [ -f "$run/mail-http" ]; then http=$(tr -d '\n' < "$run/mail-http"); fi
  html="<p>Hello e${n}</p>"
  if [ "$kind" = "remote" ] && [ "$n" = "0" ]; then
    html="<p>Hello e0</p><img src=\"https://${host}${worker_prefix}/img/pixel.png\">"
  elif [ "$kind" = "redirect" ] && [ "$n" = "0" ]; then
    html="<p>Hello e0</p><img src=\"http://127.0.0.1:${http}${worker_prefix}/img/moved.png\">"
  elif [ "$kind" = "hop" ] && [ "$n" = "0" ]; then
    html="<p>Hello e0</p><img src=\"https://${host}${worker_prefix}/img/hop.png\">"
  elif [ "$kind" = "challenge" ] && [ "$n" = "0" ]; then
    html="<p>Hello e0</p><img src=\"https://${host}${worker_prefix}/img/gated.png\">"
  fi
  mkdir -p "$run/blobs"
  # Write beside the live file and rename. A second download of the same
  # blob must not truncate the bytes another handler is already sending.
  tmp="$run/blobs/$blob.tmp.$$"
  {
    printf 'From: Ann <ann@example.com>\r\n'
    printf 'To: Andrew <andrew@test-a.local>\r\n'
    printf 'Subject: Hello %s\r\n' "$n"
    printf 'MIME-Version: 1.0\r\n'
    printf 'List-Id: list.example\r\n'
    printf 'Authentication-Results: example.com; dkim=pass\r\n'
    printf 'Content-Type: multipart/alternative; boundary="alt"\r\n'
    printf '\r\n'
    printf -- '--alt\r\n'
    printf 'Content-Type: text/plain; charset=utf-8\r\n'
    printf '\r\n'
    printf 'Hello e%s\r\n' "$n"
    printf -- '--alt\r\n'
    printf 'Content-Type: text/html; charset=utf-8\r\n'
    printf '\r\n'
    printf '%s\r\n' "$html"
    printf -- '--alt--\r\n'
  } > "$tmp"
  mv "$tmp" "$run/blobs/$blob"
}

serve_download() {
  local id=$1 blob f size kind
  blob=$id
  case "$id" in
    */*)
      blob=${id#*/}
      blob=${blob%%/*}
      ;;
  esac
  case "$blob" in
    ''|*[!A-Za-z0-9_-]*) f="" ;;
    *) f="$run/blobs/$blob" ;;
  esac
  kind=""
  if [ -f "$run/mail-kind" ]; then kind=$(tr -d '\n' < "$run/mail-kind"); fi
  # A Content-ID session writes b0. Every other generated blob is rebuilt from
  # the current session so a leftover file cannot hide a remote or default letter.
  if [ -n "$f" ]; then
    case "$blob" in
      b[0-9]*)
        if [ "$kind" != "cid" ]; then
          synth_fixture_blob "$blob" || true
        fi
        ;;
      *)
        if [ ! -f "$f" ]; then
          synth_fixture_blob "$blob" || true
        fi
        ;;
    esac
  fi
  if [ -z "$f" ] || [ ! -f "$f" ]; then
    send_json 404 '{"error": {"code": "notFound", "description": "unknown blob"}}'
    return
  fi
  size=$(wc -c < "$f" | tr -d ' ')
  status_line 200
  printf 'Content-Type: application/octet-stream\r\nContent-Length: %s\r\nConnection: close\r\n\r\n' "$size"
  cat "$f"
}

# Set by slurp_body. read_body copies this file; it does not read stdin again.
body_file=""
body_slurped=0

# Take the request body off the socket before any reply. See the note at the
# top: an unread body becomes a RST, and Windows curl then sees a partial file.
# mktemp, not $$: two handlers must never share a body file. If read_body
# misses the file it used to wait on stdin for bytes slurp_body already took.
slurp_body() {
  body_file=$(mktemp "$build/fixture-body.XXXXXX") || body_file="$build/fixture-body.$$.$RANDOM"
  body_slurped=1
  if [ "${content_length:-0}" -gt 0 ] 2>/dev/null; then
    head -c "$content_length" > "$body_file"
  else
    : > "$body_file"
  fi
}

read_body() {
  local out=$1
  if [ -n "${body_file:-}" ] && [ -f "$body_file" ]; then
    cat "$body_file" > "$out"
    return
  fi
  # After slurp_body the socket body is gone. Reading stdin again waits until
  # the client timeout, and sync stays in syncing with no error.
  if [ "${body_slurped:-0}" -eq 1 ]; then
    : > "$out"
    return
  fi
  if [ "${content_length:-0}" -gt 0 ] 2>/dev/null; then
    head -c "$content_length" > "$out"
  else
    : > "$out"
  fi
}

serve_upload() {
  local tmp id size
  tmp=$(mktemp "$run/upload.XXXXXX")
  read_body "$tmp"
  id=$(openssl dgst -sha256 -r "$tmp" | cut -c1-32)
  size=$(wc -c < "$tmp" | tr -d ' ')
  mv "$tmp" "$run/blobs/$id"
  send_json 200 "{\"blobId\": \"$id\", \"size\": $size, \"type\": \"application/octet-stream\"}"
}

# One directory lock shared by every forked handler. A dead holder is cleared.
lock_mailstate() {
  local d="$run/mailstate.lockd" i pid
  for i in $(seq 1 100); do
    if mkdir "$d" 2>/dev/null; then
      echo $$ > "$d/pid"
      return 0
    fi
    pid=$(cat "$d/pid" 2>/dev/null || true)
    if [ -n "${pid:-}" ] && ! kill -0 "$pid" 2>/dev/null; then
      rm -rf "$d"
      continue
    fi
    sleep 0.05
  done
  return 1
}

unlock_mailstate() {
  rm -rf "$run/mailstate.lockd"
}

seed_contact_photo() {
  local dest=$1 tmp
  tmp="$dest.tmp.$$"
  printf '%s' 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==' | openssl base64 -d -A > "$tmp"
  mv "$tmp" "$dest"
}

seed_mailstate() {
  jq -n -c '
    def box($id; $name; $parent; $role; $order; $total; $unread):
      {id:$id, name:$name, parentId:$parent, role:$role, sortOrder:$order,
       totalEmails:$total, unreadEmails:$unread, totalThreads:$total,
       unreadThreads:$unread, isSubscribed:true};
    def ident($id; $name; $email):
      {id:$id, name:$name, email:$email, replyTo:null, bcc:null,
       textSignature:"", htmlSignature:"", mayDelete:false};
    def book($id; $name; $def):
      {id:$id, name:$name, description:null, sortOrder:0, isDefault:$def,
       isSubscribed:true, shareWith:{},
       myRights:{mayRead:true, mayWrite:true, mayDelete:true, mayShare:true}};
    def card($id; $book; $full; $given; $surname; $email; $org; $phone; $extra):
      ({id:$id, "@type":"Card", version:"1.0", uid:("uid-" + $id),
        addressBookIds:{($book):true},
        name:{full:$full, components:[{kind:"given", value:$given},{kind:"surname", value:$surname}]},
        emails:{e1:{address:$email}},
        organizations:{o1:{name:$org}},
        phones:{p1:{number:$phone}}} + $extra);
    def acct($boxes; $idents; $books; $cards):
      {mbxState:"mbx-1", idnState:"idn-1", mbxSeq:1,
       emailState:"em-1", emailSeq:1, emails:{},
       emailRevs:[{state:"em-1", created:[], updated:[], destroyed:[]}],
       mailboxes:$boxes, identities:$idents,
       mbxRevs:[{state:"mbx-1", created:[], updated:[], destroyed:[]}],
       abState:"ab-1", abSeq:1, books:$books,
       abRevs:[{state:"ab-1", created:[], updated:[], destroyed:[]}],
       cardState:"card-1", cardSeq:1, cards:$cards,
       cardRevs:[{state:"card-1", created:[], updated:[], destroyed:[]}]};
    {
      trace: [],
      "test-a.local": {
        a1: acct(
          [box("in";"Inbox";null;"inbox";10;0;0),
           box("later";"Later";"in";null;20;3;1),
           box("sent";"Sent";null;"sent";30;0;0),
           box("drafts";"Drafts";null;"drafts";40;0;0)];
          [ident("idn-andrew";"Andrew";"andrew@test-a.local")];
          [book("ab1";"Andrew";true)];
          [card("c-ada";"ab1";"Ada Lovelace";"Ada";"Lovelace";"ada@example.com";"Analytical Engine";"+1 604 555 0100";
                {"photos":{"p1":{"blobId":"photo1","mediaType":"image/png"}},
                 "x-pavillion-unknown":"keep-me"}),
           card("c-alan";"ab1";"Alan Turing";"Alan";"Turing";"alan@example.com";"Bletchley Park";"+1 604 555 0101"; {})]),
        a2: acct(
          [box("in";"Inbox";null;"inbox";10;0;0),
           box("sent";"Sent";null;"sent";20;0;0)];
          [ident("idn-alice";"Alice";"alice@test-a.local")];
          [book("ab2";"Alice";true)];
          [card("c-alice";"ab2";"Alice Example";"Alice";"Example";"alice@test-a.local";"Fixture";"+1 604 555 0102"; {})])
      },
      "test-b.local": {
        b1: acct([box("in";"Inbox";null;"inbox";10;0;0)];
                 [ident("idn-bob";"Bob";"bob@test-b.local")];
                 [book("bb1";"Bob";true)]; []),
        b2: acct([box("in";"Inbox";null;"inbox";10;0;0)];
                 [ident("idn-carol";"Carol";"carol@test-b.local")];
                 [book("cb1";"Carol";true)]; []),
        b3: acct([box("in";"Inbox";null;"inbox";10;0;0)];
                 [ident("idn-dave";"Dave";"dave@test-b.local")];
                 [book("db1";"Dave";true)]; [])
      }
    }'
}

# load_recorded DIR OUT: one JSON array of every fixture object. An empty
# directory writes []. find, not a shell glob: this script sets noglob.
load_recorded() {
  local dir=$1 out=$2 f
  printf '%s\n' '[]' > "$out"
  [ -d "$dir" ] || return 0
  while IFS= read -r f; do
    [ -n "$f" ] || continue
    if jq -c -s '.[0] + [.[1]]' "$out" "$f" > "$out.next"; then
      mv "$out.next" "$out"
    else
      rm -f "$out.next"
    fi
  done <<EOF
$(find "$dir" -maxdepth 1 -type f -name '*.json' | sort)
EOF
}

serve_api() {
  local tmp out qerr domain d statef rec mbxcap emailn mailkind mailhost
  local api_prog state_line body_line rec_tmp
  tmp=$(mktemp "$run/api.XXXXXX")
  read_body "$tmp"
  qerr=$(qget error || true)
  domain=${host:-localhost}
  domain=${domain%%:*}
  d=test-a.local
  case " $DOMAINS " in *" $domain "*) d=$domain ;; esac
  statef="$run/mailstate.json"
  # A backfill page waits here, before the state lock, so another connection
  # can clear the hold. The first page (position 0) does not wait. No sleep
  # unless the hold file exists.
  # Keep the select on the call. Mapping to a boolean leaves a false
  # element, and `length > 0` would then wait on a position-0 page too.
  if [ -f "$run/email-hold" ] && jq -e '
      [.methodCalls[]? | select(.[0] == "Email/query" and ((.[1].position // 0) > 0))] | length > 0
    ' "$tmp" >/dev/null 2>&1; then
    _i=0
    while [ -f "$run/email-hold" ] && [ "$_i" -lt 150 ]; do
      sleep 0.1
      _i=$((_i + 1))
    done
  fi
  if ! lock_mailstate; then
    rm -f "$tmp"
    send_json 503 '{"error": {"code": "serverFail", "description": "state lock"}}'
    return
  fi
  if [ ! -f "$statef" ]; then
    seed_mailstate > "$statef" || { unlock_mailstate; rm -f "$tmp"; send_json 500 '{"error":{"code":"serverFail"}}'; return; }
  fi
  rec="$build/fixture-recorded.json"
  rec_tmp=""
  if [ ! -f "$rec" ]; then
    rec=$(mktemp "$run/rec.XXXXXX")
    rec_tmp=$rec
    load_recorded "$root/tests/support/fixtures" "$rec"
  fi
  # ids:null is capped at the Session's maxObjectsInGet. The session handler
  # writes that number. Explicit ids are not capped.
  mbxcap=500
  if [ -f "$run/mbx-cap" ]; then
    read -r mbxcap < "$run/mbx-cap" || mbxcap=500
    case "$mbxcap" in
      ''|*[!0-9]*) mbxcap=500 ;;
    esac
  fi
  emailn=0
  if [ -f "$run/email-count" ]; then
    read -r emailn < "$run/email-count" || emailn=0
    case "$emailn" in
      ''|*[!0-9]*) emailn=0 ;;
    esac
  fi
  deltaf="$run/email-delta.json"
  if [ ! -f "$deltaf" ]; then
    deltaf="$run/email-delta-none.json"
    if [ ! -f "$deltaf" ]; then
      printf '%s\n' '{}' > "$deltaf"
    fi
  fi
  mailkind=""
  mailhost="localhost"
  mailhttp=""
  if [ -f "$run/mail-kind" ]; then mailkind=$(cat "$run/mail-kind"); fi
  if [ -f "$run/mail-host" ]; then mailhost=$(cat "$run/mail-host"); fi
  if [ -f "$run/mail-http" ]; then mailhttp=$(cat "$run/mail-http"); fi
  api_prog="$self_dir/jmap-api-mail.jq"
  case "$(cat "$tmp")" in
    *AddressBook/*|*ContactCard/*) api_prog="$self_dir/jmap-api.jq" ;;
  esac
  out=$(jq -c -s --arg qerr "$qerr" --arg domain "$d" --argjson mbxcap "$mbxcap" --argjson emailn "$emailn" --arg mailkind "$mailkind" --arg mailhost "$mailhost" --arg mailhttp "$mailhttp" --slurpfile st "$statef" --slurpfile recorded "$rec" --slurpfile delta "$deltaf" -f "$api_prog" < "$tmp" 2>"$run/api.err") || out=""
  rm -f "$tmp" "$rec.next"
  if [ -n "$rec_tmp" ]; then rm -f "$rec_tmp"; fi
  state_line=${out%%$'\n'*}
  body_line=${out#*$'\n'}
  if [ "$state_line" = '{"fail":"DROP"}' ]; then
    unlock_mailstate
    exit 0
  fi
  if [ -z "$out" ] || [ "$state_line" = '{"fail":"400"}' ] || [ "$body_line" = "$out" ]; then
    unlock_mailstate
    send_json 400 '{"error": {"code": "invalidRequest", "description": "invalid JSON"}}'
    return
  fi
  printf '%s\n' "$state_line" > "$statef.tmp" && mv "$statef.tmp" "$statef"
  unlock_mailstate
  send_json 200 "$body_line"
}

# Shared by GET and POST: cut, slow, scripted HTTP errors. Returns 0 when the
# request was answered (or dropped) here.
preamble() {
  local p e
  p=$(qget proxy || true)
  if [ "$p" = "cut" ]; then
    : > "$run/proxy-cut"
    exit 0
  fi
  if [ "$p" = "restore" ]; then
    rm -f "$run/proxy-cut"
  elif [ "$path" != "/jmap/proxy" ] && is_cut; then
    exit 0
  fi
  [ "$(qget slow || true)" = "1" ] && sleep 2
  e=$(qget error || true)
  case "$e" in
    401) send_json 401 '{"error": {"code": "unauthorized", "description": "auth required"}}' 'WWW-Authenticate: Basic realm="test"'; return 0 ;;
    429) send_json 429 '{"error": {"code": "rateLimit", "description": "too many requests"}}' 'Retry-After: 1'; return 0 ;;
    503) send_json 503 '{"error": {"code": "serverFail", "description": "temporarily unavailable"}}' 'Retry-After: 1'; return 0 ;;
  esac
  return 1
}

do_get() {
  local domain d
  preamble && return
  case "$path" in
    /.well-known/jmap)
      status_line 302
      printf 'Location: https://%s%s/jmap/session\r\nContent-Length: 0\r\nConnection: close\r\n\r\n' "${host:-localhost}" "$worker_prefix"
      ;;
    /rel/well-known)
      status_line 307
      printf 'location: %s/jmap/session\r\nContent-Length: 0\r\nConnection: close\r\n\r\n' "${worker_prefix:-}"
      ;;
    /rel/insecure)
      status_line 302
      printf 'Location: http://%s%s/jmap/session\r\nContent-Length: 0\r\nConnection: close\r\n\r\n' "${host:-localhost}" "$worker_prefix"
      ;;
    /html)
      body='<!DOCTYPE html><html><body>Portal</body></html>'
      status_line 200
      printf 'Content-Type: text/html; charset=utf-8\r\nContent-Length: %s\r\nConnection: close\r\n\r\n%s' "${#body}" "$body"
      ;;
    /img/pixel.png)
      png="$run/pixel.png"
      if [ ! -f "$png" ]; then
        tmp="$png.tmp.$$"
        printf '%s' 'iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==' | openssl base64 -d -A > "$tmp"
        mv "$tmp" "$png"
      fi
      size=$(wc -c < "$png" | tr -d ' ')
      status_line 200
      printf 'Content-Type: image/png\r\nContent-Length: %s\r\nConnection: close\r\n\r\n' "$size"
      cat "$png"
      ;;
    /img/gated.png)
      body='<!DOCTYPE html><html><body>Just a moment...</body></html>'
      status_line 403
      printf 'Content-Type: text/html; charset=utf-8\r\ncf-mitigated: challenge\r\nContent-Length: %s\r\nConnection: close\r\n\r\n%s' "${#body}" "$body"
      ;;
    /img/moved.png)
      httpsport=""
      if [ -f "$run/https-port" ]; then httpsport=$(cat "$run/https-port"); fi
      status_line 301
      printf 'Location: https://127.0.0.1:%s%s/img/pixel.png\r\nContent-Length: 0\r\nConnection: close\r\n\r\n' "$httpsport" "$worker_prefix"
      ;;
    /img/hop.png)
      status_line 302
      printf 'Location: %s/img/pixel.png\r\nContent-Length: 0\r\nConnection: close\r\n\r\n' "${worker_prefix:-}"
      ;;
    /bytes/3m)
      bytes="$run/bytes-3m"
      size=""
      if [ -f "$bytes" ]; then
        size=$(wc -c < "$bytes" | tr -d ' \r')
      fi
      if [ "$size" != "3145728" ]; then
        rm -f "$bytes"
        dd if=/dev/zero of="$bytes" bs=1048576 count=3 2>/dev/null || true
        size=$(wc -c < "$bytes" 2>/dev/null | tr -d ' \r')
      fi
      if [ "$size" != "3145728" ]; then
        send_json 500 '{"error":{"code":"fixture","description":"bytes/3m is not 3145728 bytes"}}'
      else
        status_line 200
        printf 'Content-Type: application/octet-stream\r\nContent-Length: %s\r\nConnection: close\r\n\r\n' "$size"
        # Small blocks, then a pause. Windows drops the unread tail of a
        # large pipe when this handler exits.
        dd if="$bytes" bs=16384 2>/dev/null || true
        sleep 1
      fi
      ;;
    /xhost)
      status_line 302
      printf 'Location: https://localhost:%s%s/authcheck\r\nContent-Length: 0\r\nConnection: close\r\n\r\n' "${host##*:}" "$worker_prefix"
      ;;
    /authcheck)
      if [ -n "$auth_seen" ]; then
        send_json 400 '{"error": {"code": "authLeaked", "description": "Authorization crossed hosts"}}'
      else
        send_json 200 "$(cat "$run/session-test-a.local.json")"
      fi
      ;;
    /jmap/session)
      domain=${host:-localhost}
      domain=${domain%%:*}
      d=test-a.local
      case " $DOMAINS " in *" $domain "*) d=$domain ;; esac
      cap=500
      if qcap=$(qget maxObjectsInGet || true); then
        case "$qcap" in
          ''|*[!0-9]*) cap=500 ;;
          *) cap=$qcap ;;
        esac
      fi
      if [ "$cap" -lt 1 ] || [ "$cap" -gt 500 ]; then cap=500; fi
      printf '%s\n' "$cap" > "$run/mbx-cap"
      ecn=0
      if qn=$(qget emails || true); then
        case "$qn" in
          ''|*[!0-9]*) ecn=0 ;;
          *) ecn=$qn ;;
        esac
      fi
      if [ "$ecn" -gt 5000 ]; then ecn=5000; fi
      printf '%s\n' "$ecn" > "$run/email-count"
      printf '%s\n' "${host:-localhost}" > "$run/mail-host"
      rm -f "$run/mail-kind"
      if [ "$(qget cid || true)" = "1" ]; then
        printf 'cid\n' > "$run/mail-kind"
        mkdir -p "$run/blobs"
        cat > "$run/blobs/b0" <<'EOF'
From: Ann <ann@example.com>
To: Andrew <andrew@test-a.local>
Subject: Hello 0
MIME-Version: 1.0
Content-Type: multipart/related; boundary="rel"

--rel
Content-Type: multipart/alternative; boundary="alt"

--alt
Content-Type: text/plain; charset=utf-8

Sign off
--alt
Content-Type: text/html; charset=utf-8

<p>Sign off <img src="cid:logo@pavillion.test"></p>
--alt--
--rel
Content-Type: image/png; name="logo.png"
Content-Transfer-Encoding: base64
Content-Disposition: inline; filename="logo.png"
Content-ID: <logo@pavillion.test>

iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==
--rel--
EOF
      elif [ "$(qget remote || true)" = "1" ]; then
        printf 'remote\n' > "$run/mail-kind"
      elif [ "$(qget redirect || true)" = "1" ]; then
        printf 'redirect\n' > "$run/mail-kind"
      elif [ "$(qget hop || true)" = "1" ]; then
        printf 'hop\n' > "$run/mail-kind"
      elif [ "$(qget challenge || true)" = "1" ]; then
        printf 'challenge\n' > "$run/mail-kind"
      fi
      # The file names apiUrl after the fixture domain. That name does not
      # resolve. Serve the host the client actually connected to, port included.
      # maxObjectsInGet lives on the core capability. A query argument can
      # lower it so a test can force a second mailbox page.
      # MSYS2 rewrites a native jq argument that starts with / into a Windows
      # path. Pass the worker id, not /w/<id>, and let jq write the prefix.
      worker_id=""
      case "$worker_prefix" in
        /w/*) worker_id=${worker_prefix#/w/} ;;
      esac
      contacts=0
      if [ "$(qget contacts || true)" = "1" ]; then
        contacts=1
      fi
      send_json 200 "$(jq -c --arg host "${host:-localhost}" --arg wid "$worker_id" --argjson cap "$cap" --argjson contacts "$contacts" \
        '(if $wid == "" then "" else "/w/" + $wid end) as $prefix
         | .apiUrl = "https://\($host)\($prefix)/jmap/api"
         | .downloadUrl = "https://\($host)\($prefix)/jmap/download"
         | .uploadUrl = "https://\($host)\($prefix)/jmap/upload"
         | .eventSourceUrl = "https://\($host)\($prefix)/jmap/events?types={types}&closeafter={closeafter}&ping={ping}"
         | .capabilities["urn:ietf:params:jmap:core"] = {
             maxSizeUpload: 50000000, maxConcurrentUpload: 4,
             maxSizeRequest: 10000000, maxConcurrentRequests: 4,
             maxCallsInRequest: 16, maxObjectsInGet: $cap,
             maxObjectsInSet: 500, collationAlgorithms: []
           }
         | (if $contacts == 1 then
              .capabilities["urn:ietf:params:jmap:contacts"] = {}
              | .accounts |= with_entries(.value.accountCapabilities["urn:ietf:params:jmap:contacts"] = {})
            else
              del(.capabilities["urn:ietf:params:jmap:contacts"])
              | .accounts |= with_entries(del(.value.accountCapabilities["urn:ietf:params:jmap:contacts"]))
            end)' \
        "$run/session-$d.json")"
      ;;
    /jmap/events) serve_events ;;
    /jmap/download/*) serve_download "${path#/jmap/download/}" ;;
    *) not_found ;;
  esac
}

do_post() {
  preamble && return
  case "$path" in
    /jmap/proxy)
      if [ "$(qget cut || true)" = "1" ]; then
        : > "$run/proxy-cut"
      elif [ "$(qget restore || true)" = "1" ]; then
        rm -f "$run/proxy-cut"
      fi
      case "$(qget emailHold || true)" in
        1) : > "$run/email-hold" ;;
        0) rm -f "$run/email-hold" ;;
      esac
      case "$(qget emailDelta || true)" in
        1)
          if [ -n "${body_file:-}" ] && [ -f "$body_file" ] && jq -e 'type == "object"' "$body_file" >/dev/null 2>&1; then
            cp "$body_file" "$run/email-delta.json"
          fi
          ;;
        0) rm -f "$run/email-delta.json" ;;
      esac
      case "$(qget pushFail || true)" in
        1) : > "$run/push-fail" ;;
        0) rm -f "$run/push-fail" ;;
      esac
      if [ "$(qget pushDrop || true)" = "1" ]; then
        : > "$run/push-drop"
      fi
      if [ "$(qget pushState || true)" = "1" ]; then
        : > "$run/push-state"
      fi
      if [ "$(qget emailReset || true)" = "1" ] && [ -f "$run/mailstate.json" ] && lock_mailstate; then
        jq -c '
          def reset: .emailState = "em-1" | .emailSeq = 1 | .emails = {}
            | .emailRevs = [{state:"em-1", created:[], updated:[], destroyed:[]}];
          if type == "object" then
            .trace = []
            | (if .["test-a.local"].a1 then .["test-a.local"].a1 |= reset else . end)
            | (if .["test-a.local"].a2 then .["test-a.local"].a2 |= reset else . end)
          else . end
        ' "$run/mailstate.json" > "$run/mailstate.json.tmp" && mv "$run/mailstate.json.tmp" "$run/mailstate.json"
        unlock_mailstate
      fi
      send_json 200 '{"ok": true}'
      ;;
    /jmap/upload) serve_upload ;;
    /jmap/api) serve_api ;;
    *) not_found ;;
  esac
}

do_options() {
  status_line 204
  printf 'Access-Control-Allow-Origin: *\r\nAccess-Control-Allow-Methods: GET, POST, OPTIONS\r\nAccess-Control-Allow-Headers: Content-Type, Authorization\r\n\r\n'
}

# A worker path is /w/<id>/... . Seed that directory once, then serve from it.
worker_seeded() {
  [ -f "$run/mailstate.json" ] && [ -f "$run/session-test-a.local.json" ] && [ -f "$run/session-test-b.local.json" ]
}

seed_lock_stale() {
  local d="$run/seed.lockd" pid
  [ -d "$d" ] || return 1
  pid=$(cat "$d/pid" 2>/dev/null || true)
  if [ -n "${pid:-}" ] && ! kill -0 "$pid" 2>/dev/null; then
    return 0
  fi
  return 1
}

seed_worker_run() {
  local d base="$build/fixture-run" i
  if worker_seeded; then
    return 0
  fi
  mkdir -p "$run"
  # A 300 ms account.test abort can kill the first handler while it still holds
  # the lock. mailstate.lockd already clears a dead holder; this lock must too.
  for i in $(seq 1 400); do
    worker_seeded && return 0
    if mkdir "$run/seed.lockd" 2>/dev/null; then
      echo $$ > "$run/seed.lockd/pid"
      mkdir -p "$run/blobs"
      seed_contact_photo "$run/blobs/photo1"
      for d in $DOMAINS; do
        session_json "$d" > "$run/session-$d.json" || { rm -rf "$run/seed.lockd"; return 1; }
      done
      if [ -f "$base/https-port" ]; then
        cp "$base/https-port" "$run/https-port"
      fi
      if [ -f "$base/mail-http" ]; then
        cp "$base/mail-http" "$run/mail-http"
      fi
      # mailstate.json is last so a waiter that sees it also sees the Session files.
      seed_mailstate > "$run/mailstate.json" || { rm -rf "$run/seed.lockd"; return 1; }
      rm -rf "$run/seed.lockd"
      return 0
    fi
    if seed_lock_stale; then
      rm -rf "$run/seed.lockd"
      continue
    fi
    sleep 0.05
  done
  worker_seeded && return 0
  return 1
}

bind_worker_run() {
  local rest id
  worker_prefix=""
  run="$build/fixture-run"
  case "$path" in
    /w/*)
      rest=${path#/w/}
      id=${rest%%/*}
      case "$id" in
        ''|*[!A-Za-z0-9_-]*)
          not_found
          exit 0
          ;;
      esac
      worker_prefix="/w/$id"
      run="$build/fixture-run/$id"
      if [ "$rest" = "$id" ]; then
        path=/
      else
        path=/${rest#*/}
      fi
      seed_worker_run || { send_json 500 '{"error":{"code":"fixture","description":"worker run failed"}}'; exit 0; }
      ;;
  esac
}

handle() {
  local line method target version h name value expect=""
  host="" content_length=0 path="" query=""
  auth_seen=""
  IFS= read -r -t 30 line || exit 0
  line=${line%$'\r'}
  # shellcheck disable=SC2086
  set -- $line
  if [ $# -lt 2 ] || [ $# -gt 3 ]; then
    send_error 400 "Bad request syntax ('$line')" "Bad request syntax or unsupported method"
    exit 0
  fi
  method=$1 target=$2 version=${3:-HTTP/0.9}

  while IFS= read -r -t 30 h; do
    h=${h%$'\r'}
    [ -z "$h" ] && break
    name=${h%%:*}
    value=${h#*:}
    value=${value#"${value%%[! 	]*}"}
    case "$name" in
      [Hh][Oo][Ss][Tt]) [ -n "$host" ] || host=$value ;;
      [Cc][Oo][Nn][Tt][Ee][Nn][Tt]-[Ll][Ee][Nn][Gg][Tt][Hh]) content_length=$value ;;
      [Ee][Xx][Pp][Ee][Cc][Tt]) expect=$value ;;
      [Aa][Uu][Tt][Hh][Oo][Rr][Ii][Zz][Aa][Tt][Ii][Oo][Nn]) auth_seen=1 ;;
    esac
  done

  case "$expect" in
    [1][0][0]-[Cc][Oo][Nn][Tt][Ii][Nn][Uu][Ee])
      [ "$version" = "HTTP/1.1" ] && printf 'HTTP/1.1 100 Continue\r\n\r\n'
      ;;
  esac

  # After 100 Continue, so a client that waits for it still sends the body.
  # The body file lives beside the fixture state, not in a worker directory:
  # the worker prefix is not known until the path is bound, and an unread
  # body becomes a RST. mktemp, not $$, so two handlers cannot share a file.
  # Log before the body read: a hung slurp never reaches bind_worker_run.
  printf 'pre %s %s cl=%s\n' "$method" "$target" "${content_length:-0}" >> "$build/fixture-access.log"
  slurp_body
  trap 'rm -f "$body_file"' EXIT
  body_bytes=0
  if [ -n "${body_file:-}" ] && [ -f "$body_file" ]; then
    body_bytes=$(wc -c < "$body_file" | tr -d ' \r')
  fi
  printf 'slurped %s %s bytes=%s\n' "$method" "$target" "${body_bytes:-0}" >> "$build/fixture-access.log"

  path=${target%%\?*}
  path=${path%%#*}
  case "$target" in
    *\?*) query=${target#*\?}; query=${query%%#*} ;;
  esac
  bind_worker_run
  printf '%s %s cl=%s bytes=%s\n' "$method" "$path" "${content_length:-0}" "${body_bytes:-0}" >> "$run/access.log"

  case "$method" in
    GET) do_get ;;
    POST) do_post ;;
    OPTIONS) do_options ;;
    *) send_error 501 "Unsupported method ('$method')" "Server does not support this operation" ;;
  esac
  exit 0
}

case "${1:-}" in
  --handle) handle ;;
  "") serve ;;
  *) echo "usage: jmapfix.sh" >&2; exit 2 ;;
esac
