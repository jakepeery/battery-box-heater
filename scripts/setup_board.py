"""Sets up a controller over USB: its own WiFi password, your WiFi, and a settings backup.

Run it with PlatformIO's Python, which already has pyserial. See docs/BRINGUP.md.
  python scripts/setup_board.py --port COM4 --backup backup/settings.json --network "MyWiFi"
  python scripts/setup_board.py --save backup/settings.json --from 192.168.1.50
"""
import argparse
import getpass
import json
import pathlib
import time
import urllib.request
import zlib


def ask(what):
    while True:
        first = getpass.getpass(f"{what} (blank to skip): ")
        if not first or first == getpass.getpass("Again: "):
            return first
        print("Those didn't match.")


def lines(port, seconds):
    end, text = time.time() + seconds, b""
    while time.time() < end:
        text += port.read(512)
        *whole, text = text.split(b"\n")
        for line in whole:
            yield line.decode("utf-8", "replace").strip()


def main():
    p = argparse.ArgumentParser(description="Set up a battery heater controller over USB.")
    p.add_argument("--port", help="the board's serial port, for example COM4")
    p.add_argument("--backup", type=pathlib.Path, help="settings backup to restore")
    p.add_argument("--network", help="WiFi network to join")
    p.add_argument("--save", type=pathlib.Path, help="download a backup to this file first")
    p.add_argument("--from", dest="source", help="address of the controller to download from")
    a = p.parse_args()
    if bool(a.save) != bool(a.source):
        p.error("--save and --from go together")
    if not a.save and not a.port:
        p.error("nothing to do: give --port")

    if a.save:
        # The backup needs the running controller's device password (HTTP Digest, user admin).
        url = f"http://{a.source}/api/backup"
        logins = urllib.request.HTTPPasswordMgrWithDefaultRealm()
        logins.add_password(None, url, "admin", getpass.getpass(f"Device password of {a.source}: "))
        opener = urllib.request.build_opener(urllib.request.HTTPDigestAuthHandler(logins))
        with opener.open(url, timeout=30) as r:
            data = json.load(r)
        a.save.write_text(json.dumps(data, indent=2) + "\n", encoding="utf-8")
        print(f"Saved {a.save}")
    if not a.port:
        return

    setup = {}
    if a.backup:
        setup["backup"] = json.loads(a.backup.read_text(encoding="utf-8"))
    own = ask("New device password (the controller's own network and web page changes), 8 to 63 characters")
    if own:
        setup["ownPassword"] = own
    if a.network:
        setup["network"] = a.network
        setup["password"] = getpass.getpass(f'Password for "{a.network}" (blank if it has none): ')
    if not setup:
        raise SystemExit("Nothing to send.")

    import serial

    data = json.dumps(setup, separators=(",", ":")).encode()  # plain ASCII
    port = serial.Serial()
    port.port, port.baudrate, port.timeout = a.port, 115200, 0.1
    port.dtr = port.rts = False  # opening the port mustn't restart the board
    port.open()
    with port:
        port.write(b"\n")
        time.sleep(0.3)
        port.reset_input_buffer()
        line = b"load %08x %s\n" % (zlib.crc32(data), data)
        for i in range(0, len(line), 128):
            port.write(line[i:i + 128])
            time.sleep(0.05)
        ok = False
        for text in lines(port, 20):
            if text.startswith("[Load]"):
                print(text)
            if text.startswith("[Load] failed"):
                raise SystemExit(1)
            if text == "[Load] done":
                ok = True
                break
        if not ok:
            raise SystemExit("The board didn't answer. Is it running version 0.2.6 or later?")
        if a.network:
            print("Joining the WiFi...")
            for text in lines(port, 60):
                if text.startswith("[WiFi]"):
                    print(text)
                if text == "[WiFi] connected":
                    print("Open http://batteryHeater.local")
                    return
            raise SystemExit("It hasn't joined yet. Check the WiFi password, then try again.")


main()
