package com.ntrrecomp.engine;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertFalse;
import static org.junit.Assert.assertNull;
import static org.junit.Assert.assertTrue;

import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

import org.junit.Test;

/** The launcher music's writer against pause and resume: a released track throws, as Android's does. */
public class AudioFeedTest {
    private static final class Track implements AudioFeed.Sink {
        final CountDownLatch writing = new CountDownLatch(1), silenced = new CountDownLatch(1);
        final boolean blocks;
        volatile int result = 1;
        int releases;
        private boolean released;

        Track(boolean blocks) { this.blocks = blocks; }

        private synchronized void check() {
            if (released) throw new IllegalStateException("Unable to retrieve AudioTrack pointer");
        }

        @Override public int write(short[] samples) {
            check();
            writing.countDown();
            try {
                if (blocks) silenced.await();
            } catch (InterruptedException e) {
                throw new AssertionError(e);
            }
            check();  // (released while inside it)
            return result;
        }

        @Override public void silence() { check(); silenced.countDown(); }
        @Override public synchronized void release() { released = true; releases++; }
    }

    private static Thread start(AudioFeed feed, AtomicReference<Throwable> crash) {
        final Thread t = feed.start("feed-test");
        t.setUncaughtExceptionHandler((x, e) -> crash.set(e));
        return t;
    }

    private static void ended(Thread t, Track track, AtomicReference<Throwable> crash) throws Exception {
        t.join(5000);
        assertFalse("the writer ended", t.isAlive());
        assertNull(crash.get());
        assertEquals("released once", 1, track.releases);
    }

    @Test
    public void stoppedInsideAWrite() throws Exception {
        final AtomicReference<Throwable> crash = new AtomicReference<>();
        final Track track = new Track(true);
        final AudioFeed feed = new AudioFeed(track, (f, out) -> true, 4);
        final Thread t = start(feed, crash);
        assertTrue(track.writing.await(5, TimeUnit.SECONDS));
        feed.stop();
        ended(t, track, crash);
    }

    /** The crash seen on a phone: the chunk is mixed, the launcher pauses, then the chunk is written. */
    @Test
    public void stoppedBetweenTheMixAndTheWrite() throws Exception {
        final AtomicReference<Throwable> crash = new AtomicReference<>();
        final Track track = new Track(false);
        final AudioFeed feed = new AudioFeed(track, (f, out) -> { f.stop(); return true; }, 4);
        ended(start(feed, crash), track, crash);
    }

    @Test
    public void anErrorEndsItAndALaterStopIsHarmless() throws Exception {
        final AtomicReference<Throwable> crash = new AtomicReference<>();
        final Track track = new Track(false);
        track.result = -6;
        final AudioFeed feed = new AudioFeed(track, (f, out) -> true, 4);
        ended(start(feed, crash), track, crash);
        assertFalse(feed.running());
        feed.stop();
        feed.stop();
    }

    @Test
    public void pauseAndResumeOverAndOver() throws Exception {
        final AtomicReference<Throwable> crash = new AtomicReference<>();
        for (int i = 0; i < 2000; i++) {
            final Track track = new Track(false);
            final AudioFeed feed = new AudioFeed(track, (f, out) -> true, 4);
            final Thread t = start(feed, crash);
            if (i % 2 == 0) assertTrue(track.writing.await(5, TimeUnit.SECONDS));
            feed.stop();
            ended(t, track, crash);
        }
    }
}
