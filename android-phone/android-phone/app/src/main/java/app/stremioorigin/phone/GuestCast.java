package app.stremioorigin.phone;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.security.*;
import java.security.cert.CertificateFactory;
import java.security.cert.Certificate;
import java.util.Arrays;
import java.util.concurrent.ArrayBlockingQueue;
import java.util.concurrent.TimeUnit;
import javax.crypto.Mac;
import javax.crypto.spec.SecretKeySpec;
import javax.net.ssl.*;

/**
 * QR is the out-of-band channel. The two bootstrap requests contain no playback
 * details, URLs, codes or keys. The TV authenticates a fresh public-key pin before
 * it can connect. Only the pinned TLS tunnel carries the media capability.
 */
final class GuestCast {
    interface Scanner { String read(String challenge) throws Exception; default void cancel() {} }
    private final Scanner scanner;
    private final ArrayBlockingQueue<String> events = new ArrayBlockingQueue<>(32);
    private final String peer, local;
    private final int tvPort;
    private volatile String token;
    private boolean attached;
    private int dx, dy;
    private boolean moving;
    private volatile boolean closed;
    private int generation;
    private final byte[] random = new byte[16];

    GuestCast(String peer, int tvPort, String local, Scanner scanner) {
        this.peer = peer;
        this.tvPort = tvPort;
        this.local = local;
        this.scanner = scanner;
        new SecureRandom().nextBytes(random);
    }

    private static String hex(byte[] bytes) {
        StringBuilder out = new StringBuilder();
        for (byte b : bytes) out.append(Integer.toHexString(256 + (b & 255)).substring(1));
        return out.toString();
    }

    private static String proof(byte[] key, String message) throws GeneralSecurityException {
        Mac hmac = Mac.getInstance("HmacSHA256");
        hmac.init(new SecretKeySpec(key, "HmacSHA256"));
        return hex(hmac.doFinal(message.getBytes(StandardCharsets.US_ASCII)));
    }

    private void bootstrap(String path) throws IOException {
        if (closed) throw new IOException();
        URL url = new URL("http", peer, tvPort, "/guest/" + path);
        HttpURLConnection c = (HttpURLConnection) url.openConnection(Proxy.NO_PROXY);
        try {
            c.setConnectTimeout(3000);
            c.setReadTimeout(5000);
            c.setInstanceFollowRedirects(false);
            c.setUseCaches(false);
            c.setRequestMethod("POST");
            c.setRequestProperty("X-Origins-Cast", "1");
            c.setFixedLengthStreamingMode(0);
            c.setDoOutput(true);
            c.getOutputStream().close();
            if (c.getResponseCode() != 204) throw new IOException("Guest pairing refused");
        } finally { c.disconnect(); }
    }

    SSLServerSocket start() throws Exception {
        String challenge = hex(random);
        bootstrap(challenge);
        String qr = scanner.read(challenge);
        String prefix = "OPG1:" + challenge + ":";
        if (closed || qr == null || !qr.startsWith(prefix) || !qr.substring(prefix.length()).matches("[a-f0-9]{64}"))
            throw new IOException("QR mismatch");
        byte[] key = qr.substring(prefix.length()).getBytes(StandardCharsets.US_ASCII);
        SSLServerSocket listener = null;
        try {
            KeyPairGenerator g = KeyPairGenerator.getInstance("RSA");
            g.initialize(2048);
            KeyPair pair = g.generateKeyPair();
            Certificate cert = CertificateFactory.getInstance("X.509").generateCertificate(
                    new ByteArrayInputStream(CastCertificate.selfSigned(pair)));
            KeyStore store = KeyStore.getInstance(KeyStore.getDefaultType());
            store.load(null, null);
            char[] password = new char[0];
            store.setKeyEntry("guest", pair.getPrivate(), password, new Certificate[]{cert});
            KeyManagerFactory km = KeyManagerFactory.getInstance(KeyManagerFactory.getDefaultAlgorithm());
            km.init(store, password);
            SSLContext context = SSLContext.getInstance("TLS");
            context.init(km.getKeyManagers(), null, new SecureRandom());
            listener = (SSLServerSocket) context.getServerSocketFactory()
                    .createServerSocket(0, 6, InetAddress.getByName(local));
            listener.setEnabledProtocols(Arrays.asList(listener.getSupportedProtocols()).contains("TLSv1.3")
                    ? new String[]{"TLSv1.3", "TLSv1.2"} : new String[]{"TLSv1.2"});
            String pin = hex(MessageDigest.getInstance("SHA-256").digest(pair.getPublic().getEncoded()));
            String binding = challenge + "/" + listener.getLocalPort() + "/" + pin;
            token = proof(key, "origins-media/" + binding);
            bootstrap(binding + "/" + proof(key, "origins-pin/" + binding));
            return listener;
        } catch (Exception e) {
            if (listener != null) listener.close();
            throw e;
        } finally { Arrays.fill(key, (byte)0); }
    }

    synchronized String path(String extension, int start, boolean live) {
        String name = "v" + (++generation) + "." + extension;
        events.clear();
        moving = false;
        dx = dy = 0;
        events.offer("open " + name + " " + Math.max(0, start) + " " + (live ? 1 : 0));
        return "/" + token + "/" + name;
    }

    synchronized void pointer(int x, int y) {
        if (x == 0 && y == 0) {
            flushMovement();
            events.offer("click");
        } else {
            dx = Math.min(512, Math.max(-512, dx + x));
            dy = Math.min(512, Math.max(-512, dy + y));
            if (!moving) moving = events.offer("move");
        }
    }

    private synchronized void flushMovement() {
        moving = false;
        if (dx != 0 || dy != 0) {
            events.offer("pointer " + dx + " " + dy);
            dx = dy = 0;
        }
    }

    synchronized void action(int command) {
        flushMovement();
        if (command == 2) events.offer("pause");
        if (command == 3) events.offer("play");
        if (command == 4) events.offer("back");
        if (command == 5) events.offer("forward");
    }

    synchronized boolean attach(String line) {
        if (attached || closed || token == null || !line.equals("GET /" + token + "/events HTTP/1.1")) return false;
        attached = true;
        return true;
    }

    void listen(OutputStream out) throws IOException, InterruptedException {
        out.write("HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\nConnection: close\r\nCache-Control: no-store\r\n\r\n"
                .getBytes(StandardCharsets.US_ASCII));
        while (!closed) {
            String event = events.poll(3, TimeUnit.SECONDS);
            if ("move".equals(event)) { flushMovement(); continue; }
            out.write(((event == null ? "ping" : event) + "\n").getBytes(StandardCharsets.US_ASCII));
            out.flush();
        }
    }

    synchronized void stop() {
        closed = true;
        token = null;
        scanner.cancel();
        events.clear();
        events.offer("stop");
    }
}
