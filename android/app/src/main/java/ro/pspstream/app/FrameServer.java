package ro.pspstream.app;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.InetSocketAddress;
import java.net.ServerSocket;
import java.net.Socket;

/**
 * Sends pictures to the PSP. The PSP connects over TCP, says "PSP1" and we
 * answer "PSS1". Then it asks for each picture with one 'F' byte. Every answer is "PSF1", a
 * little-endian length and the JPEG (length 0 = nothing changed).
 */
final class FrameServer {

    interface Listener {
        /** Called with the PSP's address when it connects, null when it leaves. */
        void onClientChanged(String address);
    }

    private static final long WAIT_MS = 250;

    private final int port;
    private final FrameSource source;
    private final Listener listener;

    private volatile boolean running;
    private volatile ServerSocket server;
    private volatile Socket client;

    /** Pictures and kilobytes sent during the last second. */
    volatile int fps;
    volatile int kbps;

    /** For the status screen: every TCP connection that arrived, ours or not. */
    volatile int accepted;
    volatile String lastPeer;
    volatile String lastBadHello;

    FrameServer(int port, FrameSource source, Listener listener) {
        this.port = port;
        this.source = source;
        this.listener = listener;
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

    private void acceptLoop() {
        while (running) {
            try {
                final Socket s = server.accept();
                accepted++;
                lastPeer = s.getInetAddress().getHostAddress();
                Socket old = client;
                client = s;
                closeQuietly(old);
                Thread t = new Thread(() -> serve(s), "psp-client");
                t.setDaemon(true);
                t.start();
            } catch (IOException e) {
                if (!running) break;
                sleep(200);
            }
        }
    }

    private void serve(Socket s) {
        boolean announced = false;
        try {
            s.setTcpNoDelay(true);
            s.setSoTimeout(20000);
            InputStream in = new BufferedInputStream(s.getInputStream());
            OutputStream out = new BufferedOutputStream(s.getOutputStream(), 64 * 1024);

            byte[] hello = new byte[4];
            readFully(in, hello);
            if (hello[0] != 'P' || hello[1] != 'S' || hello[2] != 'P' || hello[3] != '1') {
                lastBadHello = String.format("%02X %02X %02X %02X",
                        hello[0] & 0xFF, hello[1] & 0xFF, hello[2] & 0xFF, hello[3] & 0xFF);
                return;
            }
            out.write(new byte[] {'P', 'S', 'S', '1'});
            out.flush();
            listener.onClientChanged(s.getInetAddress().getHostAddress());
            announced = true;

            byte[] header = {'P', 'S', 'F', '1', 0, 0, 0, 0};
            long lastSeq = 0;
            long statStart = System.currentTimeMillis();
            int frames = 0;
            long bytes = 0;

            while (running && client == s) {
                int b = in.read();
                if (b < 0) break;
                if (b != 'F') continue;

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
        } catch (IOException ignored) {
            // PSP left or the connection broke
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        } finally {
            closeQuietly(s);
            if (client == s) client = null;
            if (announced && client == null) {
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
