package ro.pspstream.app;

/** Something that produces JPEG pictures of the screen. */
interface FrameSource {

    final class Frame {
        final long seq;
        final byte[] data;

        Frame(long seq, byte[] data) {
            this.seq = seq;
            this.data = data;
        }
    }

    /**
     * Waits until there is a picture newer than {@code afterSeq} and returns
     * it as JPEG, or returns null if nothing new arrived within the timeout.
     */
    Frame waitFrame(long afterSeq, long timeoutMs) throws InterruptedException;
}
