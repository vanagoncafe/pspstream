package ro.pspstream.app;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.graphics.drawable.Icon;
import android.media.projection.MediaProjection;
import android.media.projection.MediaProjectionManager;
import android.net.ConnectivityManager;
import android.net.LinkAddress;
import android.net.LinkProperties;
import android.net.Network;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import android.os.PowerManager;
import android.os.SystemClock;

import java.io.IOException;
import java.net.InetAddress;
import java.util.Arrays;

/**
 * Runs while streaming: captures the screen, serves pictures to the PSP,
 * and turns the PSP's buttons into a virtual gamepad.
 */
public class StreamService extends Service implements FrameServer.Listener, InputReceiver.Listener {

    static final String ACTION_START = "ro.pspstream.app.START";
    static final String ACTION_STOP = "ro.pspstream.app.STOP";
    static final String ACTION_TOGGLE_TOUCH = "ro.pspstream.app.TOGGLE_TOUCH";
    static final String EXTRA_CODE = "code";
    static final String EXTRA_DATA = "data";

    static final String PREFS = "settings";
    static final String PREF_QUALITY = "quality";
    static final String PREF_POCKET = "pocket_auto";
    static final String PREF_REDUCED = "reduced_size";
    static final int DEFAULT_QUALITY = 45;

    private static final String CHANNEL = "stream";
    private static final int NOTIFICATION_ID = 1;

    /** The running service, for the status shown in the app. */
    static volatile StreamService current;
    static volatile String lastError;

    private final Handler main = new Handler(Looper.getMainLooper());
    private final PadMapper mapper = new PadMapper();

    private MediaProjection projection;
    private ScreenCapture capture;
    private FrameServer server;
    private InputReceiver input;
    private TouchBlocker touch;
    private PowerManager.WakeLock wakeLock;

    volatile String pspAddress;
    volatile String padStatus = "aștept butoanele de la PSP";
    private volatile boolean padReady;
    private long lastPadAttempt;
    private byte[] lastReport;

    // ------------------------------------------------------------ lifecycle

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int startId) {
        String action = intent != null ? intent.getAction() : null;
        if (ACTION_STOP.equals(action)) {
            stopSelf();
        } else if (ACTION_TOGGLE_TOUCH.equals(action)) {
            toggleTouch();
        } else if (ACTION_START.equals(action) && capture == null) {
            start(intent);
        }
        return START_NOT_STICKY;
    }

    private void start(Intent intent) {
        lastError = null;
        createChannel();
        startForeground(NOTIFICATION_ID, buildNotification(),
                ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);

        int code = intent.getIntExtra(EXTRA_CODE, 0);
        Intent data = intent.getParcelableExtra(EXTRA_DATA);
        MediaProjectionManager mpm = getSystemService(MediaProjectionManager.class);
        try {
            projection = data == null ? null : mpm.getMediaProjection(code, data);
        } catch (RuntimeException e) {
            projection = null;
        }
        if (projection == null) {
            fail("Android nu a permis înregistrarea ecranului.");
            return;
        }
        projection.registerCallback(new MediaProjection.Callback() {
            @Override
            public void onStop() {
                main.post(StreamService.this::stopSelf);
            }
        }, main);

        SharedPreferences prefs = getSharedPreferences(PREFS, MODE_PRIVATE);
        boolean reduced = prefs.getBoolean(PREF_REDUCED, false);
        capture = reduced ? new ScreenCapture(Proto.REDUCED_WIDTH, Proto.REDUCED_HEIGHT)
                          : new ScreenCapture(Proto.WIDTH, Proto.HEIGHT);
        capture.setQuality(prefs.getInt(PREF_QUALITY, DEFAULT_QUALITY));
        try {
            capture.start(projection, getResources().getDisplayMetrics().densityDpi);
        } catch (RuntimeException e) {
            fail("Nu pot porni captura ecranului: " + e.getMessage());
            return;
        }

        server = new FrameServer(Proto.TCP_PORT, capture, this, Pairing.code(this), this::fromHotspot);
        input = new InputReceiver(Proto.UDP_PORT, this, server::authorized);
        try {
            server.start();
            input.start();
        } catch (IOException e) {
            fail("Nu pot deschide portul de rețea: " + e.getMessage());
            return;
        }

        PowerManager pm = getSystemService(PowerManager.class);
        @SuppressWarnings("deprecation")
        PowerManager.WakeLock wl = pm.newWakeLock(PowerManager.SCREEN_DIM_WAKE_LOCK, "PSPStream:screen");
        wakeLock = wl;
        wakeLock.acquire(8 * 60 * 60 * 1000L);

        touch = new TouchBlocker(this);

        Shell.ensureBound(this);
        current = this;
        updateNotification();
    }

    private void fail(String message) {
        lastError = message;
        stopSelf();
    }

    @Override
    public void onDestroy() {
        current = null;
        if (touch != null) touch.hide();
        if (input != null) input.stop();
        if (server != null) server.stop();
        if (capture != null) capture.stop();
        if (projection != null) {
            try {
                projection.stop();
            } catch (RuntimeException ignored) {
            }
        }
        if (wakeLock != null && wakeLock.isHeld()) wakeLock.release();
        if (padReady) {
            padReady = false;
            new Thread(() -> Shell.call(ShellService.TX_DESTROY_PAD)).start();
        }
        capture = null;
        super.onDestroy();
    }

    /**
     * Only the hotspot may reach us: refuse connections that arrived through
     * the phone's own Wi-Fi or mobile data (its default network).
     */
    private boolean fromHotspot(InetAddress local) {
        try {
            ConnectivityManager cm = getSystemService(ConnectivityManager.class);
            Network n = cm.getActiveNetwork();
            if (n == null) return true;
            LinkProperties lp = cm.getLinkProperties(n);
            if (lp == null) return true;
            for (LinkAddress la : lp.getLinkAddresses()) {
                if (la.getAddress().equals(local)) return false;
            }
            return true;
        } catch (RuntimeException e) {
            return false;
        }
    }

    /** A new pairing code; the PSP must type it again. */
    void setPairingCode(String code) {
        FrameServer s = server;
        if (s != null) s.setCode(code);
    }

    // ------------------------------------------------------------ PSP events

    @Override
    public void onClientChanged(String address) {
        pspAddress = address;
        main.post(() -> {
            boolean auto = getSharedPreferences(PREFS, MODE_PRIVATE).getBoolean(PREF_POCKET, true);
            if (address != null && auto) showPocket();
            if (address == null) hidePocket();
            updateNotification();
        });
    }

    // ------------------------------------------------------------ pocket mode

    /** Set once we see that the whole screen is shared (a black layer would be streamed). */
    private boolean wholeScreenShared;

    private void showPocket() {
        if (touch == null) return;
        touch.show(!wholeScreenShared);
        if (!wholeScreenShared) {
            // If the picture turns black, the black layer is being streamed: make it invisible.
            main.postDelayed(() -> {
                ScreenCapture c = capture;
                if (c != null && touch != null && touch.isShown() && c.lastFrameBlack()) {
                    wholeScreenShared = true;
                    touch.setBlack(false);
                }
            }, 1500);
        }
        updateNotification();
    }

    private void hidePocket() {
        if (touch != null) touch.hide();
        updateNotification();
    }

    @Override
    public void onPad(int buttons, int lx, int ly) {
        if (!padReady) {
            long now = SystemClock.uptimeMillis();
            if (now - lastPadAttempt < 2000) return;
            lastPadAttempt = now;
            main.post(() -> Shell.ensureBound(this));
            if (!Shell.isBound()) {
                padStatus = Shell.hasPermission()
                        ? "pornesc legătura cu Shizuku..."
                        : "Shizuku nu rulează sau nu are permisiune";
                return;
            }
            String r = Shell.call(ShellService.TX_CREATE_PAD);
            padReady = "ok".equals(r);
            padStatus = padReady ? "gamepad activ" : r;
            lastReport = null;
            if (!padReady) return;
        }
        byte[] report = mapper.map(buttons, lx, ly, SystemClock.uptimeMillis());
        if (lastReport != null && Arrays.equals(report, lastReport)) return;
        if (Shell.send(ShellService.TX_PAD_INPUT, report)) {
            lastReport = report;
        } else {
            padReady = false;
            padStatus = "legătura cu Shizuku s-a pierdut";
        }
    }

    // ------------------------------------------------------------ status

    int fps() {
        FrameServer s = server;
        return s == null ? 0 : s.fps;
    }

    int kbps() {
        FrameServer s = server;
        return s == null ? 0 : s.kbps;
    }

    int inputRate() {
        InputReceiver i = input;
        return i == null ? 0 : i.packetsPerSecond;
    }

    /** One line about everything that reached the phone, for troubleshooting. */
    String networkDiagnostics() {
        FrameServer f = server;
        InputReceiver in = input;
        StringBuilder sb = new StringBuilder();
        if (f != null) {
            sb.append("Conexiuni: ").append(f.accepted);
            if (f.lastPeer != null) sb.append(" (ultima de la ").append(f.lastPeer).append(')');
            if (f.refusedNetwork > 0) sb.append(", refuzate (altă rețea): ").append(f.refusedNetwork);
            if (f.refusedCode > 0) sb.append(", cod greșit: ").append(f.refusedCode);
            if (f.lastBadHello != null) sb.append(", salut necunoscut: ").append(f.lastBadHello);
        }
        if (in != null) {
            sb.append("\nPachete butoane: ").append(in.totalPackets);
            if (in.rejectedPackets > 0) sb.append(", respinse: ").append(in.rejectedPackets);
        }
        return sb.toString();
    }

    boolean touchBlocked() {
        return touch != null && touch.isShown();
    }

    boolean reducedSize() {
        ScreenCapture c = capture;
        return c != null && c.width() < Proto.WIDTH;
    }

    void setQuality(int q) {
        ScreenCapture c = capture;
        if (c != null) c.setQuality(q);
    }

    void setPocket(boolean on) {
        if (on) showPocket();
        else hidePocket();
    }

    private void toggleTouch() {
        setPocket(touch == null || !touch.isShown());
    }

    // ------------------------------------------------------------ notification

    private void createChannel() {
        NotificationManager nm = getSystemService(NotificationManager.class);
        NotificationChannel ch = new NotificationChannel(CHANNEL, "Transmisie către PSP",
                NotificationManager.IMPORTANCE_LOW);
        nm.createNotificationChannel(ch);
    }

    private PendingIntent serviceIntent(String action, int request) {
        Intent i = new Intent(this, StreamService.class).setAction(action);
        return PendingIntent.getService(this, request, i,
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
    }

    private Notification buildNotification() {
        Intent open = new Intent(this, MainActivity.class);
        PendingIntent openPi = PendingIntent.getActivity(this, 0, open,
                PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        String text = pspAddress != null ? "PSP conectat (" + pspAddress + ")" : "Aștept PSP-ul...";
        boolean blocked = touchBlocked();
        Icon icon = Icon.createWithResource(this, android.R.drawable.ic_menu_close_clear_cancel);
        return new Notification.Builder(this, CHANNEL)
                .setSmallIcon(android.R.drawable.ic_media_play)
                .setContentTitle("PSP Stream transmite ecranul")
                .setContentText(text)
                .setOngoing(true)
                .setContentIntent(openPi)
                .addAction(new Notification.Action.Builder(icon, "Oprește", serviceIntent(ACTION_STOP, 1)).build())
                .addAction(new Notification.Action.Builder(icon,
                        blocked ? "Ecran normal" : "Mod buzunar",
                        serviceIntent(ACTION_TOGGLE_TOUCH, 2)).build())
                .build();
    }

    private void updateNotification() {
        if (current == null && capture == null) return;
        NotificationManager nm = getSystemService(NotificationManager.class);
        nm.notify(NOTIFICATION_ID, buildNotification());
    }

    static void stop(Context c) {
        c.startService(new Intent(c, StreamService.class).setAction(ACTION_STOP));
    }
}
