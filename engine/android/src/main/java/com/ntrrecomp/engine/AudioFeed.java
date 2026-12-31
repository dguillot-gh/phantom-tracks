package com.ntrrecomp.engine;

/** One playback session: a writer thread and the one audio track it feeds. The writer is the only
 *  one that ever writes to the track, and the only one that releases it, on its way out, so a write
 *  can never meet a released track. stop() just raises this session's own flag and silences the
 *  track; it never waits, so it is safe on the UI thread. A session is never started again: the
 *  next one has its own flag and track, so a writer still finishing cannot carry on with either. */
final class AudioFeed {
    /** The track, as the feed needs it. silence() may come from another thread, at any time. */
    interface Sink {
        int write(short[] samples);  // blocks while the track is full; negative is an error
        void silence();              // stop sounding now, and let a blocked write return
        void release();
    }

    /** Fills one chunk; false when there is nothing to play just now. */
    interface Source { boolean fill(AudioFeed feed, short[] out); }

    private final Sink sink;
    private final Source source;
    private final short[] out;
    private volatile boolean running = true;

    AudioFeed(Sink sink, Source source, int samples) {
        this.sink = sink;
        this.source = source;
        this.out = new short[samples];
    }

    /** False once stopped, or once the writer has ended by itself on an error. */
    boolean running() { return running; }

    Thread start(String name) {
        final Thread t = new Thread(this::loop, name);
        t.setDaemon(true);
        t.start();
        return t;
    }

    void stop() {
        running = false;  // first: whatever the writer does next, it is its last chunk
        try {
            sink.silence();
        } catch (RuntimeException ignored) {}  // the writer ended and released it already
    }

    private void loop() {
        try {
            while (running) {
                if (source.fill(this, out)) {
                    if (sink.write(out) < 0) return;
                } else {
                    Thread.sleep(25);
                }
            }
        } catch (InterruptedException ignored) {
        } finally {
            running = false;
            sink.release();
        }
    }
}
