package ro.pspstream.app;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetAddress;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;
import java.util.ArrayDeque;
import java.util.concurrent.atomic.AtomicInteger;

import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;

/**
 * Sends pictures to the paired PSP (protocol in psp/stream.h).
 *
 * Security:
 * - a connection must prove the 6-digit pairing code (HMAC challenge, the
 *   code itself never travels over the air);
 * - after 5 wrong codes in a minute, everyone is refused for a minute;
 * - connections that arrive through the phone's own Wi-Fi or mobile data
 *   (anything but the hotspot) are refused;
 * - button packets are accepted only with the session token of the paired PSP.
 *
 * Controller-only mode (no screen recording at all): every picture request
 * is answered with "PSC1" + length 0, and the PSP becomes just a gamepad.
 */
final class FrameServer {

    interface Listener {
        /** Called with the PSP's address when it is paired, null when it leaves. */
        void onClientChanged(String address);

        /** The PSP switched to controller mode (no pictures) or back to pictures. */
        default void onControllerMode(boolean on) {}
    }

    /** Decides whether a connection that reached this local address is allowed. */
    interface AddressFilter {
        boolean allowed(InetAddress local);
    }

    private static final long WAIT_MS = 250;
    private static final int MAX_FAILURES = 5;
    private static final long FAILURE_WINDOW_MS = 60_000;
    private static final int MAX_PENDING = 4;

    private final int port;
    private final FrameSource source;
    private final Listener listener;
    private volatile boolean controllerOnly;
    private final AddressFilter filter;
    private final SecureRandom random = new SecureRandom();
    private final ArrayDeque<Long> failures = new ArrayDeque<>();
    private final AtomicInteger pending = new AtomicInteger();

    private volatile byte[] code;
    private volatile boolean running;
    private volatile ServerSocket server;
    private volatile Socket client;
    private volatile InetAddress clientAddress;
    private volatile byte[] clientToken;

    /** Pictures and kilobytes sent during the last second. */
    volatile int fps;
    volatile int kbps;

    /** For the status screen. */
    volatile int accepted;
    volatile int refusedNetwork;
    volatile int refusedCode;
    volatile String lastPeer;
    /** Why the last paired connection ended, and after how long (for troubleshooting). */
    volatile String lastEnd;
    volatile String lastBadHello;

    FrameServer(int port, FrameSource source, Listener listener, String pairingCode, AddressFilter filter) {
        this.port = port;
        this.source = source;
        this.listener = listener;
        this.filter = filter;
        setCode(pairingCode);
    }

    /** A new code disconnects the current PSP. */
    /** No pictures: the PSP is told to act only as a gamepad. */
    void setControllerOnly(boolean on) {
        controllerOnly = on;
    }

    void setCode(String pairingCode) {
        code = pairingCode.getBytes(StandardCharsets.US_ASCII);
        closeQuietly(client);
    }

    void start() throws IOException {
        ServerSocket s = new ServerSocket();
        s.setReuseAddress(true);
        s.bind(new InetSocketAddress(port));
        server = s;
        running = true;
        Thread t = new Thread(this::acceptLoop, "psp-accept");
        t.setDaemon(true);
        t.start();
    }

    void stop() {
        running = false;
        closeQuietly(server);
        closeQuietly(client);
    }

    /** True for a button packet from the paired PSP with the current token. */
    boolean authorized(InetAddress from, byte[] buf, int offset) {
        InetAddress addr = clientAddress;
        byte[] token = clientToken;
        if (addr == null || token == null || from == null || !addr.equals(from)) return false;
        int diff = 0;
        for (int i = 0; i < token.length; i++) diff |= token[i] ^ buf[offset + i];
        return diff == 0;
    }

    private void acceptLoop() {
        while (running) {
            try {
                final Socket s = server.accept();
                accepted++;
                lastPeer = s.getInetAddress().getHostAddress();
                if (pending.incrementAndGet() > MAX_PENDING) {
                    pending.decrementAndGet();
                    closeQuietly(s);
                    continue;
                }
                Thread t = new Thread(() -> serve(s), "psp-client");
                t.setDaemon(true);
                t.start();
            } catch (IOException e) {
                if (!running) break;
                sleep(200);
            }
        }
    }

    private synchronized boolean blocked() {
        long now = System.currentTimeMillis();
        while (!failures.isEmpty() && now - failures.peekFirst() > FAILURE_WINDOW_MS) failures.pollFirst();
        return failures.size() >= MAX_FAILURES;
    }

    private synchronized void addFailure() {
        failures.addLast(System.currentTimeMillis());
    }

    private byte[] expectedMac(byte[] nonce) throws Exception {
        Mac mac = Mac.getInstance("HmacSHA256");
        mac.init(new SecretKeySpec(code, "HmacSHA256"));
        mac.update(nonce);
        mac.update("PSPSTREAM".getBytes(StandardCharsets.US_ASCII));
        return mac.doFinal();
    }

    private void serve(Socket s) {
        boolean paired = false;
        long pairedAt = 0;
        String endReason = "";
        boolean counted = true;
        try {
            if (filter != null && !filter.allowed(s.getLocalAddress())) {
                refusedNetwork++;
                return;
            }
            s.setTcpNoDelay(true);
            s.setSoTimeout(5000);
            InputStream in = new BufferedInputStream(s.getInputStream());
            OutputStream out = new BufferedOutputStream(s.getOutputStream(), 64 * 1024);

            byte[] hello = new byte[4];
            readFully(in, hello);
            if (hello[0] != 'P' || hello[1] != 'S' || hello[2] != 'P' || hello[3] != '2') {
                lastBadHello = String.format("%02X %02X %02X %02X",
                        hello[0] & 0xFF, hello[1] & 0xFF, hello[2] & 0xFF, hello[3] & 0xFF);
                return;
            }
            if (blocked()) {
                out.write(new byte[] {'B', 'L', 'K', '!'});
                out.flush();
                return;
            }

            byte[] nonce = new byte[16];
            random.nextBytes(nonce);
            out.write(new byte[] {'P', 'S', 'S', '2'});
            out.write(nonce);
            out.flush();

            byte[] answer = new byte[32];
            readFully(in, answer);
            if (!MessageDigest.isEqual(answer, expectedMac(nonce))) {
                addFailure();
                refusedCode++;
                out.write(new byte[] {'N', 'O', '!', '!'});
                out.flush();
                return;
            }

            byte[] token = new byte[8];
            random.nextBytes(token);
            out.write(new byte[] {'O', 'K', '!', '!'});
            out.write(token);
            out.flush();

            // this PSP is now the paired one
            Socket old = client;
            client = s;
            clientAddress = s.getInetAddress();
            clientToken = token;
            closeQuietly(old);
            pending.decrementAndGet();
            counted = false;
            paired = true;
            pairedAt = System.currentTimeMillis();
            endReason = "PSP-ul a închis legătura";
            s.setSoTimeout(20000);
            listener.onClientChanged(s.getInetAddress().getHostAddress());

            byte[] header = {'P', 'S', 'F', '1', 0, 0, 0, 0};
            long lastSeq = 0;
            long statStart = System.currentTimeMillis();
            int frames = 0;
            long bytes = 0;

            while (running && client == s) {
                int b = in.read();
                if (b < 0) break;
                if (b == 'C' || b == 'V') {           // controller mode on / off
                    // as a controller the PSP only sends a keep-alive now and then, and on its
                    // old Wi-Fi one can take a while to arrive: be patient (buttons use UDP)
                    s.setSoTimeout(b == 'C' ? 120000 : 20000);
                    listener.onControllerMode(b == 'C');
                    continue;
                }
                if (b == 'K') {                        // keep-alive: answer "nothing new"
                    header[4] = header[5] = header[6] = header[7] = 0;
                    out.write(header);
                    out.flush();
                    continue;
                }
                if (b != 'F') continue;
                if (controllerOnly || source == null) {    // "be a gamepad"
                    out.write(new byte[] {'P', 'S', 'C', '1', 0, 0, 0, 0});
                    out.flush();
                    continue;
                }

                FrameSource.Frame f = source.waitFrame(lastSeq, WAIT_MS);
                int len = 0;
                if (f != null) {
                    lastSeq = f.seq;
                    len = f.data.length;
                }
                header[4] = (byte) len;
                header[5] = (byte) (len >> 8);
                header[6] = (byte) (len >> 16);
                header[7] = (byte) (len >> 24);
                out.write(header);
                if (len > 0) out.write(f.data, 0, len);
                out.flush();

                if (len > 0) frames++;
                bytes += len + 8;
                long now = System.currentTimeMillis();
                if (now - statStart >= 1000) {
                    fps = frames;
                    kbps = (int) (bytes / 1024);
                    frames = 0;
                    bytes = 0;
                    statStart = now;
                }
            }
            if (client != s) endReason = "PSP-ul s-a conectat din nou";
        } catch (java.net.SocketTimeoutException e) {
            endReason = "PSP-ul n-a mai trimis nimic";
        } catch (IOException e) {
            // PSP left, the connection broke, or it was too slow to answer
            endReason = client != s ? "PSP-ul s-a conectat din nou" : "eroare de rețea: " + e.getMessage();
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        } catch (Exception e) {
            // HMAC not available; treat as a failed handshake
        } finally {
            if (counted) pending.decrementAndGet();
            if (paired) {
                if (!running) endReason = "oprit";
                lastEnd = endReason + " după " + (System.currentTimeMillis() - pairedAt) / 1000 + " s";
            }
            closeQuietly(s);
            if (paired && client == s) {
                client = null;
                clientAddress = null;
                clientToken = null;
                fps = 0;
                kbps = 0;
                listener.onClientChanged(null);
            }
        }
    }

    private static void readFully(InputStream in, byte[] buf) throws IOException {
        int off = 0;
        while (off < buf.length) {
            int n = in.read(buf, off, buf.length - off);
            if (n < 0) throw new IOException("closed");
            off += n;
        }
    }

    private static void closeQuietly(java.io.Closeable c) {
        if (c == null) return;
        try {
            c.close();
        } catch (IOException ignored) {
        }
    }

    private static void sleep(long ms) {
        try {
            Thread.sleep(ms);
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }
}
