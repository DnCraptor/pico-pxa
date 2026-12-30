#!/bin/bash
# pico-pxa: ce/dll.c and its DLLs, ce/dlls.c
#   tests/dlls.sh FOLDER EXE [--reloc] [--thumb]     --thumb: the program is Thumb code, and every second DLL
#   tests/dlls.sh FOLDER "EXE EXE-thumb.exe"         the same program twice, for the same DLLs: ARM and Thumb code
# SPDX-License-Identifier: MIT
set -e
D=$(realpath "$1") X=$2; shift 2
T=; [[ " $* " != *" --thumb "* ]] || T=--thumb
cd "$(dirname "$0")"
pe() { python3 ../tools/cepe.py -o "$D/$1" "${@:2}"; }
dll() { pe "$1.dll" --dll "--cflags=-DDLL='$2' $3" "${@:4}" ce/dlls.c; }       # name, letter, more flags
dll alpha a -DALPHA --rc ce/dll.rc --import beta.dll:beta_add,beta_value --export 'alpha_add,alpha_ordinal@7,alpha_value,alpha_upper,alpha_call,alpha_sum,alpha_class,alpha_beta=beta.#1,alpha_ticks=COREDLL.GetTickCount,alpha_delta=delta.delta_id,alpha_loop=alpha.alpha_loop' &
dll beta b '' $T --export beta_add,beta_value,beta_tls &
dll gamma g -DID=1 --export gamma_id,gamma_count &
dll gamma2 g -DID=2 $T --export gamma_id,gamma_count &
dll delta d '' $T --export delta_id &
dll epsilon e '' --import delta.dll:delta_id --export epsilon_id &
wait
dll one 1 '' --import two.dll:two --export one &
dll two 2 '' $T --import one.dll:one --export two &
dll lost l '' --import nowhere.dll:nowhere --import beta.dll:beta_none,beta_add --export lost &
pe other.dll --dll --entry none --machine 0x14c --rc ce/dll.rc &
pe words.dll --dll --entry none --rc ce/dll.rc &
for x in $X; do t=; [[ $x != *-thumb.exe ]] || t=--thumb
pe "$x" $t "$@" --cflags=-DEXE --rc ce/dll.rc --export note --import alpha.dll:alpha_add,alpha_ordinal@7,alpha_value,alpha_upper,alpha_call,alpha_sum,alpha_class,alpha_beta,alpha_ticks ce/dll.c &
done
wait
