package moe.n4tsu.ash;

import android.os.Bundle;

interface IPrivilegedService {
    void destroy() = 16777114;
    void exit() = 1;
    int uid() = 2;
    boolean isWifiEnabled() = 3;
    boolean startWifiScan() = 4;
    Bundle getWifiScanResults() = 5;
    int connectSavedWifi(String ssid, String bssid) = 6;
    int connectWifi(String ssid, String bssid, int sec, String pass) = 7;
    String getConnectedWifi() = 8;
}
