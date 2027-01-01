package app.stremioorigin.phone;

import java.io.ByteArrayOutputStream;
import java.security.KeyPair;
import java.security.SecureRandom;
import java.security.Signature;

final class CastCertificate {
    /* a minimal X.509 v3 certificate, DER by hand (no library on old Androids makes one) */
    private static byte[] tlv(int tag, byte[]... parts) { ByteArrayOutputStream v = new ByteArrayOutputStream(); for (byte[] p : parts) v.write(p, 0, p.length); byte[] b = v.toByteArray();
        ByteArrayOutputStream o = new ByteArrayOutputStream(); o.write(tag); int n = b.length;
        if (n < 128) o.write(n); else if (n < 256) { o.write(0x81); o.write(n); } else { o.write(0x82); o.write(n >> 8); o.write(n & 255); }
        o.write(b, 0, n); return o.toByteArray(); }
    static byte[] selfSigned(KeyPair kp) throws Exception {
        byte[] sha256rsa = { 0x06, 0x09, 0x2a, (byte) 0x86, 0x48, (byte) 0x86, (byte) 0xf7, 0x0d, 0x01, 0x01, 0x0b }, nul = { 0x05, 0x00 }, cn = { 0x06, 0x03, 0x55, 0x04, 0x03 };
        byte[] alg = tlv(0x30, sha256rsa, nul), name = tlv(0x30, tlv(0x31, tlv(0x30, cn, tlv(0x0c, "atvremote".getBytes("UTF-8")))));
        byte[] sn = new byte[8]; new SecureRandom().nextBytes(sn); sn[0] = (byte) ((sn[0] & 0x7f) | 0x01);
        byte[] validity = tlv(0x30, tlv(0x17, "250101000000Z".getBytes("US-ASCII")), tlv(0x17, "491231235959Z".getBytes("US-ASCII")));
        byte[] tbs = tlv(0x30, tlv(0xa0, tlv(0x02, new byte[] { 2 })), tlv(0x02, sn), alg, name, validity, name, kp.getPublic().getEncoded());
        Signature s = Signature.getInstance("SHA256withRSA"); s.initSign(kp.getPrivate()); s.update(tbs); byte[] sig = s.sign();
        byte[] bits = new byte[sig.length + 1]; System.arraycopy(sig, 0, bits, 1, sig.length);
        return tlv(0x30, tbs, alg, tlv(0x03, bits));
    }

}
