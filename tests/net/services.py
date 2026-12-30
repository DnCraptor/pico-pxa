"""pico-pxa: what tests/ce/sock.c talks to: services on this computer.

    services.py             for a board in the same network: "run sock.exe" there with this computer's address
SPDX-License-Identifier: MIT
"""
import asyncio, socket, struct, sys, time, zlib

NAMES = {'pxa.test', 'pool.ntp.org'}


def pattern(n, at=0):
    return bytes((i * 7 + (i >> 8) * 13 + (i >> 16)) & 255 for i in range(at, at + n))


PATTERN = pattern(200000)


async def echo(r, w):
    while data := await r.read(4096):
        w.write(data)
        await w.drain()


async def source(r, w):
    w.write(PATTERN[:int(await r.readline())])


async def checksum(r, w):
    w.write(struct.pack('<I', zlib.crc32(await r.readexactly(int(await r.readline())))))


async def calls(r, w, reach):
    port = int(await r.readline())
    r2, w2 = await asyncio.open_connection(*reach(port, w), local_addr=(w.get_extra_info('sockname')[0], 0))
    w2.write(b'hello\n')
    w.write(await r2.readline())
    w2.close()


async def reset(r, w):
    w.get_extra_info('socket').setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
    w.transport.abort()


async def deaf(r, w):
    w.transport.pause_reading()
    await asyncio.sleep(3600)


class Echo(asyncio.DatagramProtocol):
    def connection_made(self, t): self.t = t
    def datagram_received(self, data, peer): self.t.sendto(data, peer)


class Elsewhere(asyncio.DatagramProtocol):
    def datagram_received(self, data, peer):
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
            s.bind((self.t.get_extra_info('sockname')[0], 0))
            s.sendto(b'here', peer)
    def connection_made(self, t): self.t = t


class Clock(Echo):
    """SNTP"""
    def datagram_received(self, data, peer):
        now = struct.pack('>I', int(time.time()) + 2208988800) + bytes(4)
        self.t.sendto(bytes([0x24, 2, 6, 0xec]) + bytes(12) + now + data[40:48] + now + now, peer)


class Names(Echo):
    """DNS: the names above are this computer; nobody else has one"""
    def datagram_received(self, data, peer):
        name, at = [], 12
        while data[at]:
            name.append(data[at + 1:at + 1 + data[at]].decode())
            at += 1 + data[at]
        known = '.'.join(name) in NAMES and data[at + 1:at + 3] == b'\0\1'
        head = data[:2] + (b'\x81\x80' if known else b'\x81\x83') + b'\0\1' + (b'\0\1' if known else b'\0\0') + bytes(4)
        here = socket.inet_aton(self.t.get_extra_info('sockname')[0])
        self.t.sendto(head + data[12:at + 5] + (b'\xc0\x0c\0\1\0\1\0\0\0\x3c\0\4' + here if known else b''), peer)


def usual(baud):                                 # what a divider makes of a usual speed is that speed
    return next((s for s in (1200, 9600, 115200, 230400, 460800, 921600) if abs(baud - s) < s / 40), baud)


async def start(ip, port, reach=lambda port, w: (w.get_extra_info('peername')[0], port), dns=False):
    """port(n): where the service n listens. reach(n, w): where port n of the other side of w is"""
    def serve(fn):
        async def one(r, w):
            try:
                await fn(r, w)
                await w.drain()
            except (OSError, asyncio.IncompleteReadError, ValueError):
                pass
            finally:
                w.close()
        return one
    loop = asyncio.get_running_loop()
    for n, fn in {7: echo, 4000: source, 4001: checksum, 4002: lambda r, w: calls(r, w, reach), 4003: reset, 4004: deaf}.items():
        s = socket.create_server((ip, port(n)))
        if n == 4004: s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
        await asyncio.start_server(serve(fn), sock=s, limit=1 << 20)
    for n, kind in {7: Echo, 4005: Elsewhere, 123: Clock, **({53: Names} if dns else {})}.items():
        await loop.create_datagram_endpoint(kind, (ip, port(n)))


async def alone():
    await start('0.0.0.0', lambda n: n)
    print('ready; Ctrl+C ends it', flush=True)
    await asyncio.sleep(1 << 30)


if __name__ == '__main__':
    try: asyncio.run(alone())
    except KeyboardInterrupt: pass
    except OSError as e: sys.exit('no way: %s' % e)
