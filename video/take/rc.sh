# Sourced by every shell in the Budgetd take (see lib.sh, TAKE_RC). Short names for what the take starts off
# camera. Each one only shortens a real command (doc 15, section 0).
BUDGETD_SSH_PORT=${BUDGETD_SSH_PORT:-2302}
_guest_ssh=(-o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=10
            -o BatchMode=yes -i "${BUDGETD_GUEST_KEY:-$HOME/.ssh/id_ed25519}" -p "$BUDGETD_SSH_PORT")
# guest: one command on the QNX 8.0 guest.
guest() { ssh -n "${_guest_ssh[@]}" root@127.0.0.1 "$@"; }
# guest_shell: an interactive guest shell (sh -i over ssh -t) in the take's folder /tmp/take, with the
# programs on PATH and the prompt "qnx# ". Every pane of the take is one of these. The prompt comes 0.3 s after a
# command returns (the shell runs the substitution in PS1), so the start line a program sent to the background
# prints lands above the next prompt instead of after it.
guest_shell() {
  ssh -tt "${_guest_ssh[@]}" root@127.0.0.1 \
    "cd /tmp/take && PATH=/tmp/budgetd/bin:\$PATH PS1='\$(sleep 0.3)qnx# ' TERM=xterm exec sh -i"
}
