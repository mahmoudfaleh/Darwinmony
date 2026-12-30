package org.darwinmony.probe;

import android.app.Activity;
import android.os.Bundle;
import android.view.*;
import android.widget.*;
import android.content.*;

public class Check extends Activity implements SurfaceHolder.Callback {
    private static native String probe();
    private static native void attach(Surface surface,int width,int height);
    private static boolean started;
    private static volatile String result="Waiting for surface…";
    private TextView report;
    private static final String title="Malemony · Composer test 3\n";
    private final Runnable refresh=new Runnable(){
        public void run(){
            report.setText(title+result);
            if(result.endsWith("…")) report.postDelayed(this,500);
        }
    };

    public void onCreate(Bundle state) {
        super.onCreate(state);
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(32,32,32,32);
        report = new TextView(this);
        report.setTextSize(16);
        report.setTextIsSelectable(true);
        Button copy = new Button(this);
        copy.setText("Copy Malemony report");
        copy.setOnClickListener(v -> {
            getSystemService(ClipboardManager.class).setPrimaryClip(
                ClipData.newPlainText("Malemony",report.getText()));
            Toast.makeText(this,"Report copied",Toast.LENGTH_SHORT).show();
        });
        panel.addView(copy);
        TextView hint=new TextView(this);
        hint.setText("A magenta rectangle should appear below. Keep this screen open.");
        panel.addView(hint);
        SurfaceView preview=new SurfaceView(this);
        panel.addView(preview,-1,(int)(160*getResources().getDisplayMetrics().density));
        ScrollView scroll=new ScrollView(this);
        scroll.addView(report);
        panel.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        setContentView(panel);
        try {
            System.loadLibrary("probe");
            preview.getHolder().addCallback(this);
        } catch(LinkageError e){ result="Native library load failed: "+e.getMessage(); }
        refresh.run();
    }
    public void surfaceCreated(SurfaceHolder holder){}
    public void surfaceChanged(SurfaceHolder holder,int format,int w,int h){
        attach(holder.getSurface(),w,h);
        if(started)return;
        started=true;
        result="Testing shared Vulkan image and release fences…";
        new Thread(() -> {
            try { result=probe(); }
            catch(LinkageError e){ result="Native test failed: "+e.getMessage(); }
        }).start();
    }
    public void surfaceDestroyed(SurfaceHolder holder){ attach(null,0,0); }
    protected void onDestroy(){ report.removeCallbacks(refresh); super.onDestroy(); }
}
