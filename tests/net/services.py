"""pico-pxa: what tests/ce/sock.c, inet.c and tls.c talk to: services on this computer.

    services.py             for a board in the same network: "run sock.exe" there with this computer's address
SPDX-License-Identifier: MIT
"""
import asyncio, os, socket, ssl, struct, sys, time, zlib

NAMES = {'pxa.test', 'other.test', 'pool.ntp.org'}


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


connections = 0


async def http(r, w):
    """HTTP/1.1, also as a proxy. What a path does is below"""
    global connections
    connections += 1
    mine, count = connections, 0
    while True:
        head = await r.readuntil(b'\r\n\r\n')
        lines = head.decode('latin-1').split('\r\n')
        verb, path, version = lines[0].split(' ')
        fields = {k.lower(): v.strip() for k, _, v in (l.partition(':') for l in lines[1:] if l)}
        if path.startswith('http://'): path = '/' + path[7:].partition('/')[2]
        if verb == 'CONNECT':                    # it passes on what comes, whoever is meant
            if fields.get('proxy-authorization') != 'Basic bWU6eA==': w.write(b'HTTP/1.1 407 Who?\r\nContent-Length: 0\r\n\r\n'); return
            r2, w2 = await asyncio.open_connection(w.get_extra_info('sockname')[0], w.get_extra_info('sockname')[1] - 4080 + int(path.rpartition(':')[2]))
            w.write(b'HTTP/1.1 200 Through\r\nX: y\r\n\r\n')
            async def pass_on(a, b):
                try:
                    while data := await a.read(4096): b.write(data); await b.drain()
                except OSError: pass
                finally: b.close()
            await asyncio.gather(pass_on(r, w2), pass_on(r2, w))
            return
        path, _, query = path.partition('?')
        body, count = b'', count + 1
        if fields.get('transfer-encoding') == 'chunked':
            while n := int(await r.readline(), 16): body += (await r.readexactly(n + 2))[:-2]
            await r.readline()
        else: body = await r.readexactly(int(fields.get('content-length', 0)))
        status, extra, data, length = '200 OK', [], b'hello, CE\n', True
        name = fields.get('host', '').partition(':')[0]
        here = 'http://%s%s' % (fields.get('host', ''), path)
        if path == '/hello': extra = ['Content-Type: text/plain', 'Last-Modified: Sun, 06 Nov 1994 08:49:37 GMT', 'X-Two: one', 'X-Two: two', 'X-Long: first', '  second']
        elif path == '/bytes':
            data = PATTERN[:int(query)]
            if 'range' in fields:
                at = int(fields['range'][6:].rstrip('-'))
                status, extra, data = '206 Partial Content', ['Content-Range: bytes %d-%d/%d' % (at, len(data) - 1, len(data))], data[at:]
        elif path == '/echo': data = head + body
        elif path == '/crc': data = b'%08x' % zlib.crc32(body)
        elif path in ('/302', '/307', '/loop', '/other', '/https', '/http'):
            status = ('307' if path == '/307' else '302') + ' Elsewhere'
            extra = ['Location: ' + {'/loop': here, '/other': 'http://other.test:4080/echo', '/https': 'https://%s:4443/echo' % name, '/http': 'http://%s:4080/echo' % name}.get(path, 'a/../echo?' + query)]
        elif path == '/secret' and fields.get('authorization') != 'Basic YWxhZGRpbjpvcGVuIHNlc2FtZQ==': status, extra = '401 No', ['WWW-Authenticate: Basic realm="cave"']
        elif path == '/set': extra = ['Set-Cookie: one=1; path=/', 'Set-Cookie: two=2; path=/other', 'Set-Cookie: three=3; path=/; expires=Sun, 06 Nov 1994 08:49:37 GMT', 'Set-Cookie: four=4; path=/; domain=nowhere.test', 'Set-Cookie: five=5; path=/; secure']
        elif path == '/none': status, data, length = '204 Nothing', b'', False
        elif path == '/slow':                    # says nothing until the other side is tired of it: an emulated board has slower seconds
            await r.read()
            return
        elif path == '/hundred': w.write(b'HTTP/1.1 100 Continue\r\n\r\n')
        elif path == '/stream':
            w.write(b'ICY 200 OK\r\nicy-metaint:8192\r\nicy-name:pattern\r\n\r\n' + PATTERN[:30000])
            return
        elif path == '/cut':
            w.write(b'HTTP/1.1 200 OK\r\nContent-Length: 1000\r\n\r\n' + PATTERN[:100])
            return
        elif path == '/chunked':
            w.write(b'HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n')
            at, n = 0, int(query)
            while at < n:
                k = min(n - at, 1 + at * 7 % 3000)
                w.write(b'%x;a=b\r\n' % k + PATTERN[at:at + k] + b'\r\n')
                at += k
                await w.drain()
            w.write(b'0\r\nX-Trailer: 1\r\n\r\n')
            continue
        elif path not in ('/secret', '/once'): status, data = '404 Not Found', b'no\n'
        if length: extra.append('Content-Length: %d' % len(data))
        extra.append('X-Connection: %d.%d' % (mine, count))
        w.write('\r\n'.join(['HTTP/1.1 ' + status, *extra, '', '']).encode() + (data if verb != 'HEAD' else b''))
        await w.drain()
        if path == '/once' or fields.get('connection', '').lower() == 'close': return          # says nothing of it


async def ftp(r, w):
    """pxa, test, or anybody to look; files in memory, each connection has its own"""
    files = {'/numbers.bin': PATTERN[:50000], '/two words.txt': b'one\r\ntwo\r\n', '/pub': None, '/pub/deep.txt': b'deep', '/dos': None, '/dos/a b.txt': b'12345', '/dos/DIR1': None}
    at, server, old, name = '/', None, None, ''
    def say(s): w.write(s.encode() + b'\r\n')
    def full(p): p = (p if p.startswith('/') else at.rstrip('/') + '/' + p).rstrip('/'); return p or '/'
    async def data(give=None):                   # the stream that waits: sends this, or what came
        say('150 now')
        r2, w2 = await asyncio.wait_for(coming, 20)
        server.close()
        try:
            if give is None: return await r2.read()
            w2.write(give)
            await w2.drain()
        finally: w2.close()
    def listed(folder):
        inside = {k.rsplit('/', 1)[1]: v for k, v in files.items() if k.rsplit('/', 1)[0] == folder.rstrip('/')}
        if folder == '/dos': return ''.join('11-12-04  03:45PM  %15s %s\r\n' % ('<DIR>         ' if v is None else len(v), k) for k, v in inside.items())
        return 'total 3\r\n' + ''.join('%srw-r--r--   1 owner    group    %8d Nov 12  2004 %s\r\n' % ('d' if v is None else '-', len(v or b''), k) for k, v in inside.items())
    say('220-pico-pxa\r\n 220 is not the end\r\n220 ready')
    while line := (await r.readline()).decode().rstrip('\r\n'):
        verb, _, what = line.partition(' ')
        verb, path = verb.upper(), full(what)
        if verb == 'USER': name = what; say('331 and the password')
        elif verb == 'PASS': say('230 in' if name == 'anonymous' or (name, what) == ('pxa', 'test') else '530 no')
        elif verb == 'QUIT': say('221 bye'); return
        elif verb in ('TYPE', 'NOOP'): say('200 well')
        elif verb == 'PWD': say('257 "%s" is it' % at.replace('"', '""'))
        elif verb == 'SYST': say('215 UNIX')
        elif verb == 'PASV':
            coming = asyncio.get_running_loop().create_future()
            async def come(r2, w2, to=coming): to.done() or to.set_result((r2, w2))
            while True:                          # above what models of modules move
                server = await asyncio.start_server(come, w.get_extra_info('sockname')[0], 0)
                p = server.sockets[0].getsockname()[1]
                if p >= 10000: break
            say('227 it is (%s,%d,%d).' % (w.get_extra_info('sockname')[0].replace('.', ','), p >> 8, p & 255))
        elif verb == 'SIZE': say('213 %d' % len(files[path]) if files.get(path) is not None else '550 no')
        elif verb == 'RETR':
            if files.get(path) is None: say('550 no such file')
            else:
                try: await data(files[path]); say('226 done')
                except OSError: say('426 it broke off')
        elif verb == 'STOR': files[path] = await data(); say('226 done')
        elif verb in ('LIST', 'NLST'):
            if path != '/' and path not in files: say('550 no such folder')
            else: await data(listed(path).encode()); say('226 done')
        elif verb == 'CWD':
            if path == '/' or files.get(path, 0) is None: at = path; say('250 well')
            else: say('550 no')
        elif verb == 'MKD': files[path] = None; say('257 "%s" made' % path)
        elif verb in ('DELE', 'RMD'): say('250 gone' if files.pop(path, 0) != 0 else '550 no')
        elif verb == 'RNFR': old = path; say('350 to' if path in files else '550 no')
        elif verb == 'RNTO': files[path] = files.pop(old); say('250 well')
        else: say('502 what?')
        await w.drain()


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


def secured(name, ciphers=None, oldest=None):
    """With a certificate of tls/"""
    c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    c.load_cert_chain(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'tls', name + '.pem'))
    if ciphers: c.set_ciphers(ciphers)
    if oldest: c.minimum_version = oldest
    return c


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
    for n, fn in {7: echo, 4000: source, 4001: checksum, 4002: lambda r, w: calls(r, w, reach), 4003: reset, 4004: deaf, 4021: ftp, 4080: http}.items():
        s = socket.create_server((ip, port(n)))
        if n == 4004: s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
        await asyncio.start_server(serve(fn), sock=s, limit=1 << 20)
    for n, how in {4443: ('rsa',), 4444: ('ec', 'ECDHE-ECDSA-CHACHA20-POLY1305'), 4445: ('old',), 4446: ('stranger',), 4447: ('ec', None, ssl.TLSVersion.TLSv1_3)}.items():
        await asyncio.start_server(serve(http), sock=socket.create_server((ip, port(n))), limit=1 << 20, ssl=secured(*how))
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
