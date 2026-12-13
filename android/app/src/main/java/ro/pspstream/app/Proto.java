package ro.pspstream.app;

/** Network protocol shared with the PSP app (see psp/stream.h). */
final class Proto {
    static final int TCP_PORT = 38410;
    static final int UDP_PORT = 38411;

    /** Picture size sent to the PSP: its full screen... */
    static final int WIDTH = 480;
    static final int HEIGHT = 272;
    /** ...or a smaller one that the PSP stretches (less data, less lag). */
    static final int REDUCED_WIDTH = 368;   // multiples of 16 suit the PSP's hardware decoder
    static final int REDUCED_HEIGHT = 208;

    private Proto() {}
}
