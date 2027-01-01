package app.stremioorigin.phone;

import java.io.*;
import java.net.*;
import java.util.ArrayList;
import java.util.List;

/** Reads one registered, loopback-only channel. No provider response headers,
 * playlist text, URLs, keys or HTTP errors are passed to the TV. */
final class LiveTransportStream {
    interface Sink {
        boolean open();
        void write(byte[] packets, int count) throws IOException;
    }
    static final class Unsupported extends IOException {}
    private final URL source;
    private final String prefix;
    private final Sink sink;
    private final boolean secure;

    LiveTransportStream(String local, Sink sink) throws IOException {
        this(local, sink, false);
    }

    LiveTransportStream(String local, Sink sink, boolean secure) throws IOException {
        this.secure = secure;
        source = phoneProxy(local);
        prefix = local.substring(0, local.indexOf('/', local.indexOf("/s/") + 3)) + "/u/";
        this.sink = sink;
    }

    static URL phoneProxy(String local) throws IOException {
        URL source = new URL(local);
        String path = source.getPath();
        if (!"http".equals(source.getProtocol()) || !"127.0.0.1".equals(source.getHost())
                || source.getPort() <= 0 || source.getUserInfo() != null
                || !path.matches("/s/[0-9]+/[^/]*")) throw new IOException("Expected phone proxy");
        return source;
    }

    private HttpURLConnection connect(URL url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) url.openConnection(Proxy.NO_PROXY);
        if (secure) c.setRequestProperty("X-Origins-Private", "1");
        c.setUseCaches(false);
        c.setInstanceFollowRedirects(false);
        c.setConnectTimeout(2000);
        c.setReadTimeout(10000);
        try {
            if (c.getResponseCode() / 100 != 2) throw new IOException("Channel unavailable");
            return c;
        } catch (IOException e) { c.disconnect(); throw e; }
    }

    private static boolean playlist(BufferedInputStream in) throws IOException {
        in.mark(16);
        int first = in.read();
        in.reset();
        if (first < 0) throw new EOFException();
        return first == '#';
    }

    // Preserve packet boundaries across arbitrary input reads. Never relay an
    // error page, a playlist, encrypted segments or a non-TS video container.
    private void packets(InputStream in) throws IOException {
        byte[] block = new byte[188 * 160];
        int carry = 0;
        boolean started = false;
        while (sink.open()) {
            int n = in.read(block, carry, block.length - carry);
            if (n < 0) {
                if (!started) throw new EOFException();
                return;
            }
            carry += n;
            if (!started && carry < 188 * 3) continue;
            int size = carry - carry % 188;
            if (size == 0) continue;
            for (int i = 0; i < size; i += 188)
                if (block[i] != 0x47 || (block[i + 3] & 0x30) == 0) throw new Unsupported();
            sink.write(block, size);
            started = true;
            carry -= size;
            if (carry > 0) System.arraycopy(block, size, block, 0, carry);
        }
    }

    private URL child(String value) throws IOException {
        if (!value.startsWith(prefix) || value.length() > 8100) throw new Unsupported();
        return new URL(value);
    }

    void relay() throws IOException, InterruptedException {
        relay(-1);
    }

    // On-demand HLS starts at the segment containing the phone's playhead.
    // Never join a film at the live edge or replay it after ENDLIST.
    void relay(int startSeconds) throws IOException, InterruptedException {
        URL url = source;
        long next = -1;
        String last = null;
        int depth = 0;
        while (sink.open()) {
            String list;
            HttpURLConnection c = connect(url);
            try (BufferedInputStream input = new BufferedInputStream(c.getInputStream(), 32768)) {
                if (!playlist(input)) { packets(input); return; }
                list = DlnaTransport.read(input, 512 * 1024);
            } finally { c.disconnect(); }
            if (!list.startsWith("#EXTM3U")) throw new Unsupported();
            boolean master = false;
            long sequence = -1;
            List<String> parts = new ArrayList<>();
            double elapsed = 0;
            int resume = 0;
            for (String line : list.split("\n")) {
                line = line.trim();
                if (line.startsWith("#EXT-X-STREAM-INF:")) master = true;
                if (startSeconds >= 0 && line.startsWith("#EXTINF:")) {
                    try { elapsed += Double.parseDouble(line.substring(8).split(",", 2)[0]); }
                    catch (NumberFormatException e) { throw new Unsupported(); }
                    if (elapsed <= startSeconds) resume++;
                }
                if (line.startsWith("#EXT-X-MEDIA-SEQUENCE:")) {
                    try { sequence = Long.parseLong(line.substring(line.indexOf(':') + 1).trim()); }
                    catch (NumberFormatException e) { throw new Unsupported(); }
                }
                if (line.startsWith("#EXT-X-MAP:") || line.startsWith("#EXT-X-BYTERANGE:")
                        || (line.startsWith("#EXT-X-KEY:") && !line.contains("METHOD=NONE")))
                    throw new Unsupported();
                if (!line.isEmpty() && !line.startsWith("#")) parts.add(line);
            }
            if (parts.isEmpty()) throw new Unsupported();
            if (master) {
                if (++depth > 2) throw new Unsupported();
                url = child(parts.get(0));
                continue;
            }
            int first = startSeconds >= 0 ? Math.min(parts.size() - 1, resume) : Math.max(0, parts.size() - 3);
            if (sequence >= 0 && next >= 0) first = (int) Math.max(0, Math.min(parts.size(), next - sequence));
            else if (last != null && parts.contains(last)) first = parts.indexOf(last) + 1;
            for (int i = first; i < parts.size() && sink.open(); i++) {
                HttpURLConnection segment = connect(child(parts.get(i)));
                try (InputStream in = segment.getInputStream()) { packets(in); }
                finally { segment.disconnect(); }
                last = parts.get(i);
                if (sequence >= 0) next = sequence + i + 1;
            }
            if (list.contains("#EXT-X-ENDLIST")) return;
            Thread.sleep(900);
        }
    }
}
