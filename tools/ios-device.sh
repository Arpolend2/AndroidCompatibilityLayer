# Sourced inside WSL: reaching the jailbroken device on USB.
#
# The device's sshd (OpenSSH from Cydia, port 22) is reached through Apple
# Mobile Device Service on Windows: ssh's ProxyCommand is tools/ios-usbmux.py,
# run by Windows' Python through WSL's interop (WSL under NAT cannot reach
# Windows' loopback, where usbmuxd listens). iOS 6's OpenSSH knows only
# ssh-rsa host keys, the old Diffie-Hellman group and CBC ciphers.
#
#   dev_ssh 'command'           run a command there as root
#   dev_put LOCAL... REMOTE     copy files there (scp)
#   dev_get REMOTE LOCAL        copy a file back
#
# MEGLER_DEVICE_HOST, when set (an address on Wi-Fi), is used instead of USB.

_DEV_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
_DEV_PY="${MEGLER_WIN_PYTHON:-/mnt/c/Python314/python.exe}"
_DEV_MUX="$(wslpath -m "$_DEV_ROOT/tools/ios-usbmux.py")"   # C:/... with forward slashes: ssh runs ProxyCommand through a shell, which eats backslashes
_DEV_OPTS=(-o HostKeyAlgorithms=+ssh-rsa -o PubkeyAcceptedAlgorithms=+ssh-rsa
           -o KexAlgorithms=+diffie-hellman-group1-sha1,diffie-hellman-group14-sha1 -o Ciphers=+aes128-cbc,aes256-cbc
           -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null -o LogLevel=ERROR -o ConnectTimeout=15
           -o ServerAliveInterval=15 -o User=root)
if [ -n "${MEGLER_DEVICE_HOST:-}" ]; then
  _DEV_HOST="$MEGLER_DEVICE_HOST"
else
  _DEV_HOST=device
  _DEV_OPTS+=(-o "ProxyCommand=$_DEV_PY -u $_DEV_MUX stdio 22")
fi

dev_ssh() { ssh "${_DEV_OPTS[@]}" "$_DEV_HOST" "$@"; }
dev_put() {
  local n=$# remote="${!#}"
  scp -O -q "${_DEV_OPTS[@]}" "${@:1:$((n - 1))}" "$_DEV_HOST:$remote"
}
dev_get() { scp -O -q "${_DEV_OPTS[@]}" "$_DEV_HOST:$1" "$2"; }
