package ro.pspstream.app;

import java.io.IOException;
import java.net.DatagramPacket;
import java.net.DatagramSocket;
import java.net.InetSocketAddress;
import java.net.SocketTimeoutException;

/**
 * Receives the PSP's buttons over UDP (16 bytes): 'P', 2, buttons (uint32 LE),
 * X, Y, session token (8 bytes). Packets that the gate does not accept (wrong
 * sender or token) are dropped. If packets stop, it reports "nothing pressed"
 * so no button stays stuck.
 */
final class InputReceiver {

    interface Listener {
        void onPad(int buttons, int lx, int ly);
    }

    /** Says whether a packet (token at offset 8) comes from the paired PSP. */
    interface Gate {
        boolean accept(java.net.InetAddress from, byte[] buf, int tokenOffset);
    }

    private static final long SILENCE_MS = 500;

    private final int port;
    private final Listener listener;
    private final Gate gate;
    private volatile boolean running;
    private volatile DatagramSocket socket;

    /** Packets received during the last second. */
    volatile int packetsPerSecond;

    /** For the status screen: every UDP packet that arrived, valid or not. */
    volatile int totalPackets;
    volatile int rejectedPackets;
    volatile String lastSender;

    InputReceiver(int port, Listener listener, Gate gate) {
        this.port = port;
        this.listener = listener;
        this.gate = gate;
    }

    void start() throws IOException {
        DatagramSocket s = new DatagramSocket(null);
        s.setReuseAddress(true);
        s.bind(new InetSocketAddress(port));
        s.setSoTimeout(100);
        socket = s;
        running = true;
        Thread t = new Thread(this::loop, "psp-input");
        t.setDaemon(true);
        t.setPriority(Thread.MAX_PRIORITY);
        t.start();
    }

    void stop() {
        running = false;
        DatagramSocket s = socket;
        if (s != null) s.close();
    }

    private void loop() {
        byte[] buf = new byte[64];
        DatagramPacket p = new DatagramPacket(buf, buf.length);
        long last = 0, statStart = System.currentTimeMillis();
        int count = 0;
        boolean active = false;

        while (running) {
            long now;
            try {
                p.setLength(buf.length);
                socket.receive(p);
                now = System.currentTimeMillis();
                totalPackets++;
                lastSender = p.getAddress() != null ? p.getAddress().getHostAddress() : "?";
                if (p.getLength() >= 16 && buf[0] == 'P' && buf[1] == 2
                        && gate.accept(p.getAddress(), buf, 8)) {
                    int buttons = (buf[2] & 0xFF) | (buf[3] & 0xFF) << 8
                            | (buf[4] & 0xFF) << 16 | (buf[5] & 0xFF) << 24;
                    last = now;
                    active = true;
                    count++;
                    listener.onPad(buttons, buf[6] & 0xFF, buf[7] & 0xFF);
                } else {
                    rejectedPackets++;
                }
            } catch (SocketTimeoutException e) {
                now = System.currentTimeMillis();
            } catch (IOException e) {
                if (!running) break;
                now = System.currentTimeMillis();
            }
            if (active && now - last > SILENCE_MS) {
                active = false;
                listener.onPad(0, 128, 128);
            }
            if (now - statStart >= 1000) {
                packetsPerSecond = count;
                count = 0;
                statStart = now;
            }
        }
    }
}
