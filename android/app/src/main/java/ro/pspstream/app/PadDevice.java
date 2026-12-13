package ro.pspstream.app;

import android.system.Os;
import android.system.OsConstants;

import java.io.FileDescriptor;

/**
 * The virtual gamepad: a HID device made through /dev/uhid. Needs "adb shell"
 * rights, so it lives in a helper process (ShellService or PadDaemon).
 */
final class PadDevice {

    private FileDescriptor uhid;

    synchronized String create() {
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

    synchronized void input(byte[] report) {
        if (uhid == null || report == null) return;
        try {
            byte[] ev = Uhid.input2(report);
            Os.write(uhid, ev, 0, ev.length);
        } catch (Exception ignored) {
        }
    }

    synchronized void destroy() {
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
}
