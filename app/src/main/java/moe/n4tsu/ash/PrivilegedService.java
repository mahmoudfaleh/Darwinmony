package moe.n4tsu.ash;

import android.content.Context;
import android.net.wifi.ScanResult;
import android.net.wifi.WifiConfiguration;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.os.Bundle;
import android.os.IBinder;
import android.system.Os;
import android.util.Log;
import droidmony.WifiScan;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicInteger;

/** Shizuku UserService running inside Shizuku's privileged process (shell UID 2000 or root UID 0). */
@SuppressWarnings({"deprecation", "unchecked"})
public class PrivilegedService extends IPrivilegedService.Stub {
  private static final String TAG = "msh.shizuku";
  protected final Context context;

  public PrivilegedService() {
    this.context = null;
  }

  public PrivilegedService(Context context) {
    this.context = context;
  }

  @Override public void destroy() { System.exit(0); }
  @Override public void exit() { System.exit(0); }
  @Override public int uid() { return Os.getuid(); }

  private boolean isShell() { return Os.getuid() == 2000; }

  private Context opContext() {
    Context base = this.context;
    if (base == null) {
      try {
        Class<?> at = Class.forName("android.app.ActivityThread");
        base = (Context) at.getMethod("currentApplication").invoke(null);
      } catch (Throwable t) {
        Log.w(TAG, "currentApplication: " + t);
      }
    }
    if (base == null) return null;
    // Only map UID 2000 -> com.android.shell. UID 0 (root) does NOT own "android" (UID 1000) and uses cmd wifi / IWifiManager("root").
    if (isShell()) {
      try {
        return base.createPackageContext("com.android.shell", 0);
      } catch (Throwable t) {
        Log.w(TAG, "createPackageContext(com.android.shell): " + t);
      }
    }
    return base;
  }

  private WifiManager wifi() {
    Context ctx = opContext();
    return ctx == null ? null : ctx.getSystemService(WifiManager.class);
  }

  private static String runCmd(String... args) {
    Process p = null;
    try {
      ProcessBuilder pb = new ProcessBuilder(args);
      pb.redirectErrorStream(true);
      p = pb.start();
      ByteArrayOutputStream out = new ByteArrayOutputStream();
      byte[] buf = new byte[4096];
      try (InputStream in = p.getInputStream()) {
        int n;
        while ((n = in.read(buf)) >= 0) {
          out.write(buf, 0, n);
          if (out.size() >= 65536) break;
        }
      }
      p.waitFor(5, TimeUnit.SECONDS);
      return out.toString(StandardCharsets.UTF_8.name());
    } catch (Throwable t) {
      Log.w(TAG, "runCmd: " + t);
      return null;
    } finally {
      if (p != null) p.destroy();
    }
  }

  private static int runCmdExit(String... args) {
    Process p = null;
    try {
      ProcessBuilder pb = new ProcessBuilder(args);
      pb.redirectErrorStream(true);
      p = pb.start();
      ByteArrayOutputStream out = new ByteArrayOutputStream();
      try (InputStream in = p.getInputStream()) {
        byte[] buf = new byte[1024];
        int n;
        while ((n = in.read(buf)) >= 0) {
          if (out.size() < 2048) out.write(buf, 0, Math.min(n, 2048 - out.size()));
        }
      }
      if (!p.waitFor(10, TimeUnit.SECONDS)) {
        p.destroyForcibly();
        Log.w(TAG, "runCmdExit timeout: " + (args.length > 2 ? args[2] : ""));
        return -1;
      }
      int code = p.exitValue();
      if (code != 0) {
        Log.w(TAG, "runCmdExit(" + code + "): " + out.toString(StandardCharsets.UTF_8.name()).trim());
      }
      return code;
    } catch (Throwable t) {
      Log.w(TAG, "runCmdExit: " + t);
      return -1;
    } finally {
      if (p != null) p.destroy();
    }
  }

  private static String quote(String s) {
    return "\"" + s + "\"";
  }

  private static String stripQuotes(String s) {
    if (s != null && s.length() >= 2 && s.startsWith("\"") && s.endsWith("\"")) {
      return s.substring(1, s.length() - 1);
    }
    return s == null ? "" : s;
  }

  private int invokeConnect(WifiManager wm, Class<?> argType, Object arg) {
    try {
      Class<?> listenerCls = Class.forName("android.net.wifi.WifiManager$ActionListener");
      Method connect = wm.getClass().getMethod("connect", argType, listenerCls);
      CountDownLatch latch = new CountDownLatch(1);
      AtomicInteger res = new AtomicInteger(-1);
      Object listener = Proxy.newProxyInstance(
          listenerCls.getClassLoader(),
          new Class<?>[]{listenerCls},
          (proxy, method, args) -> {
            String name = method.getName();
            if ("onSuccess".equals(name)) {
              res.set(0);
              latch.countDown();
            } else if ("onFailure".equals(name)) {
              res.set(-1);
              latch.countDown();
            }
            return null;
          });
      connect.invoke(wm, arg, listener);
      if (!latch.await(3, TimeUnit.SECONDS)) return -1;
      return res.get();
    } catch (Throwable t) {
      Log.w(TAG, "WifiManager.connect: " + t);
      return -2;
    }
  }

  private static Object getIWifiManager() {
    try {
      Class<?> sm = Class.forName("android.os.ServiceManager");
      IBinder b = (IBinder) sm.getMethod("getService", String.class).invoke(null, "wifi");
      if (b == null) return null;
      Class<?> stub = Class.forName("android.net.wifi.IWifiManager$Stub");
      return stub.getMethod("asInterface", IBinder.class).invoke(null, b);
    } catch (Throwable t) {
      Log.w(TAG, "getIWifiManager: " + t);
      return null;
    }
  }

  private static List<WifiConfiguration> getConfigsFromIWifiManager(Object iwifi, String pkg) {
    if (iwifi == null) return null;
    for (String name : new String[]{"getPrivilegedConfiguredNetworks", "getConfiguredNetworks"}) {
      for (Method m : iwifi.getClass().getMethods()) {
        if (!name.equals(m.getName())) continue;
        Class<?>[] pt = m.getParameterTypes();
        try {
          Object slice = null;
          if (pt.length == 2 && pt[0] == String.class && pt[1] == String.class) {
            slice = m.invoke(iwifi, pkg, null);
          } else if (pt.length == 3 && pt[0] == String.class && pt[1] == String.class && pt[2] == Bundle.class) {
            slice = m.invoke(iwifi, pkg, null, new Bundle());
          } else if (pt.length == 1 && pt[0] == String.class) {
            slice = m.invoke(iwifi, pkg);
          }
          if (slice != null) {
            Object list = slice.getClass().getMethod("getList").invoke(slice);
            if (list instanceof List<?> l && !l.isEmpty()) return (List<WifiConfiguration>) l;
          }
        } catch (Throwable t) {
          Log.w(TAG, name + "(" + pkg + "): " + t);
        }
      }
    }
    return null;
  }

  @Override public boolean isWifiEnabled() {
    try {
      WifiManager wm = wifi();
      if (wm != null) return wm.isWifiEnabled();
    } catch (Throwable t) {
      Log.w(TAG, "isWifiEnabled: " + t);
    }
    String out = runCmd("/system/bin/cmd", "wifi", "status");
    return out != null && out.contains("Wifi is enabled");
  }

  @Override public boolean startWifiScan() {
    if (!isWifiEnabled()) return false;
    if (isShell()) {
      try {
        WifiManager wm = wifi();
        if (wm != null && wm.startScan()) return true;
      } catch (Throwable t) {
        Log.w(TAG, "startScan: " + t);
      }
    }
    return runCmdExit("/system/bin/cmd", "wifi", "start-scan") == 0;
  }

  @Override public Bundle getWifiScanResults() {
    Bundle b = new Bundle();
    if (!isWifiEnabled()) return b;
    if (isShell()) {
      try {
        WifiManager wm = wifi();
        if (wm != null) {
          List<ScanResult> res = wm.getScanResults();
          if (res != null && !res.isEmpty()) {
            b.putParcelableArrayList("list", new ArrayList<>(res));
            return b;
          }
        }
      } catch (Throwable t) {
        Log.w(TAG, "getScanResults: " + t);
      }
    }
    String out = runCmd("/system/bin/cmd", "wifi", "list-scan-results");
    if (out != null && !out.isEmpty()) b.putString("cmd", out);
    return b;
  }

  @Override public String getConnectedWifi() {
    if (!isWifiEnabled()) return "";
    if (isShell()) {
      try {
        WifiManager wm = wifi();
        if (wm != null) {
          WifiInfo i = wm.getConnectionInfo();
          if (i != null && i.getNetworkId() != -1 && i.getFrequency() > 0) {
            String s = i.getSSID();
            if (s != null && s.startsWith("\"") && s.length() > 2) {
              String ssid = s.substring(1, s.length() - 1).replace('\n', ' ');
              if (!ssid.isEmpty() && !"<unknown ssid>".equalsIgnoreCase(ssid)) {
                String bssid = i.getBSSID();
                if (bssid == null || !WifiScan.INSTANCE.validBssid(bssid)) bssid = "02:00:00:00:00:00";
                return "ssid=" + ssid
                    + "\nbssid=" + bssid
                    + "\nrssi=" + i.getRssi()
                    + "\nfreq=" + i.getFrequency()
                    + "\nspeed=" + i.getLinkSpeed()
                    + "\nsecurity=" + i.getCurrentSecurityType()
                    + "\nstandard=" + i.getWifiStandard()
                    + "\n";
              }
            }
          }
        }
      } catch (Throwable t) {
        Log.w(TAG, "getConnectedWifi(wm): " + t);
      }
    }
    String out = runCmd("/system/bin/cmd", "wifi", "status");
    return out == null ? "" : WifiScan.INSTANCE.parseCmdStatus(out);
  }

  private WifiConfiguration findSaved(List<WifiConfiguration> configs, String ssid, String bssid) {
    if (configs == null || configs.isEmpty()) return null;
    WifiConfiguration best = null;
    boolean wantBssid = bssid != null && !bssid.isEmpty();
    for (WifiConfiguration cfg : configs) {
      if (cfg == null || cfg.networkId < 0) continue;
      if (!ssid.equals(stripQuotes(cfg.SSID))) continue;
      if (wantBssid && cfg.BSSID != null && bssid.equalsIgnoreCase(cfg.BSSID)) return cfg;
      if (best == null) best = cfg;
    }
    return best;
  }

  private int connectConfigByCmd(WifiConfiguration cfg, String ssid, String bssid) {
    String psk = stripQuotes(cfg.preSharedKey);
    boolean hasPsk = !psk.isEmpty() && !"*".equals(psk) && !WifiScan.INSTANCE.isRawHexPsk(psk);
    boolean isSae = cfg.allowedKeyManagement != null && cfg.allowedKeyManagement.get(8);
    boolean isOwe = cfg.allowedKeyManagement != null && cfg.allowedKeyManagement.get(9);
    boolean isOpen = cfg.allowedKeyManagement != null && cfg.allowedKeyManagement.get(0) && !hasPsk;
    int sec = isSae ? 4 : isOwe ? 6 : isOpen ? 0 : 2;
    if ((sec == 2 || sec == 4) && !hasPsk) return -1;
    return runConnectCmd(ssid, bssid, sec, hasPsk ? psk : "");
  }

  @Override public int connectSavedWifi(String ssid, String bssid) {
    if (ssid == null || ssid.isEmpty() || !isWifiEnabled()) return -1;
    if (isShell()) {
      try {
        WifiManager wm = wifi();
        if (wm != null) {
          WifiConfiguration best = findSaved(wm.getConfiguredNetworks(), ssid, bssid);
          if (best != null && invokeConnect(wm, int.class, best.networkId) == 0) return 0;
        }
      } catch (Throwable t) {
        Log.w(TAG, "connectSavedWifi(shell): " + t);
      }
    }
    // Root (UID 0) or fallback path: query IWifiManager with "root", try enableNetwork/reconnect or saved credentials via cmd wifi.
    try {
      Object iwifi = getIWifiManager();
      String pkg = isShell() ? "com.android.shell" : "root";
      WifiConfiguration best = findSaved(getConfigsFromIWifiManager(iwifi, pkg), ssid, bssid);
      if (best != null) {
        WifiManager wm = wifi();
        if (wm != null && invokeConnect(wm, int.class, best.networkId) == 0) return 0;
        if (iwifi != null) {
          try {
            Method en = iwifi.getClass().getMethod("enableNetwork", int.class, boolean.class, String.class);
            if (Boolean.TRUE.equals(en.invoke(iwifi, best.networkId, true, pkg))) {
              try { iwifi.getClass().getMethod("reconnect", String.class).invoke(iwifi, pkg); } catch (Throwable ignored) { }
              return 0;
            }
          } catch (Throwable t) {
            Log.w(TAG, "iwifi.enableNetwork: " + t);
          }
        }
        return connectConfigByCmd(best, ssid, bssid);
      }
    } catch (Throwable t) {
      Log.w(TAG, "connectSavedWifi(iwifi): " + t);
    }
    return -1;
  }

  private int runConnectCmd(String ssid, String bssid, int sec, String pass) {
    String kind = WifiScan.INSTANCE.cmdSecArg(sec);
    ArrayList<String> cmd = new ArrayList<>();
    cmd.add("/system/bin/cmd");
    cmd.add("wifi");
    cmd.add("connect-network");
    cmd.add(ssid);
    cmd.add(kind);
    if (sec != 0 && sec != 6) cmd.add(pass);
    if (bssid != null && WifiScan.INSTANCE.validBssid(bssid) && !WifiScan.INSTANCE.isSyntheticBssid(bssid)) {
      cmd.add("-b");
      cmd.add(bssid.toLowerCase(Locale.ROOT));
    }
    return runCmdExit(cmd.toArray(new String[0])) == 0 ? 0 : -1;
  }

  @Override public int connectWifi(String ssid, String bssid, int sec, String pass) {
    if (ssid == null || ssid.isEmpty() || !isWifiEnabled()) return -1;
    String p = pass == null ? "" : pass;
    if (!WifiScan.INSTANCE.validSecret(sec, p)) return -1;
    boolean rawHex = WifiScan.INSTANCE.isRawHexPsk(p);
    if (isShell() || rawHex) {
      try {
        WifiManager wm = wifi();
        if (wm != null) {
          WifiConfiguration cfg = new WifiConfiguration();
          cfg.SSID = quote(ssid);
          if (bssid != null && WifiScan.INSTANCE.validBssid(bssid) && !WifiScan.INSTANCE.isSyntheticBssid(bssid)) {
            cfg.BSSID = bssid.toLowerCase(Locale.ROOT);
          }
          int secType = switch (sec) {
            case 0 -> 0; // SECURITY_TYPE_OPEN
            case 1 -> 1; // SECURITY_TYPE_WEP
            case 4 -> 4; // SECURITY_TYPE_SAE
            case 6 -> 6; // SECURITY_TYPE_OWE
            default -> 2; // SECURITY_TYPE_PSK
          };
          try {
            Method sp = cfg.getClass().getMethod("setSecurityParams", int.class);
            sp.invoke(cfg, secType);
          } catch (Throwable t) {
            Log.w(TAG, "setSecurityParams: " + t);
          }
          if (sec == 2) {
            cfg.preSharedKey = rawHex ? p : quote(p);
          } else if (sec == 4) {
            cfg.preSharedKey = quote(p);
          } else if (sec == 1) {
            cfg.wepKeys[0] = rawHex ? p : quote(p);
            cfg.wepTxKeyIndex = 0;
          }
          int r = invokeConnect(wm, WifiConfiguration.class, cfg);
          if (r == 0) return 0;
          if (r == -1 && rawHex) return -1;
        }
      } catch (Throwable t) {
        Log.w(TAG, "connectWifi: " + t);
      }
    }
    if (rawHex) return -1;
    return runConnectCmd(ssid, bssid, sec, p);
  }
}
