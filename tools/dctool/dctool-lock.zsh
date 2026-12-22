# The console lock and its queue, shared by environ.sh, kos-tool-queued and
# dctool-run. Source it from zsh; it needs zsh's zsh/system module.
#
# One Dreamcast, one lock: /tmp/dctool-<host>.lock. Whoever holds it owns the
# console. Clients wait for it in line: each takes a numbered ticket in
# /tmp/dctool-<host>.queue/ and only the client with the lowest live ticket
# tries the lock, so the console goes to whoever asked first.
#
# Every lock here is a POSIX (fcntl) lock, which the kernel releases when its
# process ends, however it ends. A ticket is locked by its owner the same way,
# so a ticket whose owner died is unlocked and the next client removes it; the
# files left in /tmp are never the lock itself and need no cleaning up. A
# process loses a POSIX lock when it closes any descriptor of that file, so
# nothing below opens a locked file a second time; who holds the console goes
# in a separate .who file.

zmodload zsh/system || return 70

# Prints the .who file, if there is one.
_dctool_who() {
  [[ -r $1 ]] && print -r -- "$(<$1)"
}

# _dctool_take HOST WAIT LABEL [KEEP_ACROSS_EXEC]
#
# Waits in line for HOST's console lock and takes it. LABEL says who is
# waiting and goes in the .who file once the lock is held. KEEP_ACROSS_EXEC=1
# keeps the lock's descriptor open when the shell execs another program, so
# that program holds the lock.
#
# Returns 0 with the lock's descriptor in REPLY; 75 if the console is still in
# use after WAIT seconds (0 means try once); 73 if the queue files cannot be
# made.
_dctool_take() {
  # Plain zsh behaviour whatever the caller set (the <-> glob, null globs).
  emulate -L zsh
  local host=$1 wait=$2 label=$3 keep=${4:-0}
  local lock=/tmp/dctool-$host.lock who=/tmp/dctool-$host.who
  local q=/tmp/dctool-$host.queue
  local cfd tfd pfd fd n ticket t front said=
  local -i deadline=$(( SECONDS + wait ))
  local -a exec_flag
  (( keep )) && exec_flag=(-e)

  { : >> $lock && mkdir -p $q && : >> $q/.counter } 2>/dev/null || {
    print -u2 "dctool: cannot create $lock or $q"
    return 73
  }

  # Draw the next number and make the ticket while holding the counter lock.
  # A ticket is visible before its owner has locked it, so anyone removing a
  # ticket for a dead owner takes the counter lock first (_dctool_front):
  # then it never sees a ticket in that gap. next and the tickets are other
  # files than .counter, so writing them does not drop the counter lock.
  zsystem flock -t 10 -f cfd $q/.counter 2>/dev/null || {
    print -u2 "dctool: cannot lock $q/.counter"
    return 73
  }
  n=0
  [[ -s $q/next ]] && n=$(<$q/next)
  (( n++ ))
  print -r -- $n > $q/next
  ticket=$q/${(l:12::0:)n}
  # Write the label before locking the ticket: writing it later would open
  # the file again and drop this process's lock on it.
  print -r -- "$label" > $ticket
  # For the queue test only: widen the gap between making and locking.
  (( ${DCTOOL_TEST_TICKET_GAP:-0} )) && sleep $DCTOOL_TEST_TICKET_GAP
  if ! zsystem flock -t 10 -f tfd $ticket 2>/dev/null; then
    rm -f $ticket
    zsystem flock -u $cfd
    print -u2 "dctool: cannot lock $ticket"
    return 73
  fi
  zsystem flock -u $cfd

  while :; do
    _dctool_front $q $ticket
    front=$REPLY
    if [[ $front == $ticket ]] &&
       zsystem flock -t 0 $exec_flag -f fd $lock 2>/dev/null; then
      break
    fi
    if (( SECONDS >= deadline )); then
      print -u2 "dctool: $host is still in use by: $(_dctool_who $who)"
      rm -f $ticket
      zsystem flock -u $tfd
      return 75
    fi
    if [[ -z $said ]]; then
      print -u2 "dctool: $host is in use by: $(_dctool_who $who)"
      print -u2 "dctool: waiting in line (ticket $n) up to $wait s"
      said=1
    fi
    sleep 1
  done

  rm -f $ticket
  zsystem flock -u $tfd
  # Who holds it, for the next client's message and dctool_queue.
  print -r -- "$label" > $who
  REPLY=$fd
}

# _dctool_front QUEUE_DIR OWN_TICKET
#
# Sets REPLY to the front of the line: the lowest ticket whose owner is still
# alive. Tickets of owners that have gone are removed on the way. Holds the
# counter lock meanwhile, so a ticket that is made but not yet locked is
# never taken for a dead owner's. It stops at OWN_TICKET without probing it:
# POSIX locks never conflict within one process, so the probe would succeed,
# and closing it would drop this process's own lock on the ticket.
_dctool_front() {
  emulate -L zsh
  local q=$1 own=$2 cfd pfd t
  REPLY=
  zsystem flock -t 10 -f cfd $q/.counter 2>/dev/null || return 0
  for t in $q/<->(N); do
    if [[ $t == $own ]]; then
      REPLY=$t
      break
    fi
    if zsystem flock -t 0 -f pfd $t 2>/dev/null; then
      # Nobody holds it: its owner is gone.
      rm -f $t
      zsystem flock -u $pfd
      continue
    fi
    REPLY=$t
    break
  done
  zsystem flock -u $cfd
}

# Holds the console lock in this shell until dctool_unlock or the shell ends,
# so several kos-tool runs in a row keep the console (kos-tool-queued takes the
# lock for one run). Waits in line up to $DCTOOL_LOCK_WAIT seconds (default
# 900); returns 75 if the console stays in use. $DCTOOL_LOCK_LABEL, if set,
# says what the lock is for in the queue listing.
dctool_lock() {
  [[ -n ${DCTOOL_LOCK_HELD:-} ]] && return 0
  _dctool_take ${DCTOOL_HOST:-default} ${DCTOOL_LOCK_WAIT:-900} \
    "pid $$ in ${PWD/#$HOME/~} since $(date '+%H:%M:%S'): ${DCTOOL_LOCK_LABEL:-dctool_lock}" ||
    return $?
  typeset -g DCTOOL_LOCK_FD=$REPLY
  export DCTOOL_LOCK_HELD=$$
}

dctool_unlock() {
  [[ -n ${DCTOOL_LOCK_FD:-} ]] && zsystem flock -u $DCTOOL_LOCK_FD
  unset DCTOOL_LOCK_FD DCTOOL_LOCK_HELD
}
