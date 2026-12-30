#!/bin/bash
# pico-pxa: the certificates for tests/ce/tls.c and tests/net/services.py, with openssl. Once was enough: a new authority
# has to go into tls.c. The authority's own key is thrown away, so nobody can sign with it, and a board that has met it
# in the test trusts nobody new. The servers' keys are here for all to see: for tests only.
# SPDX-License-Identifier: MIT
set -e; cd "$(dirname "$0")"; T=$(mktemp -d)
names="subjectAltName=DNS:pxa.test,IP:10.77.0.1,IP:10.100.0.1"
key() { case $1 in rsa*) openssl genpkey -quiet -algorithm RSA -pkeyopt rsa_keygen_bits:${1#rsa} -out "$2";; *) openssl genpkey -quiet -algorithm EC -pkeyopt ec_paramgen_curve:$1 -out "$2";; esac; }
sign() { # name of the key, subject, who signs, extensions, from, to
    openssl req -new -key "$T/$1.key" -subj "/CN=$2" -out "$T/$1.csr"
    openssl ca -batch -notext -in "$T/$1.csr" -out "$T/$1.crt" -keyfile "$T/$3.key" $([ $1 = $3 ] && echo -selfsign || echo -cert "$T/$3.crt") -startdate $5 -enddate $6 -extfile <(echo "$4") \
        -config <(printf "[ca]\ndefault_ca=c\n[c]\nnew_certs_dir=$T\ndatabase=$T/db\nrand_serial=yes\ndefault_md=sha256\npolicy=p\nunique_subject=no\n[p]\ncommonName=supplied\n") 2> /dev/null; }
touch "$T/db"
key rsa3072 "$T/root.key"; key P-384 "$T/between.key"; key rsa2048 "$T/rsa.key"; key P-256 "$T/ec.key"; key P-256 "$T/old.key"; key P-256 "$T/stranger.key"
ca="basicConstraints=critical,CA:TRUE"
sign root "pico-pxa test authority" root "$ca" 20260101000000Z 20491231000000Z
sign between "pico-pxa between" root "$ca" 20260101000000Z 20491231000000Z
sign rsa pxa.test between "$names" 20260101000000Z 20491231000000Z
sign ec pxa.test between "$names" 20260101000000Z 20491231000000Z
sign old pxa.test between "$names" 20260101000000Z 20260201000000Z
sign stranger pxa.test stranger "$names" 20260101000000Z 20491231000000Z
for n in rsa ec old; do cat "$T/$n.key" "$T/$n.crt" "$T/between.crt" > $n.pem; done
cat "$T/stranger.key" "$T/stranger.crt" > stranger.pem
cp "$T/root.crt" root.pem
rm -r "$T"
