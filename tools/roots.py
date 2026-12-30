"""pico-pxa: the certificate authorities for src/net/tls.c, from Mozilla's list in its PEM form.

    roots.py cacert.pem src/net/roots.bin

cacert.pem: https://curl.se/docs/caextract.html, or the one in the Python package certifi. Of each authority only its
name, its key and its time are kept, as a small certificate that nobody has signed: who trusts it does not look at that.
The file: for each one three numbers of 16 bits, the certificate's length, where its name begins in it and the name's
length; then the certificate. A length of 0 is the end.
SPDX-License-Identifier: MIT
"""
import struct, sys
from cryptography import x509
from cryptography.hazmat.primitives.serialization import Encoding, PublicFormat
from cryptography.hazmat.primitives.asymmetric import ec, rsa


def der(tag, *parts):
    data = b''.join(parts)
    n = len(data)
    return bytes([tag]) + (bytes([n]) if n < 128 else bytes([0x81, n]) if n < 256 else b'\x82' + struct.pack('>H', n)) + data


def when(t):
    return der(0x17, t.strftime('%y%m%d%H%M%SZ').encode()) if t.year < 2050 else der(0x18, t.strftime('%Y%m%d%H%M%SZ').encode())


SHA256_RSA = der(0x30, bytes.fromhex('06092a864886f70d01010b0500'))
CURVES = (ec.SECP256R1, ec.SECP384R1)           # those that src/net/tls_config.h has

out, count = b'', 0
for c in x509.load_pem_x509_certificates(open(sys.argv[1], 'rb').read()):
    key, name = c.public_key(), c.subject.public_bytes()
    if not (isinstance(key, rsa.RSAPublicKey) or isinstance(key, ec.EllipticCurvePublicKey) and isinstance(key.curve, CURVES)):
        print('left out:', c.subject.rfc4514_string())
        continue
    assert name in c.tbs_certificate_bytes
    body = der(0x30, der(2, b'\1'), SHA256_RSA, name, der(0x30, when(c.not_valid_before_utc), when(c.not_valid_after_utc)), name,
               key.public_bytes(Encoding.DER, PublicFormat.SubjectPublicKeyInfo))
    small = der(0x30, body, SHA256_RSA, der(3, b'\0\0'))
    out += struct.pack('<HHH', len(small), small.rindex(name), len(name)) + small
    count += 1
open(sys.argv[2], 'wb').write(out + bytes(6))
print(count, 'authorities,', len(out) + 6, 'bytes')
