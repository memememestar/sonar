#!/usr/bin/env python3
"""Reference heart-rate logger for HeartScope validation.

Reads the heart rate a Garmin watch broadcasts (Forerunner 255: hold UP > Watch settings /
Sensors > Wrist Heart Rate > Broadcast Heart Rate) and writes one CSV row per value:

    unix_s,bpm,rr_ms,contact,source

  unix_s   Mac wall clock when the value arrived (same clock as HeartScope's --csv unix_s)
  bpm      heart rate the watch reports (its own optical estimate, already smoothed)
  rr_ms    beat-to-beat intervals in ms, ';'-separated, if the watch sends them (often empty)
  contact  1/0 skin contact if reported, empty if not
  source   ble / ant / demo

Inputs:
  --ble (default)  Bluetooth LE Heart Rate Service 0x180D. No dongle. Needs: pip install bleak
  --ant            ANT+ HR profile through a USB ANT+ stick. Needs: pip install openant
  --demo           fake 1 Hz stream (72 bpm, slow wander) to test the pipeline without a watch

Usage:
  python3 garmin_hr.py --scan                      list BLE heart-rate devices nearby
  python3 garmin_hr.py --csv garmin.csv            log until Ctrl-C (or --seconds S)
  python3 garmin_hr.py --csv g.csv --name Forerunner   pick a device by name
"""
import argparse, asyncio, csv, math, random, signal, sys, time

HR_SERVICE = "0000180d-0000-1000-8000-00805f9b34fb"
HR_MEASUREMENT = "00002a37-0000-1000-8000-00805f9b34fb"


def parse_hr_measurement(data: bytes):
    """Bluetooth SIG Heart Rate Measurement (0x2A37) -> (bpm, [rr_ms], contact or None)."""
    flags = data[0]
    i = 1
    if flags & 0x01:
        bpm = int.from_bytes(data[i:i + 2], "little"); i += 2
    else:
        bpm = data[i]; i += 1
    contact = None
    if flags & 0x04:                      # contact detection supported
        contact = 1 if flags & 0x02 else 0
    if flags & 0x08:                      # energy expended present
        i += 2
    rr = []
    if flags & 0x10:                      # RR intervals, 1/1024 s each
        while i + 1 < len(data):
            rr.append(int.from_bytes(data[i:i + 2], "little") * 1000.0 / 1024.0); i += 2
    return bpm, rr, contact


class Logger:
    def __init__(self, path, source, quiet=False):
        self.f = open(path, "w", newline="") if path else None
        self.w = csv.writer(self.f) if self.f else None
        if self.w:
            self.w.writerow(["unix_s", "bpm", "rr_ms", "contact", "source"])
        self.source, self.quiet, self.n = source, quiet, 0

    def add(self, bpm, rr=(), contact=None, t=None):
        t = time.time() if t is None else t
        self.n += 1
        if self.w:
            self.w.writerow([f"{t:.3f}", bpm, ";".join(f"{x:.0f}" for x in rr),
                             "" if contact is None else contact, self.source])
            self.f.flush()
        if not self.quiet:
            extra = f"  RR {', '.join(f'{x:.0f}' for x in rr)} ms" if rr else ""
            print(f"{time.strftime('%H:%M:%S', time.localtime(t))}  watch  {bpm:3d} bpm{extra}", flush=True)

    def close(self):
        if self.f:
            self.f.close()


async def ble_find(name, timeout):
    from bleak import BleakScanner
    found = await BleakScanner.discover(timeout=timeout, return_adv=True)
    hits = []
    for dev, adv in found.values():
        nm = dev.name or adv.local_name or ""
        has_hr = HR_SERVICE in [u.lower() for u in (adv.service_uuids or [])]
        if (name and name.lower() in nm.lower()) or (not name and has_hr):
            hits.append((dev, nm, adv.rssi, has_hr))
    return hits


async def ble_scan(timeout):
    hits = await ble_find(None, timeout)
    if not hits:
        print("No heart-rate broadcast found. On the watch, start Broadcast Heart Rate and keep it near the Mac.")
    for dev, nm, rssi, _ in hits:
        print(f"  {nm or '(no name)'}   id {dev.address}   signal {rssi} dBm")


async def ble_run(args, log, stop):
    from bleak import BleakClient
    while not stop.is_set():
        print("Looking for the watch (Broadcast Heart Rate must be on)...", flush=True)
        hits = await ble_find(args.name, args.scan_seconds)
        if not hits:
            await asyncio.sleep(1); continue
        dev, nm, rssi, _ = max(hits, key=lambda h: h[2] or -999)
        print(f"Connecting to {nm or dev.address} ({rssi} dBm)...", flush=True)
        try:
            async with BleakClient(dev) as client:
                def on_data(_, data):
                    bpm, rr, contact = parse_hr_measurement(bytes(data))
                    if bpm > 0:
                        log.add(bpm, rr, contact)
                await client.start_notify(HR_MEASUREMENT, on_data)
                print("Connected. Logging; Ctrl-C to stop.", flush=True)
                while not stop.is_set() and client.is_connected:
                    await asyncio.sleep(0.5)
        except Exception as e:  # watch went out of range, broadcast stopped, ...
            print(f"Connection lost ({e}); retrying.", flush=True)
        if not stop.is_set():
            print("Disconnected; reconnecting.", flush=True)


def ant_run(args, log):
    """ANT+ HR profile via openant (USB stick). Untested on real hardware so far."""
    from openant.easy.node import Node
    from openant.devices import ANTPLUS_NETWORK_KEY
    from openant.devices.heart_rate import HeartRate, HeartRateData
    node = Node()
    node.set_network_key(0x00, ANTPLUS_NETWORK_KEY)
    dev = HeartRate(node, device_id=args.ant_id)
    last = {"count": None, "time": None}

    def on_data(page, page_name, data):
        if isinstance(data, HeartRateData) and data.heart_rate:
            rr = []
            if last["count"] is not None and data.beat_count != last["count"]:
                dt = (data.beat_time - last["time"]) % 64.0   # beat_time in s, wraps at 64 s
                beats = (data.beat_count - last["count"]) % 256
                if beats == 1 and 0.25 < dt < 2.5:
                    rr = [dt * 1000]
            last["count"], last["time"] = data.beat_count, data.beat_time
            log.add(int(data.heart_rate), rr)

    dev.on_device_data = on_data
    print("Listening for ANT+ heart rate; Ctrl-C to stop.", flush=True)
    try:
        node.start()
    finally:
        dev.close_channel(); node.stop()


def demo_run(args, log, deadline):
    t0 = time.time(); rng = random.Random(1)
    while time.time() < deadline:
        t = time.time() - t0
        bpm = round(72 + 4 * math.sin(2 * math.pi * t / 90) + rng.gauss(0, 0.7))
        log.add(bpm, [60000 / bpm])
        time.sleep(1)


def main():
    ap = argparse.ArgumentParser(description="Log a Garmin watch's broadcast heart rate to CSV.")
    g = ap.add_mutually_exclusive_group()
    g.add_argument("--ble", action="store_true", help="Bluetooth LE (default)")
    g.add_argument("--ant", action="store_true", help="ANT+ USB stick")
    g.add_argument("--demo", action="store_true", help="fake data, no watch")
    ap.add_argument("--scan", action="store_true", help="list BLE heart-rate devices and exit")
    ap.add_argument("--csv", help="output CSV file")
    ap.add_argument("--name", help="BLE: pick the device whose name contains this text")
    ap.add_argument("--ant-id", type=int, default=0, help="ANT+: device number (0 = first found)")
    ap.add_argument("--seconds", type=float, default=0, help="stop after S seconds (0 = until Ctrl-C)")
    ap.add_argument("--scan-seconds", type=float, default=6)
    ap.add_argument("--quiet", action="store_true")
    a = ap.parse_args()

    if a.scan:
        asyncio.run(ble_scan(a.scan_seconds)); return
    source = "ant" if a.ant else "demo" if a.demo else "ble"
    log = Logger(a.csv, source, a.quiet)
    deadline = time.time() + a.seconds if a.seconds > 0 else float("inf")
    def to_interrupt(*_): raise KeyboardInterrupt
    signal.signal(signal.SIGTERM, to_interrupt)   # compare_session.sh stops us with SIGTERM
    try:
        if a.demo:
            demo_run(a, log, deadline)
        elif a.ant:
            ant_run(a, log)
        else:
            async def go():
                stop = asyncio.Event()
                loop = asyncio.get_running_loop()
                for s in (signal.SIGINT, signal.SIGTERM):
                    try: loop.add_signal_handler(s, stop.set)
                    except NotImplementedError: pass
                if a.seconds > 0:
                    loop.call_later(a.seconds, stop.set)
                await ble_run(a, log, stop)
            asyncio.run(go())
    except KeyboardInterrupt:
        pass
    except ImportError as e:
        sys.exit(f"Missing Python package ({e.name}). Install with: pip install {'openant' if a.ant else 'bleak'}")
    finally:
        log.close()
        print(f"\n{log.n} watch readings" + (f" saved to {a.csv}" if a.csv else ""))


if __name__ == "__main__":
    main()
