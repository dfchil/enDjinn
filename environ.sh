#!/usr/bin/env zsh

source /opt/toolchains/dc/kos/environ.sh

PATH=$PATH:/opt/toolchains/dc/bin
# tools/dctool/kos-tool-queued runs kos-tool in the queue for a console. Plain
# kos-tool is the real tool and takes no lock.
_dctool_dir=${${(%):-%x}:A:h}/tools/dctool
[[ ":$PATH:" == *":$_dctool_dir:"* ]] || PATH=$_dctool_dir:$PATH
unset _dctool_dir

mkdccdi () {
   mkdir -p cdrom
   mkdcdisc -n $1 -e $1.elf -d cdrom/ -N -o $1.cdi -v 3 -m
}

kosstyle () {
	astyle --style=attach -s4 -c -S -w -y -f -U -p -m0 -xn -xc -xl -xk -C -N -Y \
    -k3 -xL -xM -xQ -xP0 $1
}

export DCTOOL_HOST=10.0.0.248
export PFX_HOST=10.0.0.244

# This machine's settings and the PixelFX login live in environ.local.sh next
# to this file (not in git; see environ.local.sh.example). It may override the
# defaults above.
_enj_local=${${(%):-%x}:A:h}/environ.local.sh
[[ -r $_enj_local ]] && source $_enj_local
unset _enj_local

# Description:
# The ensure_dctool_ready function safely manages Dreamcast system readiness for
# development and testing, especially with PixelFX Retro Gem HDMI mods or similar
# setups. It performs the following steps:
#
# 1. Prompts for and exports required environment variables ($DCTOOL_HOST,
#    $PFX_USER, $PFX_PASSWD, $PFX_HOST) if not already set.
# 2. Uses kos-tool's STAT query, which proves the dc-load-ip loader is idle.
# 3. If $DCTOOL_HOST is not loader-ready, calls reset_dctool_wait to POST to the
#    PixelFX system-restart endpoint and wait for STAT.
# 4. Waits up to 30 seconds for $DCTOOL_HOST to return STAT after restart,
#    ensuring the loader is ready for an ELF upload.
#    Dreamcast is ready for further operations.
# 5. Returns success if the Dreamcast is online, or failure if it does not
#    respond within the timeout.
dctool_loader_ready() {
  local timeout_cmd
  for timeout_cmd in gtimeout timeout; do
    if command -v "$timeout_cmd" >/dev/null; then
      "$timeout_cmd" 2 kos-tool --ready -t "$1" >/dev/null 2>&1
      return
    fi
  done
  kos-tool --ready -t "$1" >/dev/null 2>&1
}

# dctool_lock and dctool_unlock: the console lock and its queue, shared with
# kos-tool-queued and dctool-run.
source ${${(%):-%x}:A:h}/tools/dctool/dctool-lock.zsh

# Lists running kos-tool clients ("pid args"), leaving out --ready probes.
dctool_clients() {
  ps -Ao pid=,args= | awk '$2 ~ /(^|\/)kos-tool$/ && !/ --ready/ { sub(/^ +/, ""); print }'
}

# Shows who holds the console lock, the kos-tool client running on it, and the
# line of clients waiting for it, first in line first.
dctool_queue() {
  emulate -L zsh
  local host=${1:-${DCTOOL_HOST:-default}}
  local lock=/tmp/dctool-$host.lock who=/tmp/dctool-$host.who q=/tmp/dctool-$host.queue
  local holder= line pid cwd t fd state
  [[ -r $who ]] && holder=${${(z)$(<$who)}[2]}
  print -r -- "console $host"
  if [[ -n $holder ]] && kill -0 $holder 2>/dev/null; then
    print -r -- "  holder:  $(<$who)"
  else
    print -r -- "  holder:  none${holder:+ (last: $(<$who))}"
  fi
  # Clients for this host: "-t host", or no -t at all (kos-tool then uses DCTOOL_HOST).
  local -a clients=(${(f)"$(dctool_clients | awk -v h="$host" -v d="${DCTOOL_HOST:-}" \
    'index($0, " -t " h) || (!index($0, " -t ") && h == d)')"})
  if (( $#clients )); then
    for line in $clients; print -r -- "  running: $line"
  else
    print -r -- "  running: none"
  fi
  local -a tickets=($q/<->(N))
  if (( ! $#tickets )); then
    print -r -- "  waiting: none"
  else
    print -r -- "  waiting, first in line first:"
    # Under the counter lock, so that a ticket being made is not shown gone.
    local cfd=
    zsystem flock -t 10 -f cfd $q/.counter 2>/dev/null
    for t in $tickets; do
      # A ticket nobody holds locked belongs to a client that has gone; the
      # next client in line removes it.
      state=
      if zsystem flock -t 0 -f fd $t 2>/dev/null; then
        zsystem flock -u $fd
        state=" (gone)"
      fi
      [[ -e $t ]] && print -r -- "    ${t:t}: $(<$t)$state"
    done
    [[ -n $cfd ]] && zsystem flock -u $cfd
  fi
  # Anyone else with the lock file open: a client from before the queue had
  # tickets, or one about to take the lock.
  local -a pids=(${(f)"$(lsof -t $lock 2>/dev/null)"})
  pids=(${pids:#$holder})
  (( $#pids )) || return 0
  print -r -- "  also has the lock file open (age of the process, its directory, its command):"
  for pid in $pids; do
    cwd=$(lsof -a -p $pid -d cwd -Fn 2>/dev/null | sed -n 's/^n//p')
    line=$(ps -o etime=,args= -p $pid 2>/dev/null) || continue
    line=${line## #}
    local age=${line%% *} cmd=${line#* }
    cmd=${cmd#*eval \'}   # an agent's shell: the command it was given, not its setup
    print -r -- "    $pid $age ${cwd/#$HOME/~}: ${cmd[1,140]}"
  done
}

function reset_dctool_wait(){
  if [[ -z "$DCTOOL_HOST" ]]; then
    echo -n "Enter DCTOOL_HOST IP OR HOSTNAME: "
    read DCTOOL_HOST
    export DCTOOL_HOST
  fi
  if [[ -z "$PFX_USER" ]]; then
    echo -n "Enter pixel fx username: "
    read PFX_USER
    export PFX_USER
  fi
  if [[ -z "$PFX_PASSWD" ]]; then
    echo -n "Enter pixel fx password: "
    read -s PFX_PASSWD
    echo
    export PFX_PASSWD
  fi
  if [[ -z "$PFX_HOST" ]]; then
    echo -n "Enter host (IP OR HOSTNAME, e.g. 10.0.0.244): "
    read PFX_HOST
    export PFX_HOST
  fi
  if ! curl --fail --silent --show-error --digest -u "$PFX_USER:$PFX_PASSWD" \
      -X POST "http://$PFX_HOST/system-restart" >/dev/null; then
    echo "PixelFX system restart request failed."
    return 1
  fi
  echo "Waiting for DCTOOL_HOST ($DCTOOL_HOST) to return dc-load-ip STAT after system restart..."
  local timeout=30 started deadline elapsed
  started=$SECONDS
  deadline=$((SECONDS + timeout))
  while dctool_loader_ready "$DCTOOL_HOST" >/dev/null; do
    elapsed=$((SECONDS - started))
    echo "Waiting for DCTOOL_HOST ($DCTOOL_HOST) to leave the old dc-load-ip session... ($elapsed seconds elapsed)"
    if (( SECONDS >= deadline )); then
      echo "Timeout: DCTOOL_HOST did not leave its old dc-load-ip session after restart."
      return 1
    fi
    sleep 1
  done
  started=$SECONDS
  deadline=$((SECONDS + timeout))
  while ! dctool_loader_ready "$DCTOOL_HOST" >/dev/null; do
    elapsed=$((SECONDS - started))
    echo "Waiting for DCTOOL_HOST ($DCTOOL_HOST) to return dc-load-ip STAT for $timeout seconds... ($elapsed seconds elapsed)"
    if (( SECONDS >= deadline )); then
      echo "Timeout: DCTOOL_HOST did not return dc-load-ip STAT within $timeout seconds after restart."
      return 1
    fi
    sleep 1
  done
  echo "DCTOOL_HOST ($DCTOOL_HOST) is dc-load-ip ready after restart."
  return 0
}

function ensure_dctool_ready(){
  if [[ -z "$DCTOOL_HOST" ]]; then
    echo -n "Enter DCTOOL_HOST IP OR HOSTNAME: "
    read DCTOOL_HOST
    export DCTOOL_HOST
  fi
  # Hold the console lock while checking and maybe restarting, unless the
  # caller already holds it; a queued session's run is never restarted.
  if [[ -z "$DCTOOL_LOCK_HELD" ]]; then
    dctool_lock || return $?
    _ensure_dctool_ready_locked
    local rc=$?
    dctool_unlock
    return $rc
  fi
  _ensure_dctool_ready_locked
}

function _ensure_dctool_ready_locked(){
  if ! command -v kos-tool >/dev/null; then
    echo "kos-tool with --ready is required."
    return 127
  fi
  # Only one local client may own dc-load-ip's TCP session. A client started
  # without the lock (plain kos-tool, an old shell) is never killed:
  # wait up to $DCTOOL_WAIT seconds (default 0) for it to finish, and report the
  # console busy if it does not. DCTOOL_FORCE=1 takes the console anyway.
  local clients wait_deadline=$((SECONDS + ${DCTOOL_WAIT:-0}))
  while clients=$(dctool_clients) && [[ -n "$clients" ]]; do
    if [[ "${DCTOOL_FORCE:-0}" == 1 ]]; then
      echo "DCTOOL_FORCE=1: stopping kos-tool clients:"
      echo "$clients"
      kill ${(f)"$(echo "$clients" | awk '{print $1}')"} 2>/dev/null || true
      sleep 1
      break
    fi
    if (( SECONDS >= wait_deadline )); then
      echo "DCTOOL_HOST ($DCTOOL_HOST) is busy; another kos-tool client is running:"
      echo "$clients"
      echo "Set DCTOOL_WAIT=<seconds> to wait for it, or DCTOOL_FORCE=1 to stop it."
      return 75
    fi
    sleep 2
  done
  echo "Checking dc-load-ip readiness on DCTOOL_HOST ($DCTOOL_HOST)..."
  # After a program exits, dc-load-ip can take more than 6 s to answer again;
  # restarting the console then (through PixelFX) is needless and also drops
  # the HDMI capture's audio. Wait up to $DCTOOL_READY_WAIT seconds first.
  local timeout=${DCTOOL_READY_WAIT:-20} started=$SECONDS deadline=$((SECONDS + timeout)) elapsed
  while ! dctool_loader_ready "$DCTOOL_HOST" >/dev/null; do
    elapsed=$((SECONDS - started))
    echo "Waiting for DCTOOL_HOST ($DCTOOL_HOST) to return dc-load-ip STAT for $timeout seconds... ($elapsed seconds elapsed)"
    if (( SECONDS >= deadline )); then
      echo "DCTOOL_HOST ($DCTOOL_HOST) did not return dc-load-ip STAT within $timeout seconds. Restarting."
      break
    fi
    sleep 1
  done
  if dctool_loader_ready "$DCTOOL_HOST" >/dev/null; then
    echo "DCTOOL_HOST ($DCTOOL_HOST) is verified idle in dc-load-ip. Skipping system restart."
    return 0
  fi
  reset_dctool_wait
}
