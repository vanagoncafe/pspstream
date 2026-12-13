package ro.pspstream.app;

import android.graphics.Bitmap;
import android.graphics.PixelFormat;
import android.hardware.display.DisplayManager;
import android.hardware.display.VirtualDisplay;
import android.media.Image;
import android.media.ImageReader;
import android.media.projection.MediaProjection;
import android.os.Handler;
import android.os.HandlerThread;

import java.io.ByteArrayOutputStream;
import java.nio.ByteBuffer;

/**
 * Mirrors the screen into a small picture and hands out JPEGs of it.
 * A picture is only compressed when the PSP asks for one.
 *
 * Automatic quality: the PSP's old Wi-Fi is slow, so every JPEG should stay
 * near TARGET_BYTES. During fast motion the quality drops for a moment; when
 * the picture is calm it climbs back up to the user's setting (the maximum).
 */
final class ScreenCapture implements FrameSource {

    private final int width;
    private final int height;

    private final Object lock = new Object();
    private final ByteArrayOutputStream jpeg = new ByteArrayOutputStream(64 * 1024);

    private HandlerThread thread;
    private ImageReader reader;
    private VirtualDisplay display;

    private Bitmap frame;
    private byte[] pixels;
    private long seq;
    private long encodedSeq = -1;
    private byte[] encoded;
    private boolean stopped;
    private static final int TARGET_BYTES = 12_000;
    private static final int MIN_QUALITY = 15;

    private volatile int quality = 45;          // user setting = maximum
    private volatile int currentQuality = 45;   // what is used right now

    ScreenCapture(int width, int height) {
        this.width = width;
        this.height = height;
    }

    int currentQuality() {
        return currentQuality;
    }

    int width() {
        return width;
    }

    /** True if the last picture is completely black (sampled). */
    boolean lastFrameBlack() {
        synchronized (lock) {
            if (seq == 0 || pixels == null) return false;
            for (int i = 0; i < 64; i++) {
                int x = (i % 8) * width / 8 + width / 16;
                int y = (i / 8) * height / 8 + height / 16;
                int o = (y * width + x) * 4;
                if ((pixels[o] & 0xFF) > 10 || (pixels[o + 1] & 0xFF) > 10 || (pixels[o + 2] & 0xFF) > 10) {
                    return false;
                }
            }
            return true;
        }
    }

    void setQuality(int q) {
        quality = Math.max(MIN_QUALITY, Math.min(95, q));
        currentQuality = quality;
    }

    void start(MediaProjection projection, int dpi) {
        thread = new HandlerThread("capture");
        thread.start();
        Handler handler = new Handler(thread.getLooper());
        frame = Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888);
        pixels = new byte[width * height * 4];
        reader = ImageReader.newInstance(width, height, PixelFormat.RGBA_8888, 3);
        reader.setOnImageAvailableListener(this::onImage, handler);
        display = projection.createVirtualDisplay("PSPStream", width, height, dpi,
                DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR, reader.getSurface(), null, handler);
    }

    void stop() {
        synchronized (lock) {
            stopped = true;
            lock.notifyAll();
        }
        if (display != null) display.release();
        if (reader != null) reader.close();
        if (thread != null) thread.quitSafely();
    }

    private void onImage(ImageReader r) {
        Image img = null;
        try {
            img = r.acquireLatestImage();
            if (img == null) return;
            Image.Plane plane = img.getPlanes()[0];
            ByteBuffer buf = plane.getBuffer();
            int rowStride = plane.getRowStride();
            int rowBytes = width * 4;
            synchronized (lock) {
                if (stopped) return;
                if (rowStride == rowBytes) {
                    buf.position(0);
                    buf.get(pixels, 0, Math.min(pixels.length, buf.remaining()));
                } else {
                    for (int y = 0; y < height; y++) {
                        buf.position(y * rowStride);
                        buf.get(pixels, y * rowBytes, rowBytes);
                    }
                }
                frame.copyPixelsFromBuffer(ByteBuffer.wrap(pixels));
                seq++;
                lock.notifyAll();
            }
        } catch (RuntimeException ignored) {
            // a damaged picture is skipped
        } finally {
            if (img != null) img.close();
        }
    }

    @Override
    public Frame waitFrame(long afterSeq, long timeoutMs) throws InterruptedException {
        synchronized (lock) {
            long deadline = System.currentTimeMillis() + timeoutMs;
            while (seq <= afterSeq && !stopped) {
                long left = deadline - System.currentTimeMillis();
                if (left <= 0) return null;
                lock.wait(left);
            }
            if (stopped) return null;
            if (encodedSeq != seq) {
                int q = Math.min(currentQuality, quality);
                jpeg.reset();
                frame.compress(Bitmap.CompressFormat.JPEG, q, jpeg);
                int size = jpeg.size();
                if (size > TARGET_BYTES * 8 / 5 && q > MIN_QUALITY) {
                    // far too big (sudden motion): encode again right away, smaller
                    q = Math.max(MIN_QUALITY, q - 15);
                    jpeg.reset();
                    frame.compress(Bitmap.CompressFormat.JPEG, q, jpeg);
                    size = jpeg.size();
                }
                if (size > TARGET_BYTES * 13 / 10) q -= 6;
                else if (size > TARGET_BYTES) q -= 2;
                else if (size < TARGET_BYTES * 13 / 20) q += 2;
                currentQuality = Math.max(MIN_QUALITY, Math.min(quality, q));
                encoded = jpeg.toByteArray();
                encodedSeq = seq;
            }
            return new Frame(encodedSeq, encoded);
        }
    }
}
