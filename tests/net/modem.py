#!/usr/bin/env python3
"""pico-pxa: a model of a modem with the ZiModem firmware, at two Unix sockets: the wire, and what happens to it
(tests/m33/wire.c). Its PPP leads into the network of this computer: /dev/net/tun, so it needs root on Linux.

    modem.py KIND WIRE CONTROL [cold] [falls]     KIND: 4.0.2 or 4.0.4, the firmware (the older one knows no DNS option);
                                        cold: it knows no Wi-Fi network yet, "home" with "secret" is there;
                                        falls: after 11 s it starts anew
    modem.py KIND tcp:PORT              for an emulated board, as with esp.py

10.N.0.1 are the services on this computer (services.py), 10.N.0.2 is the other end of PPP; N is said in the first line.
SPDX-License-Identifier: MIT
"""
import asyncio, errno, fcntl, os, random, re, struct, subprocess, sys, time

import services

HOST = HERE = ''                                                # tunnel()


def note(way, s):                                               # SAY=1: shows what is said
    if os.environ.get('SAY'): print('%.3f %s %s' % (time.monotonic() % 1000, way, repr(s)[:200]), file=sys.stderr)


def fcs(data):
    f = 0xffff
    for c in data:
        f ^= c
        for _ in range(8): f = f >> 1 ^ (0x8408 if f & 1 else 0)
    return f


def frame(protocol, data):
    data = b'\xff\x03' + struct.pack('>H', protocol) + data
    data += struct.pack('<H', fcs(data) ^ 0xffff)
    return b'\x7e' + b''.join(bytes([0x7d, c ^ 0x20]) if c in (0x7d, 0x7e) else bytes([c]) for c in data) + b'\x7e'


class Modem:
    def __init__(self, kind, cold, tun):
        self.kind, self.stored, self.tun = kind, None if cold else 'home', tun
        self.out, self.wire, self.baud, self.kept = asyncio.Queue(), None, 1200, 1200
        self.loop = asyncio.get_running_loop()
        self.loop.add_reader(tun, self.packet)
        self.damage = 0
        self.start()

    def start(self):                                            # it joins the network that it knows, and is silent until then
        self.speed, self.wifi, self.line, self.ppp, self.busy, self.echo = self.kept, None, bytearray(), False, True, True
        self.loop.call_later(1.5 if self.stored else .3, self.started)

    def started(self):
        self.busy, self.wifi = False, self.stored
        self.say('\r\nZIMODEM Firmware v%s\r\nREADY.\r\n' % self.kind)

    # ---- the wire
    def say(self, s):
        self.out.put_nowait((s.encode('latin-1') if isinstance(s, str) else s, self.speed))
        note('>', s)

    async def writer(self):
        while True:
            data, speed = await self.out.get()
            for i in range(0, len(data), 256):
                part = data[i:i + 256]
                await asyncio.sleep(len(part) * 10 / speed)
                if not self.wire: continue
                self.wire.write(part if speed == self.baud else bytes(random.randrange(256) for _ in part[:len(part) // 2 + 1]))
                try: await self.wire.drain()
                except ConnectionError: self.wire = None

    def hear(self, data):
        if self.baud != self.speed: data = bytes(random.randrange(256) for _ in data[:len(data) // 2 + 1])
        for c in data:
            if self.ppp:
                if c == 0x7e:
                    if self.line and time.monotonic() > self.deaf: self.frame(bytes(self.line))
                    self.line, self.escape = bytearray(), 0
                elif c == 0x7d: self.escape = 0x20
                else:
                    self.line.append(c ^ self.escape)
                    self.escape = 0
            elif c == 13:
                line, self.line = self.line.decode('latin-1'), bytearray()
                if self.busy: continue
                if self.echo: self.say(line + '\r\n')
                note('<', line)
                if line.strip(): self.loop.create_task(self.command(line))
            elif c != 10: self.line.append(c)

    # ---- PPP
    def frame(self, f):
        if fcs(f) != 0xf0b8 or f[:2] != b'\xff\x03': return note('<', 'no frame: %r' % f)
        protocol, f = struct.unpack('>H', f[2:4])[0], f[4:-2]
        if protocol == 0x21:
            self.count += 1
            if self.agreed:
                try: os.write(self.tun, f)
                except OSError: pass
            return
        code, number, n = struct.unpack('>BBH', f[:4])
        f = f[4:n]
        note('<', 'PPP %x code %d number %d %s' % (protocol, code, number, f.hex()))
        answer = lambda c, data=f: self.say(frame(protocol, struct.pack('>BBH', c, number, 4 + len(data)) + data))
        if protocol == 0xc021:
            if code == 1:
                answer(2)
                if not self.asked:
                    self.asked = True
                    if random.random() < .5: self.say(frame(protocol, bytes([1, 1, 0, 4])))         # or it gets lost
            elif code == 2: self.agreed = True
            elif code == 5: answer(6); self.ppp = False; self.line = bytearray(); note('-', 'PPP ends')
        elif protocol == 0x8021 and code == 1:
            want, bad = {3: ip(HERE if self.wifi else '0.0.0.0'), 129: ip(HOST)}, b''
            while f:
                if f[0] == 129 and self.kind < '4.0.3.4': pass                                      # it does not know that one
                elif f[0] in want and f[2:6] != want[f[0]]: bad += bytes([f[0], 6]) + want[f[0]]
                f = f[f[1]:]
            answer(3, bad) if bad else answer(2)

    def packet(self):
        data = os.read(self.tun, 2000)
        if data[0] >> 4 != 4 or not self.ppp or not self.agreed or self.out.qsize() > 30: return
        f = bytearray(frame(0x21, data))
        self.damage += 1
        if self.damage % 101 == 0: f[len(f) // 2] ^= 1                                                # a bad wire
        self.say(bytes(f))

    # ---- commands
    async def command(self, line):
        self.busy = True
        await asyncio.sleep(.005)
        m = re.fullmatch(r'AT(.*)', line.strip(), re.I)
        answer = await self.do(m[1]) if m else 'ERROR'
        self.busy = False
        if answer: self.say('\r\n%s\r\n' % answer)

    async def do(self, a):
        if a in ('', 'Q0V1'): return 'OK'
        if a == '&W': self.kept, self.stored = self.speed, self.wifi; return 'OK'
        if a == 'I4': return '\r\n%s\r\n\r\nOK' % self.kind
        if a == 'I3': return '\r\n%s\r\n\r\nOK' % (self.stored or self.wifi or '')
        if a == 'I2': return '\r\n%s\r\n\r\nOK' % (HERE if self.wifi else '0.0.0.0')
        if a == 'W':
            await asyncio.sleep(.5)
            return '\r\nhome (-51)*\r\na cafe (-80)\r\n\r\nOK'
        if a.startswith('W"'):
            await asyncio.sleep(1)
            self.wifi = 'home' if a == 'W"home,secret"' else None
            return 'OK' if self.wifi else 'ERROR'
        if a == 'C':
            await asyncio.sleep(1)
            self.wifi = self.stored
            return 'OK' if self.wifi else 'ERROR'
        if a[0] == 'B' and a[1:].isdigit():
            await asyncio.sleep(.5)
            self.speed = int(a[1:])
            return 'OK'
        if a == '+PPP':
            self.ppp, self.agreed, self.asked, self.count, self.line, self.escape = True, False, False, 0, bytearray(), 0
            self.deaf = time.monotonic() + 1
            return ''
        return 'ERROR'


def ip(s): return bytes(map(int, s.split('.')))


def patient(name, ms):                                          # an emulated board is slower than this computer's clock: TCP repeats nothing so soon
    def attr(kind, data): return struct.pack('HH', 4 + len(data), kind) + data + bytes(-len(data) % 4)
    route = struct.pack('8BI', 2, 32, 0, 0, 254, 4, 253, 1, 0)  # rtmsg: to one address in the main table, on this link
    route += attr(1, ip(HERE)) + attr(4, struct.pack('I', services.socket.if_nametoindex(name))) + attr(7, ip(HOST))
    route += attr(8, attr(1, struct.pack('I', 1 << 13)) + attr(13, struct.pack('I', ms)))      # metrics: RTAX_RTO_MIN, and that it holds
    with services.socket.socket(services.socket.AF_NETLINK, services.socket.SOCK_RAW, 0) as s:
        s.send(struct.pack('IHHII', 16 + len(route), 24, 0x105, 1, 0) + route)                 # RTM_NEWROUTE: REQUEST, ACK, REPLACE
        error = struct.unpack_from('i', s.recv(4096), 16)[0]
    if error: print('its route stays as it is:', os.strerror(-error), file=sys.stderr)


def tunnel():                                                   # into this computer's network; some of us may run at a time
    global HOST, HERE
    try: tun = os.open('/dev/net/tun', os.O_RDWR | os.O_NONBLOCK)
    except OSError as e: sys.exit('no way: %s' % e)
    for n in range(100, 250):
        name, HOST, HERE = 'pxa%d' % n, '10.%d.0.1' % n, '10.%d.0.2' % n
        try: fcntl.ioctl(tun, 0x400454ca, struct.pack('16sH', name.encode(), 0x1001))              # TUNSETIFF: IFF_TUN | IFF_NO_PI
        except OSError as e:
            if e.errno != errno.EBUSY: sys.exit('no way: %s' % e)
        else: break
    else: sys.exit('no way: too many of them')
    fcntl.ioctl(services.socket.socket(), 0x8916, struct.pack('16sHH4s8x', name.encode(), 2, 0, ip(HOST)))         # its address,
    fcntl.ioctl(services.socket.socket(), 0x8918, struct.pack('16sHH4s8x', name.encode(), 2, 0, ip(HERE)))         # the other end's,
    fcntl.ioctl(services.socket.socket(), 0x8914, struct.pack('16sH', name.encode(), 0x51))                        # and up
    return tun, name


async def main():
    kind, wire, *rest = sys.argv[1:]
    tun, name = tunnel()
    if wire.startswith('tcp:'): patient(name, 8000)
    modem = Modem(kind, 'cold' in rest, tun)
    await services.start(HOST, lambda n: n, lambda n, w: (HERE, n), dns=True)
    asyncio.create_task(modem.writer())
    over, used = asyncio.Event(), False

    async def on_wire(r, w):
        nonlocal used
        if used: modem.start()                  # it was unplugged, and had no power
        used, modem.wire = True, w
        try:
            while data := await r.read(4096): modem.hear(data)
        except ConnectionError: pass
        if not wire.startswith('tcp:'): over.set()

    async def on_control(r, w):
        while line := (await r.readline()).decode().split():
            note('-', line)
            if line[0] == 'speed': modem.baud = services.usual(int(line[1]))
            if line[0] == 'reset': modem.start()

    if wire.startswith('tcp:'):
        await asyncio.start_server(on_wire, '127.0.0.1', int(wire[4:]))
        await asyncio.start_server(on_control, '127.0.0.1', int(wire[4:]) + 1)
    else:
        await asyncio.start_unix_server(on_wire, wire)
        await asyncio.start_unix_server(on_control, rest[0])
    if 'falls' in rest: asyncio.get_running_loop().call_later(11, modem.start)
    print('ready', HOST, flush=True)
    await over.wait()


if __name__ == '__main__':
    asyncio.run(main())
