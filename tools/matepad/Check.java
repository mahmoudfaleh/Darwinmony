package org.darwinmony.probe;

import android.app.Activity;
import android.os.*;
import android.view.*;
import android.widget.*;
import android.content.*;

public class Check extends Activity implements SurfaceHolder.Callback {
    private static native int endpoint();
    private static native boolean visible();
    private boolean bound;
    private final Messenger reply=new Messenger(new Handler(Looper.getMainLooper(),message -> {
        String remote=message.getData().getString("result");
        result=(message.arg1!=android.os.Process.myPid()?"PASS":"FAIL")+" · separate guest process\n"+
            remote+"\n"+(visible()?"PASS":"FAIL")+" · host layer attached";
        return true;
    }));
    private final ServiceConnection service=new ServiceConnection(){
        public void onServiceConnected(ComponentName name,IBinder binder){
            Message request=Message.obtain();
            request.replyTo=reply;
            Bundle data=request.getData();
            try {
                for(String key:new String[]{"display","graphics","timeline"}){
                    int fd=endpoint();
                    if(fd<0){ result="FAIL · socket pair"; return; }
                    data.putParcelable(key,ParcelFileDescriptor.adoptFd(fd));
                }
                new Messenger(binder).send(request);
            } catch(RemoteException e){ result="FAIL · guest connection"; }
            finally {
                for(String key:data.keySet()){
                    ParcelFileDescriptor fd=data.getParcelable(key);
                    try {fd.close();}catch(java.io.IOException ignored){}
                }
            }
        }
        public void onServiceDisconnected(ComponentName name){ result="FAIL · guest disconnected"; }
    };
    private static native void attach(Surface surface,int width,int height);
    private static boolean started;
    private static volatile String result="Waiting for surface…";
    private TextView report;
    private static final String title="Malemony · Shader layouts 7\n";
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
        hint.setText("Look for a cyan checkerboard triangle and a pink triangle with vertical stripes on navy. Keep this screen open.");
        panel.addView(hint);
        SurfaceView preview=new SurfaceView(this);
        panel.addView(preview,-1,(int)(160*getResources().getDisplayMetrics().density));
        ScrollView scroll=new ScrollView(this);
        scroll.addView(report);
        panel.addView(scroll,new LinearLayout.LayoutParams(-1,0,1));
        setContentView(panel);
        try {
            System.loadLibrary("screen_test");
            preview.getHolder().addCallback(this);
        } catch(LinkageError e){ result="Native library load failed: "+e.getMessage(); }
        refresh.run();
    }
    public void surfaceCreated(SurfaceHolder holder){}
    public void surfaceChanged(SurfaceHolder holder,int format,int w,int h){
        attach(holder.getSurface(),w,h);
        if(started)return;
        started=true;
        result="Sending draw commands to the host…";
        bound=bindService(new Intent(this,Guest.class),service,BIND_AUTO_CREATE);
        if(!bound)result="FAIL · could not start guest";
    }
    public void surfaceDestroyed(SurfaceHolder holder){ attach(null,0,0); }
    protected void onDestroy(){ if(bound)unbindService(service); report.removeCallbacks(refresh); super.onDestroy(); }
}
