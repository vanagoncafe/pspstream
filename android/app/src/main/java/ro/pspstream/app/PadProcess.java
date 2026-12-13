package ro.pspstream.app;

import android.content.Context;

import java.io.BufferedReader;
import java.io.InputStream;
import java.io.InputStreamReader;
import java.io.OutputStream;
import java.lang.reflect.InvocationTargetException;
import java.lang.reflect.Method;

import rikka.shizuku.Shizuku;

/**
 * App side of PadDaemon: asks Shizuku to run it as "adb shell" and sends it
 * gamepad reports through a pipe. No content providers or binder callbacks
 * involved, so it also works where Shizuku's user services do not start.
 */
final class PadProcess {

    private static Process process;
    private static OutputStream out;

    private PadProcess() {}

    static synchronized boolean running() {
        return process != null;
    }

    /** Starts the helper; "ok" or a short reason why not. Blocks up to ~10 s. */
    static synchronized String start(Context c) {
        if (process != null) return "ok";
        Process p = null;
        try {
            Method m = Shizuku.class.getDeclaredMethod("newProcess", String[].class, String[].class, String.class);
            m.setAccessible(true);
            String apk = c.getApplicationInfo().sourceDir;
            p = (Process) m.invoke(null, new String[] {"/system/bin/app_process",
                    "-Djava.class.path=" + apk, "/system/bin", PadDaemon.class.getName()}, null, null);
            String first = readLine(p.getInputStream(), 10000);
            if (!"ok".equals(first)) {
                String err = readLine(p.getErrorStream(), 1500);
                p.destroy();
                if (first == null) first = "nu a răspuns";
                return err == null ? first : first + " (" + err + ")";
            }
            process = p;
            out = p.getOutputStream();
            drain(p.getInputStream());
            drain(p.getErrorStream());
            return "ok";
        } catch (InvocationTargetException e) {
            if (p != null) p.destroy();
            return "Shizuku: " + e.getCause();
        } catch (Throwable t) {
            if (p != null) p.destroy();
            return t.toString();
        }
    }

    static synchronized boolean send(byte[] report) {
        if (out == null) return false;
        try {
            out.write(report);
            out.flush();
            return true;
        } catch (Exception e) {
            stop();
            return false;
        }
    }

    static synchronized void stop() {
        try {
            if (out != null) out.close();      // the helper removes the gamepad and exits
        } catch (Exception ignored) {
        }
        if (process != null) process.destroy();
        out = null;
        process = null;
    }

    /** First line of a stream, or null if none arrived within the time. */
    private static String readLine(InputStream in, long timeoutMs) throws InterruptedException {
        final String[] line = {null};
        Thread t = new Thread(() -> {
            try {
                line[0] = new BufferedReader(new InputStreamReader(in)).readLine();
            } catch (Exception ignored) {
            }
        }, "pad-read");
        t.setDaemon(true);
        t.start();
        t.join(timeoutMs);
        String s = line[0];
        return s == null ? null : (s.length() > 120 ? s.substring(0, 120) : s);
    }

    private static void drain(InputStream in) {
        Thread t = new Thread(() -> {
            byte[] buf = new byte[256];
            try {
                while (in.read(buf) >= 0) {
                    // nothing to do
                }
            } catch (Exception ignored) {
            }
        }, "pad-drain");
        t.setDaemon(true);
        t.start();
    }
}
