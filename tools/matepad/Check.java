package org.darwinmony.probe;

import android.app.*;
import android.os.*;
import android.widget.*;
import android.content.*;
import java.io.File;

public class Check extends Activity {
    private static native String probe();

    public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(36,48,36,36);
        TextView report = new TextView(this);
        report.setTextSize(17);
        report.setTextIsSelectable(true);
        Button copy = new Button(this);
        copy.setText("Copy report");
        copy.setOnClickListener(v -> {
            getSystemService(ClipboardManager.class).setPrimaryClip(
                ClipData.newPlainText("GPU check",report.getText()));
            Toast.makeText(this,"Report copied",Toast.LENGTH_SHORT).show();
        });
        panel.addView(copy);
        panel.addView(report);
        ScrollView scroll = new ScrollView(this);
        scroll.addView(panel);
        setContentView(scroll);
        String info = "MatePad GPU Check v2  /  Android host\n" + Build.MODEL +
            " · API " + Build.VERSION.SDK_INT + " · " + Build.SUPPORTED_ABIS[0] +
            "\nKernel " + System.getProperty("os.version") + "\n";
        if (Build.VERSION.SDK_INT >= 31) info += "SoC " + Build.SOC_MODEL + "\n";
        else info += "Below Droidmony minimum API 31\n";
        for (String name : new String[]{"mali0","kgsl-3d0","hvgr","hvgr0","dri/renderD128"}) {
            File f = new File("/dev/"+name);
            info += name + (f.canRead() && f.canWrite() ? " R/W" :
                f.exists() ? " restricted" : " hidden or absent") + "\n";
        }
        final String header = info + "\nGuest driver unverified\n\n";
        report.setText(header+"Checking Vulkan…");
        new Thread(() -> {
            String result;
            try {
                System.loadLibrary("probe");
                result = probe();
            } catch (LinkageError e) { result = "Unable to load Vulkan probe"; }
            final String text = header + result;
            runOnUiThread(() -> report.setText(text));
        }).start();
    }
}
