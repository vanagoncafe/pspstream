package ro.pspstream.app;

import android.content.ComponentName;
import android.content.Context;
import android.content.ServiceConnection;
import android.content.pm.PackageManager;
import android.os.IBinder;
import android.os.Parcel;
import android.os.SystemClock;

import rikka.shizuku.Shizuku;

/** Talks to ShellService, which Shizuku runs with "adb shell" rights. */
final class Shell {

    /** Raise when ShellService changes, so Shizuku restarts it. */
    private static final int SERVICE_VERSION = 11;

    private static volatile IBinder binder;
    private static volatile long bindStarted;
    /** When we began waiting for ShellService (0 = connected or not asked yet). */
    private static volatile long waitingSince;
    private static volatile String lastError;

    private static final ServiceConnection CONNECTION = new ServiceConnection() {
        @Override
        public void onServiceConnected(ComponentName name, IBinder service) {
            binder = (service != null && service.pingBinder()) ? service : null;
            bindStarted = 0;
            if (binder != null) waitingSince = 0;
            else lastError = "Shizuku a dat un ajutor care nu răspunde";
        }

        @Override
        public void onServiceDisconnected(ComponentName name) {
            binder = null;
            bindStarted = 0;
        }
    };

    private Shell() {}

    private static Shizuku.UserServiceArgs args(Context c) {
        return new Shizuku.UserServiceArgs(new ComponentName(c.getPackageName(), ShellService.class.getName()))
                .daemon(false)
                .processNameSuffix("shell")
                .debuggable(false)
                .version(SERVICE_VERSION);
    }

    static boolean shizukuRunning() {
        try {
            return Shizuku.pingBinder();
        } catch (Throwable t) {
            return false;
        }
    }

    static boolean hasPermission() {
        try {
            return Shizuku.pingBinder() && !Shizuku.isPreV11()
                    && Shizuku.checkSelfPermission() == PackageManager.PERMISSION_GRANTED;
        } catch (Throwable t) {
            return false;
        }
    }

    /** Starts ShellService if possible. Safe to call often. */
    static void ensureBound(Context c) {
        if (isBound() || !hasPermission()) return;
        long now = SystemClock.uptimeMillis();
        if (bindStarted != 0 && now - bindStarted < 15000) return;   // slow tablets need time
        bindStarted = now;
        if (waitingSince == 0) waitingSince = now;
        try {
            Shizuku.bindUserService(args(c.getApplicationContext()), CONNECTION);
        } catch (Throwable t) {
            bindStarted = 0;
            lastError = t.toString();
        }
    }

    /** How long we have been waiting for ShellService, in ms (0 if not waiting). */
    static long waitingMs() {
        long w = waitingSince;
        return w == 0 || isBound() ? 0 : SystemClock.uptimeMillis() - w;
    }

    static String lastError() {
        String e = lastError;
        return e == null ? "fără răspuns" : e;
    }

    /** "v13, uid 2000" - which Shizuku and with which rights, for troubleshooting. */
    static String describe() {
        try {
            return "v" + Shizuku.getVersion() + ", uid " + Shizuku.getUid();
        } catch (Throwable t) {
            return "?";
        }
    }

    static boolean isBound() {
        IBinder b = binder;
        return b != null && b.isBinderAlive();
    }

    /** Blocking call; do not use on the main thread. */
    static String call(int code) {
        IBinder b = binder;
        if (b == null) return "Shizuku nu este conectat";
        Parcel data = Parcel.obtain();
        Parcel reply = Parcel.obtain();
        try {
            b.transact(code, data, reply, 0);
            String s = reply.readString();
            return s == null ? "" : s;
        } catch (Exception e) {
            return "eroare: " + e.getMessage();
        } finally {
            data.recycle();
            reply.recycle();
        }
    }

    /** Fire-and-forget call used for gamepad reports. */
    static boolean send(int code, byte[] payload) {
        IBinder b = binder;
        if (b == null) return false;
        Parcel data = Parcel.obtain();
        try {
            data.writeByteArray(payload);
            return b.transact(code, data, null, IBinder.FLAG_ONEWAY);
        } catch (Exception e) {
            return false;
        } finally {
            data.recycle();
        }
    }
}
