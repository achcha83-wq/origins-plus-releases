package app.stremioorigin.phone;

import java.io.*;
import java.net.*;
import java.nio.charset.StandardCharsets;
import java.util.Locale;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.xml.parsers.DocumentBuilderFactory;
import org.w3c.dom.*;

/** Android's direct media handoff. Only the selected LAN peer may receive control messages. */
final class DlnaTransport {
    /** An explicit refusal must remain distinct from a lost HTTP response. */
    static final class Rejected extends IOException {
        final int http, code;
        Rejected(int http, String response) {
            this.http = http;
            Matcher match = ERROR.matcher(response);
            code = match.find() ? Integer.parseInt(match.group(1)) : 0;
        }

        boolean busy() { return code == 701 || code == 715 || http == 503; }
        boolean format() {
            return code == 402 || code == 501 || code == 600 || code == 601 ||
                    code == 704 || code == 714 || code == 716 ||
                    (code == 0 && (http == 400 || http == 415 || http == 500));
        }
    }

    // Never log or return the XML: error descriptions can echo the private link.
    private static final Pattern ERROR = Pattern.compile(
            "<(?:[\\w.-]+:)?errorCode\\b[^>]*>\\s*([1-9][0-9]{2})\\s*<");
    private static final Pattern FAULT = Pattern.compile("<(?:[\\w.-]+:)?Fault\\b");
    private static final Pattern URI = Pattern.compile(
            "<(?:[\\w.-]+:)?CurrentURI\\b[^>]*>\\s*([^<\\s]+)\\s*<");

    enum Format {
        BROADCAST("video/mpeg", "ts"), VIDEO("video/mp2t", "ts"), AUTO("video/mpeg", "ts"),
        MP4("video/mp4", "mp4"), MKV("video/x-matroska", "mkv"),
        AVI("video/x-msvideo", "avi"), TS("video/mp2t", "ts");
        final String mime, extension;
        Format(String mime, String extension) { this.mime = mime; this.extension = extension; }
    }
    private static final String AV = "urn:schemas-upnp-org:service:AVTransport:";
    private final URL control;
    private final String service;

    private DlnaTransport(URL control, String service) {
        this.control = control;
        this.service = service;
    }

    static URL endpoint(String address, URL base, String value) throws IOException {
        URL url = new URL(base, value.trim());
        if (!url.getProtocol().equals("http") || !address.equals(url.getHost())
                || url.getUserInfo() != null || url.getRef() != null
                || url.getPort() == 0 || url.getPort() > 65535
                || value.indexOf('\\') >= 0 || value.indexOf('\n') >= 0 || value.indexOf('\r') >= 0)
            throw new IOException("Invalid renderer address");
        return url;
    }

    static String read(InputStream in, int limit) throws IOException {
        ByteArrayOutputStream out = new ByteArrayOutputStream();
        byte[] bytes = new byte[4096];
        for (int n; (n = in.read(bytes)) >= 0;) {
            if (n > limit - out.size()) throw new IOException("Response too large");
            out.write(bytes, 0, n);
        }
        return out.toString("UTF-8");
    }

    private static String tag(Element node, String name) {
        Node n = node.getElementsByTagNameNS("*", name).item(0);
        return n == null ? "" : n.getTextContent().trim();
    }

    static DlnaTransport find(String address, String location) throws IOException {
        URL url = endpoint(address, null, location);
        String xml = request(url, null, null);
        if (xml.indexOf('\0') >= 0 || xml.toUpperCase(Locale.ROOT).contains("<!DOCTYPE"))
            throw new IOException("Invalid device description");
        Element root;
        try {
            DocumentBuilderFactory f = DocumentBuilderFactory.newInstance();
            f.setNamespaceAware(true);
            f.setExpandEntityReferences(false);
            root = f.newDocumentBuilder().parse(new org.xml.sax.InputSource(new StringReader(xml))).getDocumentElement();
        } catch (Exception e) {
            throw new IOException("Invalid device description");
        }
        String base = tag(root, "URLBase");
        if (!base.isEmpty()) url = endpoint(address, url, base);
        NodeList services = root.getElementsByTagNameNS("*", "service");
        for (int i = 0; i < services.getLength(); i++) {
            Element node = (Element) services.item(i);
            String type = tag(node, "serviceType");
            String path = tag(node, "controlURL");
            if (type.matches(AV + "[1-9][0-9]?") && !path.isEmpty())
                return new DlnaTransport(endpoint(address, url, path), type);
        }
        throw new IOException("No AVTransport");
    }

    // If the network suppressed multicast, ask only the selected TV directly.
    static DlnaTransport discover(String peer, String local) throws IOException {
        InetAddress tv = InetAddress.getByName(peer);
        try (DatagramSocket socket = new DatagramSocket(0, InetAddress.getByName(local))) {
            for (String device : new String[]{"device:MediaRenderer:1", "service:AVTransport:1"}) {
                String query = "M-SEARCH * HTTP/1.1\r\nHOST: 239.255.255.250:1900\r\n"
                        + "MAN: \"ssdp:discover\"\r\nMX: 1\r\nST: urn:schemas-upnp-org:" + device + "\r\n\r\n";
                byte[] data = query.getBytes(StandardCharsets.US_ASCII);
                socket.send(new DatagramPacket(data, data.length, tv, 1900));
            }
            long until = System.nanoTime() + 1800000000L;
            socket.setSoTimeout(1800);
            while (System.nanoTime() < until) {
                DatagramPacket response = new DatagramPacket(new byte[4096], 4096);
                socket.receive(response);
                if (!tv.equals(response.getAddress())) continue;
                String text = new String(response.getData(), 0, response.getLength(), StandardCharsets.US_ASCII);
                for (String line : text.split("\n"))
                    if (line.regionMatches(true, 0, "location:", 0, 9))
                        return find(peer, line.substring(9).trim());
            }
        }
        throw new IOException("No renderer on this TV");
    }

    private static String request(URL url, String action, String payload) throws IOException {
        HttpURLConnection c = (HttpURLConnection) url.openConnection(Proxy.NO_PROXY);
        try {
            c.setInstanceFollowRedirects(false);
            c.setConnectTimeout(2500);
            c.setReadTimeout(action == null ? 2500 : 6500);
            c.setUseCaches(false);
            if (action != null) {
                byte[] data = payload.getBytes(StandardCharsets.UTF_8);
                c.setRequestMethod("POST");
                c.setRequestProperty("Connection", "close");
                c.setRequestProperty("Content-Type", "text/xml; charset=\"utf-8\"");
                c.setRequestProperty("SOAPACTION", "\"" + action + "\"");
                c.setDoOutput(true);
                c.setFixedLengthStreamingMode(data.length);
                try (OutputStream out = c.getOutputStream()) { out.write(data); }
            }
            int status = c.getResponseCode();
            if (status < 100) throw new IOException("Missing TV reply");
            if (status / 100 != 2) {
                String fault = "";
                // UPnP returns the useful AVTransport code inside HTTP 500.
                if (status == 500) {
                    try (InputStream in = c.getErrorStream()) {
                        if (in != null) fault = read(in, 32 * 1024);
                    } catch (IOException ignored) { /* Keep the HTTP status. */ }
                }
                throw new Rejected(status, fault);
            }
            try (InputStream in = c.getInputStream()) { return read(in, 256 * 1024); }
        } finally { c.disconnect(); }
    }

    private String command(String action, String args) throws IOException {
        String body = "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
                + "<s:Envelope xmlns:s=\"http://schemas.xmlsoap.org/soap/envelope/\""
                + " s:encodingStyle=\"http://schemas.xmlsoap.org/soap/encoding/\"><s:Body>"
                + "<u:" + action + " xmlns:u=\"" + service + "\"><InstanceID>0</InstanceID>"
                + args + "</u:" + action + "></s:Body></s:Envelope>";
        String result = request(control, service + "#" + action, body);
        if (FAULT.matcher(result).find()) throw new Rejected(200, result);
        return result;
    }

    void select(String link, Format format) throws IOException {
        select(link, format, false);
    }

    void select(String link, Format format, boolean onDemand) throws IOException {
        // link is generated locally from IPv4, port and random hexadecimal token only.
        String item = "<DIDL-Lite xmlns=\"urn:schemas-upnp-org:metadata-1-0/DIDL-Lite/\""
                + " xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:upnp=\"urn:schemas-upnp-org:metadata-1-0/upnp/\">"
                + "<item id=\"1\" parentID=\"0\" restricted=\"1\"><dc:title>" + (onDemand ? "Video" : "Live TV") + "</dc:title>"
                + "<upnp:class>object.item.videoItem" + (format == Format.BROADCAST ? ".videoBroadcast" : "")
                + "</upnp:class><res protocolInfo=\"http-get:*:" + format.mime + ":*\">"
                + link + "</res></item></DIDL-Lite>";
        if (format == Format.AUTO) item = "";
        command("SetAVTransportURI", "<CurrentURI>" + link + "</CurrentURI><CurrentURIMetaData>"
                + item.replace("<", "&lt;").replace(">", "&gt;") + "</CurrentURIMetaData>");
    }

    // After a disconnect a renderer can retain the previous, now revoked
    // session. Only stop a matching old relay from this phone, never other media.
    boolean staleRelay(String local, String link) throws IOException {
        Matcher uri = URI.matcher(command("GetMediaInfo", ""));
        if (!uri.find()) return false;
        String current = uri.group(1);
        String prefix = "http://" + local + ":";
        return !current.equals(link) && current.startsWith(prefix) &&
                current.substring(prefix.length()).matches("[0-9]{1,5}/[0-9a-f]{48}/live\\.ts");
    }

    boolean owns(String link) throws IOException {
        Matcher uri = URI.matcher(command("GetMediaInfo", ""));
        return uri.find() && uri.group(1).equals(link);
    }

    private static final Pattern STATE = Pattern.compile(
            "<(?:[\\w.-]+:)?CurrentTransportState\\b[^>]*>\\s*([A-Z_]+)\\s*<");
    private static final Pattern POSITION = Pattern.compile(
            "<(?:[\\w.-]+:)?RelTime\\b[^>]*>\\s*(\\d{1,3}):(\\d\\d):(\\d\\d)");

    String state() throws IOException {
        Matcher m = STATE.matcher(command("GetTransportInfo", ""));
        return m.find() ? m.group(1) : "";
    }

    void jump(int delta) throws IOException {
        Matcher m = POSITION.matcher(command("GetPositionInfo", ""));
        if (!m.find()) throw new IOException("No position");
        seek(Integer.parseInt(m.group(1)) * 3600 + Integer.parseInt(m.group(2)) * 60
                + Integer.parseInt(m.group(3)) + delta);
    }

    void seek(int seconds) throws IOException {
        int s = Math.max(0, seconds);
        String target = String.format(Locale.ROOT, "%02d:%02d:%02d", s / 3600, s / 60 % 60, s % 60);
        command("Seek", "<Unit>REL_TIME</Unit><Target>" + target + "</Target>");
    }

    void pause() throws IOException { command("Pause", ""); }
    void stop() throws IOException { command("Stop", ""); }
    void play() throws IOException { command("Play", "<Speed>1</Speed>"); }
}
