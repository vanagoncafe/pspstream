package ro.pspstream.app;

import android.os.Binder;
import android.os.Parcel;
import android.os.RemoteException;
import android.system.Os;
import android.system.OsConstants;

import java.io.ByteArrayOutputStream;
import java.io.FileDescriptor;
import java.io.InputStream;

/**
 * Runs in a separate process started by Shizuku, with the same rights as
 * "adb shell". From there it can create a virtual gamepad (/dev/uhid) and
 * change the screen size with "wm size".
 */
public class ShellService extends Binder {

    static final int TX_CREATE_PAD = 1;
    static final int TX_PAD_INPUT = 2;     // one-way, carries a 5-byte report
    static final int TX_DESTROY_PAD = 3;
    static final int TX_SCREEN_16_9 = 4;
    static final int TX_SCREEN_RESET = 5;
    static final int TX_SCREEN_INFO = 6;

    /** Shizuku asks user services to quit with AIDL method id 16777114. */
    private static final int TX_SHIZUKU_DESTROY_ID = 16777114;

    private FileDescriptor uhid;

    public ShellService() {
    }

    @Override
    protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) throws RemoteException {
        if (code == TX_SHIZUKU_DESTROY_ID || code == TX_SHIZUKU_DESTROY_ID + 1) {
            destroyPad();
            System.exit(0);
            return true;
        }
        switch (code) {
            case TX_CREATE_PAD:
                answer(reply, createPad());
                return true;
            case TX_PAD_INPUT:
                padInput(data.createByteArray());
                return true;
            case TX_DESTROY_PAD:
                destroyPad();
                answer(reply, "ok");
                return true;
            case TX_SCREEN_16_9:
                answer(reply, screen169());
                return true;
            case TX_SCREEN_RESET:
                answer(reply, run("wm", "size", "reset"));
                return true;
            case TX_SCREEN_INFO:
                answer(reply, run("wm", "size"));
                return true;
            default:
                return super.onTransact(code, data, reply, flags);
        }
    }

    private static void answer(Parcel reply, String s) {
        if (reply != null) reply.writeString(s);
    }

    // ---------------------------------------------------------------- gamepad

    private synchronized String createPad() {
        if (uhid != null) return "ok";
        FileDescriptor fd = null;
        try {
            fd = Os.open("/dev/uhid", OsConstants.O_RDWR | OsConstants.O_CLOEXEC, 0);
            byte[] create = Uhid.create2("PSP Stream Gamepad", Uhid.GAMEPAD_DESCRIPTOR);
            Os.write(fd, create, 0, create.length);
            uhid = fd;
            startReader(fd);
            byte[] neutral = Uhid.input2(PadMapper.neutral());
            Os.write(fd, neutral, 0, neutral.length);
            return "ok";
        } catch (Exception e) {
            if (fd != null && uhid == null) {
                try {
                    Os.close(fd);
                } catch (Exception ignored) {
                }
            }
            return "eroare la gamepad: " + e.getMessage();
        }
    }

    private synchronized void padInput(byte[] report) {
        if (uhid == null || report == null) return;
        try {
            byte[] ev = Uhid.input2(report);
            Os.write(uhid, ev, 0, ev.length);
        } catch (Exception ignored) {
        }
    }

    private synchronized void destroyPad() {
        if (uhid == null) return;
        try {
            byte[] ev = Uhid.destroy();
            Os.write(uhid, ev, 0, ev.length);
        } catch (Exception ignored) {
        }
        try {
            Os.close(uhid);
        } catch (Exception ignored) {
        }
        uhid = null;
    }

    /** The kernel sends us small events (start, open, close); read and drop them. */
    private static void startReader(final FileDescriptor fd) {
        Thread t = new Thread(() -> {
            byte[] buf = new byte[4380];
            while (true) {
                try {
                    if (Os.read(fd, buf, 0, buf.length) <= 0) break;
                } catch (Exception e) {
                    break;
                }
            }
        }, "uhid-reader");
        t.setDaemon(true);
        t.start();
    }

    // ---------------------------------------------------------------- screen

    private String screen169() {
        String info = run("wm", "size");
        int[] phys = parseSize(info, "Physical size:");
        if (phys == null) return "nu am putut citi marimea ecranului: " + info;
        int shortSide = Math.min(phys[0], phys[1]);
        int longSide = Math.max(phys[0], phys[1]);
        // phones are longer than 16:9 (cut the long side); tablets are wider
        // (16:10, 4:3: cut the short side)
        int newShort = shortSide;
        int newLong = (shortSide * 16 / 9) & ~1;
        if (newLong > longSide) {
            newLong = longSide;
            newShort = (longSide * 9 / 16) & ~1;
        }
        if (newLong == longSide && newShort == shortSide) return "ecranul este deja 16:9";
        String size = phys[0] < phys[1] ? newShort + "x" + newLong : newLong + "x" + newShort;
        String out = run("wm", "size", size);
        return out.isEmpty() ? "ok " + size : out;
    }

    static int[] parseSize(String text, String label) {
        for (String line : text.split("\n")) {
            line = line.trim();
            if (!line.startsWith(label)) continue;
            String v = line.substring(label.length()).trim();
            int x = v.indexOf('x');
            if (x <= 0) return null;
            try {
                return new int[] {Integer.parseInt(v.substring(0, x).trim()),
                        Integer.parseInt(v.substring(x + 1).trim())};
            } catch (NumberFormatException e) {
                return null;
            }
        }
        return null;
    }

    private static String run(String... cmd) {
        String[] full = cmd.clone();
        full[0] = "/system/bin/" + cmd[0];
        try {
            Process p = new ProcessBuilder(full).redirectErrorStream(true).start();
            ByteArrayOutputStream out = new ByteArrayOutputStream();
            InputStream in = p.getInputStream();
            byte[] buf = new byte[1024];
            int n;
            while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
            p.waitFor();
            return out.toString("UTF-8").trim();
        } catch (Exception e) {
            return "eroare: " + e.getMessage();
        }
    }
}
