package org.darwinmony.probe;

import android.app.Service;
import android.content.Intent;
import android.os.*;

public class Guest extends Service {
    private static native String run(int display,int graphics,int timeline);
    private static int take(Bundle data,String name){
        ParcelFileDescriptor fd=data.getParcelable(name);
        return fd.detachFd();
    }
    private final Messenger channel=new Messenger(new Handler(Looper.getMainLooper(),message -> {
        final Bundle data=message.getData();
        final Messenger client=message.replyTo;
        new Thread(() -> {
            String result;
            try {
                System.loadLibrary("guest");
                result=run(take(data,"display"),take(data,"graphics"),take(data,"timeline"));
            } catch(LinkageError | RuntimeException e){ result="FAIL · "+e.getMessage(); }
            Message reply=Message.obtain();
            reply.arg1=android.os.Process.myPid();
            reply.getData().putString("result",result);
            try { client.send(reply); } catch(RemoteException ignored){}
        }).start();
        return true;
    }));
    public IBinder onBind(Intent intent){return channel.getBinder();}
}
