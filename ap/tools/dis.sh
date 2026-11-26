#!/bin/sh
# ap/tools/dis.sh <area> <module id> <lst names...>: disassemble vanilla scripts by their mod lst names
area=$1; mod=$2; shift 2
PYTHONIOENCODING=utf-8 python -I "$(dirname "$0")/evtdis.py" "build/ap_baseline/$area.plf" --lst "${AP_LST:-H:/GhidraProjects/TTYDAP/TTYDAP/rel/include/ttyd.us.lst}" --module "$mod" "$@"
