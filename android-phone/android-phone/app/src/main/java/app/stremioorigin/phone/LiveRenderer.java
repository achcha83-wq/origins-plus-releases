package app.stremioorigin.phone;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.SecureRandom;
import java.util.HashSet;
import java.util.Set;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.ThreadPoolExecutor;
import java.util.concurrent.RejectedExecutionException;
import java.util.concurrent.TimeUnit;

/** One stream, one selected renderer. The phone keeps the provider session.
 * Only transfer playback once this TV makes an authenticated GET (not HEAD). */
final class LiveRenderer implements Runnable {
    // Values correspond to the phone's cast.c renderer_tick.
    static final int CONNECTING = 1, TAKE_OVER = 2, STREAMING = 3;
    static final int UNAVAILABLE = -1, NO_REQUEST = -2, BAD_FORMAT = -3, INTERRUPTED = -4;
    static final int NO_MEDIA = -5, SELECT_FAILED = -6, PLAY_FAILED = -7;
    // JNI passes only a stage and an optional three-digit code, never response text.
    static final int SELECT_REJECTED = -1000, PLAY_REJECTED = -2000;
    private final String peer, local, description, fallback;
    private volatile String source;
    private final GuestCast guest;
    private volatile Socket eventSocket;
    private final CountDownLatch released = new CountDownLatch(1);
    private volatile ServerSocket server;
    private final Set<Socket> clients = new HashSet<>();
    private final int startSeconds; // -1 for live
    private VideoSource video;
    private volatile DlnaTransport transport;
    private volatile String link;
    private volatile boolean paused, unsupported;
    private final ThreadPoolExecutor controls = new ThreadPoolExecutor(1, 1, 5, TimeUnit.SECONDS,
            new ArrayBlockingQueue<>(5));
    private volatile int state = CONNECTING;
    private enum Control { PENDING, ACCEPTED, UNANSWERED }
    private Control control = Control.PENDING;
    private boolean buffered, sustained;
    private volatile long lastWrite;
    private volatile DlnaTransport.Format format = DlnaTransport.Format.BROADCAST;
    private volatile String path;

    LiveRenderer(String peer, String local, String description, String fallback, String source) {
        this(peer, local, description, fallback, source, -1);
    }

    LiveRenderer(String peer, String local, String description, String fallback, String source, int startSeconds) {
        this(peer, local, description, fallback, source, startSeconds, null);
    }

    LiveRenderer(String peer, String local, String description, String fallback, String source, int startSeconds, GuestCast guest) {
        this.guest = guest;
        this.startSeconds = startSeconds;
        this.peer = peer;
        this.local = local;
        this.description = description;
        this.fallback = fallback;
        this.source = source;
    }

    int status() { return state; }
    void move(int dx, int dy) { if (guest != null && state == STREAMING) guest.pointer(dx, dy); }

    synchronized boolean retune(String next) {
        if (guest == null || state < 1 || video != null || eventSocket == null) return false;
        for (Socket socket : clients) if (socket != eventSocket) close(socket);
        source = next;
        path = guest.path("ts", 0, true);
        lastWrite = now();
        return true;
    }
    void releasePhone() { released.countDown(); }

    private static void close(Closeable s) {
        if (s != null) try { s.close(); } catch (IOException ignored) {}
    }

    synchronized void finish(int result) {
        if (state <= 0) return;
        state = result;
        released.countDown();
        if (guest != null) guest.stop();
        controls.shutdownNow();
        for (Socket socket : clients) close(socket);
        if (result == 0 && video != null && link != null && transport != null) {
            new Thread(() -> {
                try { if (transport.owns(link)) transport.stop(); }
                catch (IOException ignored) { /* The relay has already been revoked. */ }
            }, "Release TV").start();
        }
        close(server);
        path = null;
    }

    // Calls from the remote are serialized off the UI thread. A TV can switch
    // inputs at any time, so never seek, pause or stop somebody else's media.
    int action(int command) {
        if (command == 6) {
            if (unsupported) { unsupported = false; return -1; }
            return paused ? 1 : 0;
        }
        if (state != STREAMING || video == null) return 0;
        if (guest != null) {
            guest.action(command);
            if (command == 2 || command == 3) paused = command == 2;
            return 0;
        }
        try {
            controls.execute(() -> {
                try {
                    if (state != STREAMING || !transport.owns(link) || state != STREAMING) return;
                    switch (command) {
                        case 2: transport.pause(); paused = true; break;
                        case 3: transport.play(); paused = false; break;
                        case 4: transport.jump(-10); break;
                        case 5: transport.jump(10); break;
                        case 7: transport.seek(startSeconds); break;
                        default: break;
                    }
                } catch (IOException e) { unsupported = true; }
            });
        } catch (RejectedExecutionException ignored) { /* Closing or busy. */ }
        return 0;
    }

    private void monitorVideo() {
        long lastContact = now();
        int stopped = 0;
        while (state == STREAMING && pauseBeforeRetry(5000)) {
            try {
                if (!transport.owns(link)) { finish(0); return; }
                String current = transport.state();
                if (current.equals("STOPPED") || current.equals("NO_MEDIA_PRESENT")) {
                    if (++stopped >= 2) { finish(0); return; }
                } else stopped = 0;
                if (current.equals("PLAYING") || current.equals("PAUSED_PLAYBACK")) {
                    paused = current.equals("PAUSED_PLAYBACK");
                    lastContact = now();
                }
            } catch (IOException ignored) { /* Optional reporting on older TVs. */ }
            // A paused or fully buffered file can be silent for much longer than live video.
            if (now() - Math.max(lastContact, lastWrite) > 900000) finish(INTERRUPTED);
        }
    }

    private synchronized void progress(int step) {
        if (state <= 0 || step <= state) return;
        state = step;
        if (step == STREAMING && video != null && guest == null) {
            if (video.seekable && startSeconds > 1) action(7);
            new Thread(this::monitorVideo, "TV video state").start();
        }
    }

    private static long now() { return System.nanoTime() / 1_000_000L; }

    private DlnaTransport find() throws IOException {
        if (!description.isEmpty()) {
            try { return DlnaTransport.find(peer, description); }
            catch (IOException ignored) { /* Some TVs advertise all services at the main URL. */ }
        }
        if (!fallback.isEmpty() && !fallback.equals(description)) {
            try { return DlnaTransport.find(peer, fallback); }
            catch (IOException ignored) { /* LG's second-screen and playback descriptions often differ. */ }
        }
        if (description.isEmpty() && state > 0) return DlnaTransport.discover(peer, local);
        throw new IOException("No media receiver");
    }

    // Some receivers start pulling video while the Play response is still
    // pending. A control timeout must not close a working media connection.
    // Without an acknowledgement require sustained delivery on a single GET,
    // so a HEAD, format probe or one initial burst cannot confirm playback.
    private synchronized void controlReply(Control reply) {
        control = reply;
        confirm();
    }

    private synchronized void mediaReady(long elapsed) {
        buffered = true;
        sustained = elapsed >= 2000;
        confirm();
    }

    private void confirm() {
        if (buffered && (control == Control.ACCEPTED || (control == Control.UNANSWERED && sustained)))
            progress(STREAMING);
    }

    private synchronized void resetBuffer() {
        buffered = sustained = false;
    }

    private void play(DlnaTransport transport, String link) {
        boolean selected = false, reset = false, retriedConnection = false;
        int busyRetries = 0;
        while (state > 0) {
            try {
                if (!selected) {
                    transport.select(link, format, video != null);
                    selected = true;
                }
                if (state <= 0) return;
                transport.play();
                controlReply(Control.ACCEPTED);
                return;
            } catch (DlnaTransport.Rejected e) {
                if (state <= 0) return;
                // Auto-playing receivers can decline a redundant Play with
                // "transition unavailable". Still require sustained video.
                if (selected && e.code == 701 && state == TAKE_OVER) {
                    controlReply(Control.UNANSWERED);
                    return;
                }
                if (e.busy() && busyRetries < 2) {
                    if (!selected && !reset && state == CONNECTING) {
                        reset = true;
                        try {
                            if (transport.staleRelay(local, link) && state == CONNECTING)
                                transport.stop();
                        } catch (IOException ignored) { /* Optional receiver actions. */ }
                    }
                    if (!pauseBeforeRetry(++busyRetries * 450)) return;
                    continue;
                }
                if (e.format() && state == CONNECTING && format != DlnaTransport.Format.AUTO) {
                    // Same private link, first a generic TS video, then an
                    // empty metadata field for TVs that infer the type.
                    format = format == DlnaTransport.Format.BROADCAST
                            ? DlnaTransport.Format.VIDEO : DlnaTransport.Format.AUTO;
                    selected = false;
                    continue;
                }
                int code = e.code != 0 ? e.code : e.http >= 400 && e.http <= 599 ? e.http : 0;
                finish((selected ? PLAY_REJECTED : SELECT_REJECTED) - code);
                return;
            } catch (IOException e) {
                if (state == CONNECTING && !retriedConnection) {
                    retriedConnection = true;
                    if (!pauseBeforeRetry(400)) return;
                    if (state == CONNECTING) continue;
                }
                if (state == CONNECTING) finish(selected ? PLAY_FAILED : SELECT_FAILED);
                else controlReply(Control.UNANSWERED);
                return;
            } catch (RuntimeException e) {
                finish(selected ? PLAY_FAILED : SELECT_FAILED);
                return;
            }
        }
    }

    private boolean pauseBeforeRetry(int millis) {
        try { Thread.sleep(millis); }
        catch (InterruptedException e) { Thread.currentThread().interrupt(); return false; }
        return state > 0;
    }

    @Override public void run() {
        try {
            if (guest == null) transport = find();
            if (startSeconds >= 0) {
                try { video = new VideoSource(source, guest != null); }
                catch (LiveTransportStream.Unsupported e) { finish(BAD_FORMAT); return; }
                catch (IOException e) { finish(guest != null ? -9 : NO_MEDIA); return; }
                format = video.format;
            }
            if (state <= 0) return;
            if (guest != null) {
                try { server = guest.start(); }
                catch (Exception e) { finish(-8); return; }
                path = guest.path(format.extension, video != null && video.seekable ? startSeconds : 0, video == null);
            } else {
                byte[] random = new byte[24];
                new SecureRandom().nextBytes(random);
                StringBuilder token = new StringBuilder();
                for (byte b : random) token.append(Integer.toHexString(256 + (b & 255)).substring(1));
                path = "/" + token + (video == null ? "/live.ts" : "/video." + format.extension);
                server = new ServerSocket(0, 4, InetAddress.getByName(local));
                link = "http://" + local + ":" + server.getLocalPort() + path;
                if (state <= 0) return;
                new Thread(() -> play(transport, link), "TV play request").start();
            }
            server.setSoTimeout(750);
            if (state <= 0) return;
            long started = now();
            // Bound both an unanswered request and a connected TV that stops consuming bytes.
            Thread watchdog = new Thread(() -> {
                while (state > 0) {
                    if (state < STREAMING && now() - started > 18000)
                        finish(state == TAKE_OVER ? NO_MEDIA : NO_REQUEST);
                    if (now() - started >= 6 * 3600000L) { finish(0); return; }
                    if (state == STREAMING && video != null) {
                        if (guest == null) return;
                        if (!pauseBeforeRetry(1000)) return;
                        continue;
                    }
                    if (state == STREAMING && now() - lastWrite > 18000) finish(INTERRUPTED);
                    try { Thread.sleep(500); } catch (InterruptedException ignored) { return; }
                }
            }, "TV playback timeout");
            watchdog.start();
            while (state > 0) {
                try {
                    Socket socket = server.accept();
                    synchronized (this) {
                        if (!peer.equals(socket.getInetAddress().getHostAddress()) || state <= 0 || clients.size() >= 4) {
                            close(socket);
                            continue;
                        }
                        clients.add(socket);
                    }
                    // An index probe may arrive while a long GET is still blocked on the TV.
                    if (guest != null || video != null && video.length > 0)
                        new Thread(() -> handle(socket), "TV range").start();
                    else handle(socket);
                } catch (SocketTimeoutException ignored) { /* Check session state. */ }
            }
        } catch (IOException | RuntimeException e) {
            finish(UNAVAILABLE);
        } finally {
            finish(INTERRUPTED);
            close(server);
        }
    }

    private void handle(Socket socket) {
        try { serve(socket); }
        catch (LiveTransportStream.Unsupported e) { finish(BAD_FORMAT); }
        catch (IOException ignored) { /* Receivers often close probes early. */ }
        catch (InterruptedException e) { Thread.currentThread().interrupt(); }
        finally {
            close(socket);
            synchronized (this) {
                clients.remove(socket);
                if (video == null) resetBuffer();
            }
        }
    }

    boolean takeOver() throws InterruptedException {
        progress(TAKE_OVER);
        return released.await(6, TimeUnit.SECONDS) && state > 0;
    }

    private void serve(Socket socket) throws IOException, InterruptedException {
        socket.setSoTimeout(2500);
        InputStream in = new BufferedInputStream(socket.getInputStream());
        ByteArrayOutputStream req = new ByteArrayOutputStream();
        int tail = 0;
        while (req.size() < 8192) {
            int b = in.read();
            if (b < 0) return;
            req.write(b);
            tail = tail << 8 | b;
            if (tail == 0x0d0a0d0a) break;
        }
        String line = req.toString("US-ASCII").split("\r\n", 2)[0];
        OutputStream out = socket.getOutputStream();
        if (guest != null && tail == 0x0d0a0d0a && guest.attach(line)) {
            eventSocket = socket;
            controlReply(Control.ACCEPTED);
            try { guest.listen(out); }
            finally { finish(0); }
            return;
        }
        boolean head = line.startsWith("HEAD ");
        String start = (head ? "HEAD " : "GET ") + path + " HTTP/1.";
        if (tail != 0x0d0a0d0a || !(line.equals(start + "1") || line.equals(start + "0"))) {
            out.write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n".getBytes(StandardCharsets.US_ASCII));
            return;
        }
        if (guest != null && eventSocket == null) return;
        LiveTransportStream.Sink sink = new LiveTransportStream.Sink() {
            long sent, firstWrite;
            public boolean open() { return state > 0 && !socket.isClosed(); }
            public void write(byte[] packets, int count) throws IOException {
                if (!open()) throw new EOFException();
                try { out.write(packets, 0, count); }
                catch (IOException e) { close(socket); throw e; }
                lastWrite = now();
                if (sent == 0) firstWrite = lastWrite;
                sent += count;
                if (state < STREAMING && sent >= (video == null ? 65536 : 16384)) mediaReady(lastWrite - firstWrite);
            }
        };
        if (video != null && video.length > 0) {
            video.serve(req.toString("US-ASCII"), head, out, sink, this);
            return;
        }
        out.write(("HTTP/1.1 200 OK\r\nContent-Type: " + format.mime + "\r\nCache-Control: no-store\r\n"
                + "Accept-Ranges: none\r\ntransferMode.dlna.org: Streaming\r\n"
                + "contentFeatures.dlna.org: DLNA.ORG_OP=00;DLNA.ORG_CI=0;DLNA.ORG_FLAGS=01700000000000000000000000000000\r\n"
                + "Connection: close\r\n\r\n").getBytes(StandardCharsets.US_ASCII));
        if (head || state <= 0) return;
        if (!takeOver()) return;
        LiveTransportStream stream = new LiveTransportStream(source, sink, guest != null);
        if (video != null) {
            stream.relay(startSeconds);
            return;
        }
        // If a live MPEG-TS connection ends, rejoin the same channel without
        // closing the receiver's HTTP response. No second simultaneous player.
        while (sink.open()) {
            try { stream.relay(); }
            catch (LiveTransportStream.Unsupported e) { throw e; }
            catch (IOException e) {
                if (socket.isClosed()) throw e;
                if (state != STREAMING && !buffered) throw e;
            }
            if (!sink.open() || (state != STREAMING && !buffered)) return;
            Thread.sleep(800);
        }
    }
}
