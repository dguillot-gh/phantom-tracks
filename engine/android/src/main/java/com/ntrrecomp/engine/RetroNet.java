package com.ntrrecomp.engine;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.CancellationException;
import java.util.concurrent.ExecutionException;
import java.util.concurrent.FutureTask;

/** RetroAchievements' requests, for the game's worker thread (engine/frontend/src/retro_http.cpp). HTTPS only. */
final class RetroNet {
    private RetroNet() { }

    private static final int MAX_BODY = 16 << 20;
    private static volatile FutureTask<byte[]> current;

    /** Sends it and waits. The answer: the HTTP status in two bytes, then the body; null: it never got there. */
    static byte[] request(byte[] url, byte[] userAgent, byte[] contentType, byte[] post) {
        // (on a thread of its own: nothing ends a connection that is still being made, so stop() leaves it behind)
        final FutureTask<byte[]> task = new FutureTask<>(() -> send(url, userAgent, contentType, post));
        current = task;
        final Thread t = new Thread(task, "RetroNet");
        t.setDaemon(true);
        t.start();
        try {
            return task.get();
        } catch (ExecutionException | InterruptedException | CancellationException e) {
            return null;
        } finally {
            current = null;
        }
    }

    private static byte[] send(byte[] url, byte[] userAgent, byte[] contentType, byte[] post) {
        HttpURLConnection c = null;
        try {
            final URL to = new URL(new String(url, StandardCharsets.UTF_8));
            if (!"https".equals(to.getProtocol())) return null;
            c = (HttpURLConnection) to.openConnection();
            c.setConnectTimeout(10000);
            c.setReadTimeout(20000);
            c.setUseCaches(false);
            c.setRequestProperty("User-Agent", new String(userAgent, StandardCharsets.UTF_8));
            if (post.length > 0) {
                if (contentType.length > 0)
                    c.setRequestProperty("Content-Type", new String(contentType, StandardCharsets.UTF_8));
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(post.length);
                try (OutputStream out = c.getOutputStream()) {
                    out.write(post);
                }
            }
            final int status = c.getResponseCode();
            if (status < 0) return null;
            final ByteArrayOutputStream out = new ByteArrayOutputStream();
            out.write(status >> 8);
            out.write(status);
            try (InputStream in = status >= 400 ? c.getErrorStream() : c.getInputStream()) {
                final byte[] part = new byte[1 << 14];
                for (int n; in != null && (n = in.read(part)) > 0; ) {
                    if (out.size() + n > MAX_BODY) return null;
                    out.write(part, 0, n);
                }
            }
            return out.toByteArray();
        } catch (IOException | RuntimeException e) {
            android.util.Log.w("retroachievements", "no answer: " + e.getClass().getSimpleName());  // (never what was sent)
            return null;
        } finally {
            if (c != null) c.disconnect();
        }
    }

    /** The game is closing: request() returns at once. */
    static void stop() {
        final FutureTask<byte[]> t = current;
        if (t != null) t.cancel(true);
    }
}
