package org.qtproject.example.ThatDoIt;

import android.Manifest;
import android.app.Activity;
import android.content.Context;
import android.content.pm.PackageManager;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.wifi.WifiInfo;
import android.net.wifi.WifiManager;
import android.os.Build;
import java.util.ArrayList;

public final class WifiSsid {
    private static long lastPermissionRequestMs = 0L;
    private static final int PERMISSION_REQUEST_CODE = 0x5753;

    private WifiSsid() {}

    public static String getSsid(final Activity activity, final boolean requestPermission) {
        try {
            if (activity == null)
                return "";
            final Context context = activity.getApplicationContext();
            final ConnectivityManager connectivity = (ConnectivityManager)
                context.getSystemService(Context.CONNECTIVITY_SERVICE);
            NetworkCapabilities capabilities = null;
            if (connectivity != null) {
                final Network activeNetwork = connectivity.getActiveNetwork();
                capabilities = activeNetwork != null
                    ? connectivity.getNetworkCapabilities(activeNetwork) : null;
                if (capabilities == null || !capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI))
                    return "";
            }

            WifiInfo info = null;
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q && capabilities != null) {
                final Object transportInfo = capabilities.getTransportInfo();
                if (transportInfo instanceof WifiInfo)
                    info = (WifiInfo) transportInfo;
            }

            final boolean locationMissing = Build.VERSION.SDK_INT >= Build.VERSION_CODES.O_MR1
                && activity.checkSelfPermission(Manifest.permission.ACCESS_FINE_LOCATION)
                    != PackageManager.PERMISSION_GRANTED;
            final ArrayList<String> missingPermissions = new ArrayList<>();
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
                    && activity.checkSelfPermission(Manifest.permission.NEARBY_WIFI_DEVICES)
                        != PackageManager.PERMISSION_GRANTED) {
                missingPermissions.add(Manifest.permission.NEARBY_WIFI_DEVICES);
            }
            if (locationMissing) {
                missingPermissions.add(Manifest.permission.ACCESS_FINE_LOCATION);
                missingPermissions.add(Manifest.permission.ACCESS_COARSE_LOCATION);
            }
            if (!missingPermissions.isEmpty() && requestPermission) {
                final long now = System.currentTimeMillis();
                if (now - lastPermissionRequestMs > 30000L) {
                    lastPermissionRequestMs = now;
                    activity.runOnUiThread(new Runnable() {
                        @Override
                        public void run() {
                            try {
                                activity.requestPermissions(
                                    missingPermissions.toArray(new String[0]), PERMISSION_REQUEST_CODE);
                            } catch (Throwable ignored) {
                            }
                        }
                    });
                }
            }
            if (locationMissing)
                return "";

            if (info == null) {
                final WifiManager wifi = (WifiManager) context.getSystemService(Context.WIFI_SERVICE);
                if (wifi != null)
                    info = wifi.getConnectionInfo();
            }
            if (info == null)
                return "";
            String ssid = info.getSSID();
            if (ssid == null || ssid.isEmpty())
                return "";
            if (ssid.length() >= 2 && ssid.startsWith("\"") && ssid.endsWith("\""))
                ssid = ssid.substring(1, ssid.length() - 1);
            if (ssid.isEmpty() || ssid.equals("<unknown ssid>") || ssid.equals("unknown ssid"))
                return "";
            return ssid;
        } catch (Throwable ignored) {
            return "";
        }
    }
}
