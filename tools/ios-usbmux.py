"""Talk to Apple Mobile Device Service (usbmuxd) on Windows.

    python ios-usbmux.py list            devices on USB
    python ios-usbmux.py stdio PORT      pipe stdin/stdout to PORT on the device
                                     (an ssh ProxyCommand)

Windows' usbmuxd listens on 127.0.0.1:27015. WSL cannot reach the Windows
loopback under NAT, so ssh in WSL runs this script through interop as its
ProxyCommand: ssh's bytes go through Windows to the device's port 22.
"""
import plistlib
import socket
import struct
import sys
import threading

MUX = ("127.0.0.1", 27015)


def _send(sock, tag, payload):
    body = plistlib.dumps(payload)
    # length, version 1 (plist), type 8 (plist message), tag
    sock.sendall(struct.pack("<IIII", 16 + len(body), 1, 8, tag) + body)


def _recv_exact(sock, n):
    data = b""
    while len(data) < n:
        chunk = sock.recv(n - len(data))
        if not chunk:
            raise EOFError("usbmuxd closed the connection")
        data += chunk
    return data


def _recv(sock):
    length, _version, _type, _tag = struct.unpack("<IIII", _recv_exact(sock, 16))
    return plistlib.loads(_recv_exact(sock, length - 16))


def _request(sock, tag, message):
    payload = {
        "MessageType": message.pop("MessageType"),
        "ClientVersionString": "megler-ios",
        "ProgName": "megler-ios",
        "kLibUSBMuxVersion": 3,
    }
    payload.update(message)
    _send(sock, tag, payload)
    return _recv(sock)


def devices():
    sock = socket.create_connection(MUX)
    try:
        reply = _request(sock, 1, {"MessageType": "ListDevices"})
    finally:
        sock.close()
    out = []
    for entry in reply.get("DeviceList", []):
        props = entry.get("Properties", {})
        if props.get("ConnectionType", "USB") == "USB":
            out.append(props)
    return out


def connect(port, serial=None):
    found = devices()
    if serial:
        found = [d for d in found if d.get("SerialNumber") == serial]
    if not found:
        raise SystemExit("no device on USB")
    sock = socket.create_connection(MUX)
    reply = _request(sock, 2, {
        "MessageType": "Connect",
        "DeviceID": found[0]["DeviceID"],
        # usbmuxd wants the port in network byte order inside a host integer
        "PortNumber": socket.htons(port),
    })
    if reply.get("Number", 1) != 0:
        sock.close()
        raise SystemExit("usbmuxd refused the connection: %r" % (reply,))
    return sock


def stdio(port):
    import msvcrt
    import os
    msvcrt.setmode(sys.stdin.fileno(), os.O_BINARY)
    msvcrt.setmode(sys.stdout.fileno(), os.O_BINARY)
    sock = connect(port)

    def up():
        try:
            while True:
                data = os.read(sys.stdin.fileno(), 65536)
                if not data:
                    break
                sock.sendall(data)
        finally:
            try:
                sock.shutdown(socket.SHUT_WR)
            except OSError:
                pass

    threading.Thread(target=up, daemon=True).start()
    out = sys.stdout.fileno()
    while True:
        data = sock.recv(65536)
        if not data:
            break
        os.write(out, data)


if __name__ == "__main__":
    if len(sys.argv) >= 2 and sys.argv[1] == "list":
        for d in devices():
            print(d.get("DeviceID"), d.get("SerialNumber"), d.get("ProductID"))
    elif len(sys.argv) >= 3 and sys.argv[1] == "stdio":
        stdio(int(sys.argv[2]))
    else:
        print(__doc__)
        sys.exit(2)
