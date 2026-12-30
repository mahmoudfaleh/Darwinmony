#!/bin/sh
# QEMU user networking. The guest kernel routes real traffic, msh presents
# that route to HarmonyOS through its virtual Wi-Fi HAL.
set -e
for module in failover net_failover virtio_net; do
    busybox insmod "/$module.ko"
done
for attempt in 1 2 3 4 5 6 7 8 9 10; do
    [ -e /sys/class/net/eth0 ] && break
    busybox sleep .1
done
busybox ip link set lo up
busybox ip link set eth0 up
busybox ip addr add 10.0.2.15/24 dev eth0
busybox ip route add default via 10.0.2.2 dev eth0
busybox mkdir -p /etc
echo 'nameserver 10.0.2.3' >/etc/resolv.conf
# Little endian IPv4 address, prefix, gateway, resolver, Wi-Fi.
echo '251789322 24 33685514 50462730 2' >/run/net
echo 'Darwinmony NAT ready'
[ -x /root/system/bin/init ] || exit 0
busybox mkdir -p /root/dev/msh
busybox cat >/root/dev/msh/wifi <<AIR
ssid=Darwinmony
bssid=02:6d:73:68:00:10
rssi=-50
freq=5180
speed=866
security=0
standard=5
AIR
d=/root/sys/class/net/wlan0
busybox mkdir -p "$d/statistics"
echo 02:6d:73:68:00:02 >"$d/address"
echo 1500 >"$d/mtu"
echo 1 >"$d/carrier"
echo up >"$d/operstate"
echo 1 >"$d/type"
echo 3 >"$d/ifindex"
echo 0x1003 >"$d/flags"
echo 866 >"$d/speed"
echo full >"$d/duplex"
for counter in rx_bytes rx_packets rx_errors rx_dropped tx_bytes tx_packets tx_errors tx_dropped; do
    echo 0 >"$d/statistics/$counter"
done
dir=/root/data/service/el1/public/wifi
file=$dir/device_config.conf
busybox mkdir -p "$dir"
# Seed the virtual access point once. Respect saved networks and Forget.
if [ ! -e /root/.darwin-wifi ]; then
    if ! busybox grep -qi 'HexSsid=44617277696e6d6f6e79$' "$file" 2>/dev/null; then
        count=0
        if [ -s "$file" ]; then
            count=$(busybox grep -c '^\[WifiDeviceConfig_' "$file") || exit 1
        fi
        busybox cat >>"$file" <<CONFIG
[WifiDeviceConfig_$((count+1))] {
    <WifiDeviceConfig>
    version=-1
    instanceId=0
    uid=1000
    bssid=02:6d:73:68:00:10
    userSelectBssid=
    ssid=Darwinmony
    HexSsid=44617277696e6d6f6e79
    hiddenSSID=0
    keyMgmt=NONE
    isAllowAutoConnect=1
    preSharedKey=
    wepTxKeyIndex=0
    </WifiDeviceConfig>

}
CONFIG
    fi
    busybox touch /root/.darwin-wifi
fi
