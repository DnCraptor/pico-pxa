#!/usr/bin/env python3
"""pico-pxa: a model of an ESP-01S with Espressif's AT firmware, at two Unix sockets: the wire, and what happens to it
(tests/m33/wire.c).

    esp.py KIND WIRE CONTROL [cold] [falls]     KIND: 1.3, 1.7, 2.2 or 5.0, the firmware's generation;
                                        cold: it knows no Wi-Fi network yet, "home" with "secret, word" is there;
                                        falls: after 11 s it starts anew
    esp.py KIND tcp:PORT                the wire; what happens to it is at PORT + 1: for an emulated board (rp2350-run's SERIAL and USB_SERIAL)

The other side's network is 10.77.0.0/24: 10.77.0.1 are the services on this computer (services.py), at 127.77.N.1,
10.77.0.2 is the module. After its documentation, https://github.com/espressif/esp-at/tree/master/docs.
SPDX-License-Identifier: MIT
"""
import asyncio, os, random, re, socket, sys, time

import services

LINKS, WINDOW = 5, 5760
HOST, NET = '10.77.0.1', '127.77.%d.' % (os.getpid() % 250)     # some of them may run at a time
HERE, THERE = NET + '1', NET + '2'
def port(n): return n + 20000 if n < 10000 else n              # no root needed
def note(way, s):                                # SAY=1: shows what is said
    if os.environ.get('SAY'): print('%.3f %s %s' % (time.monotonic() % 1000, way, repr(s) if len(s) < 200 else '%r... %d bytes' % (s[:20], len(s))), file=sys.stderr)


def little(w):                                  # a module has room for two packets that are not acknowledged; Linux would take megabytes
    w.get_extra_info('socket').setsockopt(services.socket.SOL_SOCKET, services.socket.SO_SNDBUF, 2920)


class Link:
    def __init__(self, n, kind, ip, port):
        self.n, self.kind, self.ip, self.port = n, kind, ip, port
        self.data, self.told, self.w, self.ended, self.passive, self.mine = bytearray(), False, None, False, False, 1
        self.room = asyncio.Event()


class Esp:
    def __init__(self, kind, cold):
        self.kind, self.known = kind, not cold
        self.old = kind < '2'
        self.out, self.wire, self.baud, self.heard = asyncio.Queue(), None, 115200, None
        self.loop = asyncio.get_running_loop()
        self.start()

    def start(self):
        for k in list(getattr(self, 'links', {}).values()): self.off(k)
        if getattr(self, 'server', None): self.server.close()
        self.speed, self.links, self.mux, self.passive, self.info, self.server, self.servers = 115200, {}, 0, 0, 0, None, set()
        self.echo, self.line, self.busy, self.want, self.wifi = True, bytearray(), False, None, False
        self.say(''.join(map(chr, random.choices(range(1, 256), k=40))) + '\r\nready\r\n')
        if self.known: self.loop.call_later(1, self.joined)

    def joined(self):
        self.wifi = True
        self.say('WIFI CONNECTED\r\nWIFI GOT IP\r\n')

    # ---- the wire
    def say(self, s):
        self.out.put_nowait((s.encode('latin-1') if isinstance(s, str) else bytes(s), self.speed))
        note('>', s)

    async def writer(self):
        while True:
            data, speed = await self.out.get()
            for i in range(0, len(data), 256):
                part = data[i:i + 256]
                await asyncio.sleep(len(part) * 10 / speed)
                if self.wire:
                    self.wire.write(part if speed == self.baud else bytes(random.randrange(256) for _ in part[:len(part) // 2 + 1]))
                    await self.wire.drain()

    def hear(self, data):
        if self.baud != self.speed: data = bytes(random.randrange(256) for _ in data[:len(data) // 2 + 1])
        while data:
            if self.want:                       # AT+CIPSEND's data
                n = self.want[1]
                self.want[2].extend(data[:n])
                self.want[1] -= len(data[:n])
                data = data[n:]
                if not self.want[1]:
                    link, _, body, to = self.want
                    self.want, self.busy = None, True
                    self.loop.create_task(self.send(link, bytes(body), to))
                continue
            i = data.find(b'\n')
            self.line += data[:i + 1] if i >= 0 else data
            data = data[i + 1:] if i >= 0 else b''
            if i < 0: break
            line, self.line = self.line, bytearray()
            if not line.endswith(b'\r\n'): continue
            line = line[:-2].decode('latin-1')
            if self.echo: self.say(line + '\r\r\n' if self.old else line + '\r\n')
            if self.busy: self.say('busy p...\r\n'); continue
            note('<', line)
            if not line: continue
            self.busy = True
            self.loop.create_task(self.command(line))

    async def command(self, line):
        await asyncio.sleep(.002)
        m = re.fullmatch(r'AT(?:\+?([A-Z_]+)([0-9?=]?.*))?', line, re.S)
        fn = m and (getattr(self, 'at_' + (m[1] or 'at').lower(), None))
        try: answer = await fn(m[2] or '') if fn else 'ERROR'
        except (ValueError, IndexError, KeyError) as e: answer = 'ERROR'
        self.busy = self.want is not None and False
        if answer: self.say('\r\n%s\r\n' % answer)

    # ---- links
    def off(self, k):
        self.links.pop(k.n, None)
        k.ended = True
        k.room.set()
        if k.w: k.w.close()

    def tell(self, k):                          # passive: that there is something
        if k.data and not k.told:
            k.told = True
            self.say('\r\n+IPD,%d,%d\r\n' % (k.n, len(k.data)))

    async def reader(self, k, r):
        try:
            while data := await r.read(1460):
                if k.passive:
                    k.data += data
                    self.tell(k)
                    while len(k.data) >= WINDOW and not k.ended:
                        k.room.clear()
                        await k.room.wait()
                else: self.ipd(k, data, k.ip, k.port)
        except OSError: pass
        while k.data and not k.ended and self.kind >= '5': await asyncio.sleep(.01)      # it says CLOSED when all is read
        if self.links.get(k.n) is k:
            if k.data: self.dead[k.n] = k.data
            self.off(k)
            self.say('%d,CLOSED\r\n' % k.n)

    def ipd(self, k, data, ip, port):
        more = '' if not self.info else (',%s,%d' if self.old else ',"%s",%d') % (ip, port)
        self.say(b'\r\n' + ('+IPD,%d,%d%s:' % (k.n, len(data), more)).encode() + data)

    dead = {}

    async def connect(self, k, ip, to):
        if ip != HOST: await asyncio.sleep(8); raise OSError
        r, k.w = await asyncio.open_connection(HERE, port(to))
        little(k.w)
        self.links[k.n] = k
        self.loop.create_task(self.reader(k, r))

    async def called(self, r, w):
        n = next((n for n in range(LINKS) if n not in self.links), None)
        if n is None: return w.close()
        k = Link(n, 'TCP', HOST, w.get_extra_info('peername')[1])
        k.passive, k.w, k.mine = self.passive and self.kind < '5' or self.passive_all, w, self.port
        little(w)
        self.links[n] = k
        self.say('%d,CONNECT\r\n' % n)
        await self.reader(k, r)

    async def send(self, k, data, to):
        await asyncio.sleep(.003)
        self.say('\r\nRecv %d bytes\r\n' % len(data))
        ok = self.links.get(k.n) is k
        if ok and k.kind == 'TCP':
            k.w.transport.set_write_buffer_limits(0)
            try:
                await asyncio.wait_for(k.w.drain(), 5)          # what came before it is out
                k.w.write(data)
            except (OSError, asyncio.TimeoutError): ok = False
        elif ok: k.udp.sendto(data, (HERE, port(to[1])))
        self.busy = False
        self.say('\r\nSEND OK\r\n' if ok else '\r\nSEND FAIL\r\n')

    # ---- commands
    passive_all = 0
    async def at_at(self, a): return 'OK'
    async def at_e(self, a): self.echo = a == '1'; return 'OK'
    async def at_gmr(self, a):
        self.say({'1.3': 'AT version:1.3.0.0(Jul 14 2016 18:54:01)\r\nSDK version:2.0.0(5a875ba)\r\ncompile time:Mar 31 2017 11:01:57\r\n',
                  '1.7': 'AT version:1.7.5.0(Oct 20 2021 19:14:04)\r\nSDK version:3.0.5(b29dcd3)\r\ncompile time:Oct 20 2021 20:13:50\r\nBin version(Wroom 02):1.7.5\r\n',
                  '2.2': 'AT version:2.2.1.0(4dbcd7c - ESP8266 - Oct 29 2021)\r\nSDK version:v3.4-22-g967752e2\r\ncompile time(6800286):Oct 29 2021\r\nBin version:2.2.1(ESP8266_1MB)\r\n',
                  '5.0': 'AT version:5.0.0.0(aaaaaaa - ESP32C3 - Oct  1 2026)\r\nSDK version:v5.4.1\r\nBin version:v5.0.0.0(MINI-1)\r\n'}[self.kind])
        return 'OK'
    async def at_rst(self, a):
        for k in list(self.links.values()): self.off(k)
        self.loop.call_later(.3, self.start)
        return 'OK'
    async def at_uart_cur(self, a):
        speed = int(a[1:].split(',')[0])
        if speed > 921600: return 'ERROR'
        self.say('\r\nOK\r\n')
        self.speed = speed
    async def at_cwmode(self, a): return 'OK' if a in ('=1', '=3') else 'ERROR'
    async def at_cwautoconn(self, a): return 'OK'
    async def at_cipmux(self, a):
        if self.links or self.server: return 'ERROR'
        self.mux = int(a[1:])
        return 'OK'
    async def at_ciprecvmode(self, a):
        if self.kind in ('1.3', '5.0'): return 'ERROR'
        self.passive = int(a[1:])
        return 'OK'
    async def at_ciprecvtype(self, a):
        if self.kind != '5.0': return 'ERROR'
        link, mode = map(int, a[1:].split(','))
        if link == LINKS: self.passive_all = mode
        elif link in self.links: self.links[link].passive = mode
        else: return 'ERROR'
        return 'OK'
    async def at_cipdinfo(self, a): self.info = int(a[1:]); return 'OK'
    async def at_cifsr(self, a):
        self.say('+CIFSR:STAIP,"%s"\r\n+CIFSR:STAMAC,"5c:cf:7f:00:11:22"\r\n' % ('10.77.0.2' if self.wifi else '0.0.0.0'))
        return 'OK'
    async def at_cwjap(self, a):
        if a == '?':
            self.say('+CWJAP:"home","aa:bb:cc:dd:ee:ff",6,-51,0,1,3,0,1\r\n' if self.wifi else 'No AP\r\n')
            return 'OK'
        if self.wifi: self.say('WIFI DISCONNECT\r\n')
        self.wifi = False
        await asyncio.sleep(.5)
        if a != '="home","secret\\, word"':
            self.say('+CWJAP:%d\r\n' % (3 if not a.startswith('="home",') else 2))
            return 'FAIL' if self.old else 'ERROR'
        self.known = True
        self.joined()
        return 'OK'
    async def at_cwlap(self, a):
        await asyncio.sleep(.3)
        self.say('+CWLAP:(3,"home",-51,"aa:bb:cc:dd:ee:ff",6,-1,-1,4,4,7,0)\r\n+CWLAP:(0,"a, (b) cafe",-80,"aa:bb:cc:dd:ee:00",11,-1,-1,0,0,7,0)\r\n')
        return 'OK'
    async def at_cipdomain(self, a):
        await asyncio.sleep(.05)
        if a[2:-1] not in services.NAMES: return 'DNS Fail\r\n\r\nERROR' if self.old else 'ERROR'
        self.say('+CIPDOMAIN:%s\r\n' % HOST if self.old else '+CIPDOMAIN:"%s"\r\n' % HOST)
        return 'OK'
    async def at_cipsto(self, a): return 'OK' if self.server and int(a[1:]) <= 7200 else 'ERROR'
    async def at_cipserver(self, a):
        on = int(a[1])
        if not on:
            if not self.server: return 'ERROR' if self.old else 'OK'
            self.server.close()
            self.server = None
            return 'OK'
        if not self.mux or self.server: return 'ERROR'
        self.port = int(a.split(',')[1])
        self.server = await asyncio.start_server(self.called, THERE, port(self.port))
        return 'OK'
    async def at_cipstatus(self, a):
        self.say('STATUS:3\r\n')
        for k in self.links.values(): self.say('+CIPSTATUS:%d,"%s","%s",%d,%d,%d\r\n' % (k.n, k.kind, k.ip, k.port, k.mine, k.mine != 1))
        return 'OK'
    async def at_cipstate(self, a):
        if self.old: return 'ERROR'
        for k in self.links.values(): self.say('+CIPSTATE:%d,"%s","%s",%d,%d,%d\r\n' % (k.n, k.kind, k.ip, k.port, k.mine, k.mine != 1))
        return 'OK'
    async def at_cipclose(self, a):
        n = int(a[1:])
        if n == LINKS:
            if not self.mux: return 'ERROR'
            for k in list(self.links.values()): self.off(k)
            return 'OK'
        self.dead.pop(n, None)
        if n not in self.links: return 'UNLINK\r\n\r\nERROR' if self.old else 'ERROR'
        self.off(self.links[n])
        self.say('%d,CLOSED\r\n' % n)
        return 'OK'
    async def at_cipstart(self, a):
        m = re.fullmatch(r'=(\d),"(TCP|UDP)","([0-9.]+)",(\d+)(?:,(\d+),([012]))?', a)
        n = int(m[1])
        if not self.mux or not self.wifi or n >= LINKS: return 'ERROR'
        if n in self.links: return 'ALREADY CONNECTED\r\n\r\nERROR'
        k = Link(n, m[2], m[3], int(m[4]))
        self.dead.pop(n, None)
        k.passive = (self.passive or self.passive_all) and (k.kind == 'TCP' or self.kind == '5.0')
        if k.kind == 'TCP':
            try: await self.connect(k, k.ip, k.port)
            except OSError:
                if self.old: self.say('%d,CLOSED\r\n' % n)
                return 'ERROR'
        else:
            esp = self
            class Udp(asyncio.DatagramProtocol):
                def datagram_received(self, data, peer): esp.ipd(k, data, HOST, peer[1] - 20000 if 20000 <= peer[1] < 30000 else peer[1])
            k.mine = int(m[5])
            k.w = k.udp = (await self.loop.create_datagram_endpoint(Udp, (THERE, port(k.mine))))[0]
            self.links[n] = k
        self.say('%d,CONNECT\r\n' % n)
        return 'OK'
    async def at_cipsend(self, a):
        m = re.fullmatch(r'=(\d),(\d+)(?:,"([0-9.]+)",(\d+))?', a)
        k, n = self.links.get(int(m[1])), int(m[2])
        if not k: return 'link is not valid\r\n\r\nERROR'
        if n > (2048 if self.old else 8192) or not n: return 'ERROR'
        self.want = [k, n, bytearray(), (m[3], int(m[4])) if m[3] else (k.ip, k.port)]
        self.say('\r\nOK\r\n' + ('' if self.old else '\r\n') + '>' + (' ' if self.old else ''))
    async def at_ciprecvdata(self, a):
        n, most = map(int, a[1:].split(','))
        k = self.links.get(n)
        have = k.data if k else self.dead.get(n)
        if not have: return 'ERROR'
        data = bytes(have[:most])
        del have[:most]
        self.say(('+CIPRECVDATA,%d:' if self.old else '+CIPRECVDATA:%d,') % len(data) + ('"%s",%d,' % (k.ip, k.port) if self.kind == '5.0' and self.info and k else '') + data.decode('latin-1'))
        if k:
            k.told = False
            k.room.set()
            self.loop.call_soon(self.tell, k)
        return 'OK'


async def main():
    kind, wire, *rest = sys.argv[1:]
    esp = Esp(kind, 'cold' in rest)
    await services.start(HERE, port, lambda n, w: (THERE, port(n)))
    asyncio.create_task(esp.writer())
    over = asyncio.Event()

    async def on_wire(r, w):
        esp.wire = w
        try:
            while data := await r.read(4096): esp.hear(data)
        except ConnectionError: pass
        over.set()

    async def on_control(r, w):
        while line := (await r.readline()).decode().split():
            if line[0] == 'speed': esp.baud = services.usual(int(line[1]))
            if line[0] == 'reset': esp.start()

    if wire.startswith('tcp:'):
        await asyncio.start_server(on_wire, '127.0.0.1', int(wire[4:]))
        await asyncio.start_server(on_control, '127.0.0.1', int(wire[4:]) + 1)
    else:
        await asyncio.start_unix_server(on_wire, wire)
        await asyncio.start_unix_server(on_control, rest[0])
    if 'falls' in rest: asyncio.get_running_loop().call_later(11, esp.start)
    print('ready', HOST, flush=True)
    await over.wait()


if __name__ == '__main__':
    asyncio.run(main())
