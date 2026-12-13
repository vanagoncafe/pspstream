package ro.pspstream.app;

import java.io.DataInputStream;
import java.io.IOException;

/**
 * Second way to run the virtual gamepad, for devices where Shizuku cannot
 * start ShellService: Shizuku starts this class directly with app_process
 * (adb shell rights). It prints "ok" (or the error), then reads 5-byte
 * gamepad reports from its input until the app closes it.
 */
public final class PadDaemon {

    private PadDaemon() {}

    public static void main(String[] args) {
        PadDevice pad = new PadDevice();
        String r = pad.create();
        System.out.println(r);
        System.out.flush();
        if (!"ok".equals(r)) System.exit(1);
        byte[] report = new byte[PadMapper.neutral().length];
        DataInputStream in = new DataInputStream(System.in);
        try {
            while (true) {
                in.readFully(report);
                pad.input(report);
            }
        } catch (IOException e) {
            // the app closed the pipe or went away
        }
        pad.destroy();
        System.exit(0);
    }
}
