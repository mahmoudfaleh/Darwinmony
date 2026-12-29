#!/bin/sh
set -e
cd /root
busybox mkdir -p dev/input sys/dev/char sys/class/input
device() {
    dev=sys/devices/virtual/input/input$1
    ev=$dev/event$1
    busybox mkdir -p "$ev"
    echo "$2" >"$dev/name"
    printf 'PRODUCT=6/1/1/1\nNAME="%s"\nPHYS="msh/input%s"\n%b\n' "$2" "$1" "$3" >"$dev/uevent"
    printf 'MAJOR=13\nMINOR=%s\nDEVNAME=input/event%s\n' "$((64+$1))" "$1" >"$ev/uevent"
    echo "13:$((64+$1))" >"$ev/dev"
    busybox ln -sfn ../../../../../class/input "$dev/subsystem"
    busybox ln -sfn ../../../../../../class/input "$ev/subsystem"
    busybox ln -sfn "../../devices/virtual/input/input$1" "sys/class/input/input$1"
    busybox ln -sfn "../../devices/virtual/input/input$1/event$1" "sys/class/input/event$1"
    busybox ln -sfn "../../devices/virtual/input/input$1/event$1" "sys/dev/char/13:$((64+$1))"
    [ -p "dev/input/event$1" ] || busybox mkfifo "dev/input/event$1"
    busybox chmod "166$1" "dev/input/event$1"
}
device 0 "msh touch screen" 'PROP=2\nEV=b\nKEY=400 0 0 0 0 0\nABS=260800000000003'
busybox tr ',' ' ' </sys/class/graphics/fb0/virtual_size >sys/devices/virtual/input/input0/size
device 1 "msh keys" 'PROP=0\nEV=3\nKEY=40000000 1e000000000000 0'
device 2 "msh keyboard" 'PROP=0\nEV=100003\nKEY=1ffffffffffffff ffffffffffffffff ffffffffffffffff fffffffffffffffe'
device 3 "msh mouse" 'PROP=0\nEV=7\nKEY=1f0000 0 0 0 0\nREL=1943'
