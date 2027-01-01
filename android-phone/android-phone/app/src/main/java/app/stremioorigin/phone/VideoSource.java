package app.stremioorigin.phone;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.regex.Matcher;
import java.util.regex.Pattern;

/** A single selected on-demand title. All network reads terminate at the phone's
 * registered proxy. Only validated media and locally generated headers go out. */
final class VideoSource {
    private static final Pattern CONTENT = Pattern.compile("bytes (\\d+)-(\\d+)/(\\d+)");
    private static final Pattern RANGE = Pattern.compile("(?i)bytes=([0-9]*)-([0-9]*)");
    private final URL proxy;
    final DlnaTransport.Format format;
    final long length;
    final boolean seekable;

    private final boolean secure;

    VideoSource(String local, boolean secure) throws IOException {
        this.secure = secure;
        proxy = LiveTransportStream.phoneProxy(local);
        HttpURLConnection c = open(proxy.getPath().endsWith(".m3u8") ? null : "bytes=0-4095");
        try (InputStream in = c.getInputStream()) {
            byte[] b = new byte[16];
            new DataInputStream(in).readFully(b);
            if (new String(b, 0, 7, StandardCharsets.US_ASCII).equals("#EXTM3U")) {
                format = DlnaTransport.Format.VIDEO;
                length = -1;
                seekable = false;
                return;
            }
            format = container(b);
            seekable = c.getResponseCode() == 206;
            if (seekable) {
                Matcher m = CONTENT.matcher(header(c, "Content-Range"));
                if (!m.matches() || number(m.group(1)) != 0) throw new IOException("Invalid range");
                length = number(m.group(3));
                if (number(m.group(2)) != Math.min(4095, length - 1)) throw new IOException("Short probe");
            } else length = number(header(c, "Content-Length"));
            if (length < b.length) throw new IOException("Missing media length");
        } finally { c.disconnect(); }
    }

    private static String header(HttpURLConnection c, String key) {
        String value = c.getHeaderField(key);
        return value == null ? "" : value.trim();
    }

    private static long number(String text) throws IOException {
        try { return Long.parseLong(text); }
        catch (NumberFormatException e) { throw new IOException("Invalid size"); }
    }

    private HttpURLConnection open(String range) throws IOException {
        HttpURLConnection c = (HttpURLConnection) proxy.openConnection(Proxy.NO_PROXY);
        if (secure) c.setRequestProperty("X-Origins-Private", "1");
        c.setUseCaches(false);
        c.setInstanceFollowRedirects(false);
        c.setConnectTimeout(2000);
        c.setReadTimeout(15000);
        c.setRequestProperty("Accept-Encoding", "identity");
        if (range != null) c.setRequestProperty("Range", range);
        try {
            int code = c.getResponseCode();
            if (code != 200 && code != 206) throw new IOException("Video unavailable");
            return c;
        } catch (IOException e) { c.disconnect(); throw e; }
    }

    private static DlnaTransport.Format container(byte[] data) throws IOException {
        String magic = new String(data, StandardCharsets.ISO_8859_1);
        if (magic.startsWith("ftyp", 4) || magic.startsWith("moov", 4) || magic.startsWith("mdat", 4))
            return DlnaTransport.Format.MP4;
        if (magic.startsWith("\u001aE\u00df\u00a3")) return DlnaTransport.Format.MKV;
        if (magic.startsWith("RIFF") && magic.startsWith("AVI ", 8)) return DlnaTransport.Format.AVI;
        if (data[0] == 0x47 && (data[3] & 0x30) != 0) return DlnaTransport.Format.TS;
        throw new LiveTransportStream.Unsupported();
    }

    // Support one range at a time, including suffix reads for indexes at EOF.
    // Never pass receiver-supplied paths or raw header values upstream.
    private long[] range(String request) throws IOException {
        long[] result = null;
        for (String line : request.split("\r\n")) {
            if (!line.regionMatches(true, 0, "Range:", 0, 6)) continue;
            Matcher m = RANGE.matcher(line.substring(6).trim());
            if (result != null || !m.matches()) throw new IOException("Invalid range");
            String a = m.group(1), b = m.group(2);
            long first = a.isEmpty() ? Math.max(0, length - number(b)) : number(a);
            long last = a.isEmpty() || b.isEmpty() ? length - 1 : Math.min(length - 1, number(b));
            if (first > last) throw new IOException("Outside file");
            result = new long[]{first, last};
        }
        return result;
    }

    void serve(String request, boolean head, OutputStream out, LiveTransportStream.Sink sink,
               LiveRenderer renderer) throws IOException, InterruptedException {
        long[] part;
        try { part = seekable ? range(request) : null; }
        catch (IOException invalid) {
            out.write(("HTTP/1.1 416 Range Not Satisfiable\r\nContent-Range: bytes */" + length
                    + "\r\nContent-Length: 0\r\nConnection: close\r\n\r\n").getBytes(StandardCharsets.US_ASCII));
            return;
        }
        long count = part == null ? length : part[1] - part[0] + 1;
        String span = part == null ? "" : part[0] + "-" + part[1];
        String status = part == null ? "200 OK" : "206 Partial Content\r\nContent-Range: bytes " + span + "/" + length;
        String headers = "HTTP/1.1 " + status + "\r\nContent-Type: " + format.mime
                + "\r\nContent-Length: " + count + "\r\nAccept-Ranges: " + (seekable ? "bytes" : "none")
                + "\r\ntransferMode.dlna.org: Streaming\r\ncontentFeatures.dlna.org: DLNA.ORG_OP="
                + (seekable ? "01" : "00") + ";DLNA.ORG_CI=0;DLNA.ORG_FLAGS=01700000000000000000000000000000"
                + "\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n";
        if (head) { out.write(headers.getBytes(StandardCharsets.US_ASCII)); return; }
        if (!renderer.takeOver()) return;
        HttpURLConnection c = open(part == null ? null : "bytes=" + span);
        try (InputStream in = c.getInputStream()) {
            if (part != null && (c.getResponseCode() != 206 ||
                    !header(c, "Content-Range").equals("bytes " + span + "/" + length))) return;
            if (part == null && (c.getResponseCode() != 200 ||
                    number(header(c, "Content-Length")) != length)) return;
            String type = header(c, "Content-Type").toLowerCase(java.util.Locale.ROOT);
            if (type.startsWith("text/") || type.contains("json") || type.contains("mpegurl")) return;
            byte[] block = new byte[65536];
            if (part == null || part[0] == 0 && count >= 16) {
                new DataInputStream(in).readFully(block, 0, 16);
                if (container(block) != format) return;
                out.write(headers.getBytes(StandardCharsets.US_ASCII));
                sink.write(block, 16);
                count -= 16;
            } else out.write(headers.getBytes(StandardCharsets.US_ASCII));
            while (count > 0 && sink.open()) {
                int n = in.read(block, 0, (int) Math.min(count, block.length));
                if (n < 0) throw new EOFException();
                sink.write(block, n);
                count -= n;
            }
        } finally { c.disconnect(); }
    }
}
