#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
check(){
    printf '%s\n' "$1" | sh tools/matepad-gpu.sh --classify | grep -F "$2"
}
check 'Kirin T90A' 'No verified GPU backend'
check 'Kirin T92B' 'No verified GPU backend'
check 'Maleoon' 'No verified GPU backend'
check 'Kirin 990 Mali-G76' 'Check kbase'
check 'Mali-G76' 'No automatic selection'
check 'unknown' 'No automatic selection'
check 'GLES Maleoon 920A' 'Test Android hardware buffer import'
