// Overlay of core/framework/gen-src/android/net/http/SslCertificate.java (tools/build-framework.sh): Android's SslCertificate,
// in place of the generated stub.
//
// Why. The stub kept nothing: a certificate made from an X509Certificate had no subject, no issuer and no dates, and
// getIssuedTo() was null. Android's own Settings (AOSP 9) names each authority of Trusted credentials by its certificate's
// subject (TrustedCredentialsSettings.CertHolder: new SslCertificate(cert).getIssuedTo().getCName()), and its loader ended
// on the null; a tap on one shows inflateCertificateView. An app's WebView gives its SSL errors' certificates as these too.
//
// What. As Android's: the subject and the issuer as DNames (the distinguished name, and its first CN, O and OU), the
// validity dates (copies), the X509Certificate it was made from; saveState and restoreState through a Bundle (the names,
// the dates as Android writes them, the certificate's DER); toString "Issued to: ...;\nIssued by: ...;\n". The view
// (inflateCertificateView) is made in code with the platform's own words for its labels (framework-res, as Android's
// layout ssl_certificate has them): issued to and by, the validity, the SHA-256 and SHA-1 fingerprints.
package android.net.http;

@SuppressWarnings({"unchecked", "rawtypes", "deprecation"})
public class SslCertificate {
    private static final String ISSUED_TO = "issued-to", ISSUED_BY = "issued-by", VALID_NOT_BEFORE = "valid-not-before",
            VALID_NOT_AFTER = "valid-not-after", X509_CERTIFICATE = "x509-certificate";
    private static final String ISO_8601_DATE_FORMAT = "yyyy-MM-dd HH:mm:ssZ";

    private final java.security.cert.X509Certificate mX509Certificate;
    private final DName mIssuedTo, mIssuedBy;
    private final java.util.Date mValidNotBefore, mValidNotAfter;

    public SslCertificate(java.lang.String issuedTo, java.lang.String issuedBy, java.lang.String validNotBefore, java.lang.String validNotAfter) {
        this(issuedTo, issuedBy, parseDate(validNotBefore), parseDate(validNotAfter), null);
    }
    public SslCertificate(java.lang.String issuedTo, java.lang.String issuedBy, java.util.Date validNotBefore, java.util.Date validNotAfter) {
        this(issuedTo, issuedBy, validNotBefore, validNotAfter, null);
    }
    public SslCertificate(java.security.cert.X509Certificate certificate) {
        this(certificate.getSubjectDN().getName(), certificate.getIssuerDN().getName(), certificate.getNotBefore(), certificate.getNotAfter(), certificate);
    }
    private SslCertificate(String issuedTo, String issuedBy, java.util.Date validNotBefore, java.util.Date validNotAfter,
                           java.security.cert.X509Certificate certificate) {
        mIssuedTo = new DName(this, issuedTo);
        mIssuedBy = new DName(this, issuedBy);
        mValidNotBefore = copy(validNotBefore);
        mValidNotAfter = copy(validNotAfter);
        mX509Certificate = certificate;
    }

    public static android.os.Bundle saveState(android.net.http.SslCertificate certificate) {
        if (certificate == null) return null;
        android.os.Bundle b = new android.os.Bundle();
        b.putString(ISSUED_TO, certificate.getIssuedTo().getDName());
        b.putString(ISSUED_BY, certificate.getIssuedBy().getDName());
        b.putString(VALID_NOT_BEFORE, certificate.getValidNotBefore());
        b.putString(VALID_NOT_AFTER, certificate.getValidNotAfter());
        java.security.cert.X509Certificate x = certificate.mX509Certificate;
        if (x != null) {
            try { b.putByteArray(X509_CERTIFICATE, x.getEncoded()); }
            catch (java.security.cert.CertificateEncodingException e) {
                android.util.Log.w("SslCertificate", "Could not save DER certificate", e);
            }
        }
        return b;
    }
    public static android.net.http.SslCertificate restoreState(android.os.Bundle bundle) {
        if (bundle == null) return null;
        java.security.cert.X509Certificate x = null;
        byte[] bytes = bundle.getByteArray(X509_CERTIFICATE);
        if (bytes != null) {
            try {
                x = (java.security.cert.X509Certificate) java.security.cert.CertificateFactory.getInstance("X.509")
                        .generateCertificate(new java.io.ByteArrayInputStream(bytes));
            } catch (java.security.cert.CertificateException e) {
                android.util.Log.w("SslCertificate", "Could not restore DER certificate", e);
            }
        }
        return new SslCertificate(bundle.getString(ISSUED_TO), bundle.getString(ISSUED_BY), parseDate(bundle.getString(VALID_NOT_BEFORE)),
                parseDate(bundle.getString(VALID_NOT_AFTER)), x);
    }

    public android.net.http.SslCertificate.DName getIssuedBy() { return mIssuedBy; }
    public android.net.http.SslCertificate.DName getIssuedTo() { return mIssuedTo; }
    public java.lang.String getValidNotAfter() { return formatDate(mValidNotAfter); }
    public java.util.Date getValidNotAfterDate() { return copy(mValidNotAfter); }
    public java.lang.String getValidNotBefore() { return formatDate(mValidNotBefore); }
    public java.util.Date getValidNotBeforeDate() { return copy(mValidNotBefore); }
    public java.security.cert.X509Certificate getX509Certificate() { return mX509Certificate; }
    @Override public java.lang.String toString() {
        return "Issued to: " + mIssuedTo.getDName() + ";\n" + "Issued by: " + mIssuedBy.getDName() + ";\n";
    }

    /** The certificate shown as Android's layout ssl_certificate shows it: who it is issued to and by, its validity, its fingerprints. */
    public android.view.View inflateCertificateView(android.content.Context context) {
        android.widget.ScrollView scroll = new android.widget.ScrollView(context);
        scroll.setFillViewport(true);
        android.widget.LinearLayout box = new android.widget.LinearLayout(context);
        box.setOrientation(android.widget.LinearLayout.VERTICAL);
        int pad = (int) (16 * context.getResources().getDisplayMetrics().density);
        box.setPadding(pad, pad / 2, pad, pad / 2);
        scroll.addView(box, new android.widget.FrameLayout.LayoutParams(
            android.view.ViewGroup.LayoutParams.MATCH_PARENT, android.view.ViewGroup.LayoutParams.WRAP_CONTENT));
        heading(context, box, word("issued_to", "Issued to:"));
        row(context, box, word("common_name", "Common name:"), mIssuedTo.getCName());
        row(context, box, word("org_name", "Organization:"), mIssuedTo.getOName());
        row(context, box, word("org_unit", "Organizational unit:"), mIssuedTo.getUName());
        if (mX509Certificate != null) row(context, box, word("serial_number", "Serial number:"), hex(mX509Certificate.getSerialNumber().toByteArray()));
        heading(context, box, word("issued_by", "Issued by:"));
        row(context, box, word("common_name", "Common name:"), mIssuedBy.getCName());
        row(context, box, word("org_name", "Organization:"), mIssuedBy.getOName());
        row(context, box, word("org_unit", "Organizational unit:"), mIssuedBy.getUName());
        heading(context, box, word("validity_period", "Validity:"));
        java.text.DateFormat df = android.text.format.DateFormat.getMediumDateFormat(context);
        row(context, box, word("issued_on", "Issued on:"), mValidNotBefore != null ? df.format(mValidNotBefore) : "");
        row(context, box, word("expires_on", "Expires on:"), mValidNotAfter != null ? df.format(mValidNotAfter) : "");
        if (mX509Certificate != null) {
            heading(context, box, word("fingerprints", "Fingerprints:"));
            row(context, box, word("sha256_fingerprint", "SHA-256 fingerprint:"), digest("SHA-256"));
            row(context, box, word("sha1_fingerprint", "SHA-1 fingerprint:"), digest("SHA-1"));
        }
        android.util.Log.i("ACL", "ACL certificate: details opened");
        return scroll;
    }

    /* The platform's own word for a label (framework-res, by its name), else English. */
    private static String word(String name, String english) {
        try {
            android.content.res.Resources r = android.content.res.Resources.getSystem();
            int id = r.getIdentifier(name, "string", "android");
            if (id != 0) return r.getString(id);
        } catch (RuntimeException ignored) {}
        return english;
    }
    private static void heading(android.content.Context c, android.widget.LinearLayout box, String text) {
        android.widget.TextView t = new android.widget.TextView(c);
        t.setText(text);
        t.setTypeface(android.graphics.Typeface.DEFAULT_BOLD);
        t.setPadding(0, (int) (12 * c.getResources().getDisplayMetrics().density), 0, 0);
        box.addView(t);
    }
    private static void row(android.content.Context c, android.widget.LinearLayout box, String label, String value) {
        android.widget.TextView t = new android.widget.TextView(c);
        t.setText(label + " " + (value != null ? value : ""));
        t.setTextIsSelectable(true);
        box.addView(t);
    }
    private String digest(String algorithm) {
        try {
            return hex(java.security.MessageDigest.getInstance(algorithm).digest(mX509Certificate.getEncoded()));
        } catch (java.security.GeneralSecurityException e) {
            android.util.Log.w("SslCertificate", "Could not compute " + algorithm + " fingerprint", e);
            return "";
        }
    }
    private static String hex(byte[] bytes) {
        StringBuilder s = new StringBuilder();
        for (int i = 0; i < bytes.length; i++) {
            if (i > 0) s.append(':');
            s.append(Character.toUpperCase(Character.forDigit((bytes[i] >> 4) & 15, 16))).append(Character.toUpperCase(Character.forDigit(bytes[i] & 15, 16)));
        }
        return s.toString();
    }

    private static java.util.Date parseDate(String string) {
        try {
            return string != null ? new java.text.SimpleDateFormat(ISO_8601_DATE_FORMAT, java.util.Locale.US).parse(string) : null;
        } catch (java.text.ParseException e) {
            return null;
        }
    }
    private static String formatDate(java.util.Date date) {
        return date != null ? new java.text.SimpleDateFormat(ISO_8601_DATE_FORMAT, java.util.Locale.US).format(date) : "";
    }
    private static java.util.Date copy(java.util.Date date) {
        return date != null ? (java.util.Date) date.clone() : null;
    }

    SslCertificate() { this(null, null, (java.util.Date) null, null, null); }

    /** A distinguished name and its first common name (CN), organization (O) and organizational unit (OU); "" for each it has not. */
    public static class DName {
        private final String mDName;
        private String mCName, mOName, mUName;
        public DName(android.net.http.SslCertificate certificate, java.lang.String dName) {
            mDName = dName;
            if (dName == null) return;
            for (String[] av : parse(dName)) {
                String key = av[0].trim().toUpperCase(java.util.Locale.ROOT), value = av[1];
                if ((key.equals("CN") || key.equals("2.5.4.3") || key.equals("OID.2.5.4.3")) && mCName == null) mCName = value;
                else if ((key.equals("O") || key.equals("2.5.4.10") || key.equals("OID.2.5.4.10")) && mOName == null) mOName = value;
                else if ((key.equals("OU") || key.equals("2.5.4.11") || key.equals("OID.2.5.4.11")) && mUName == null) mUName = value;
            }
        }
        public java.lang.String getCName() { return mCName != null ? mCName : ""; }
        public java.lang.String getDName() { return mDName != null ? mDName : ""; }
        public java.lang.String getOName() { return mOName != null ? mOName : ""; }
        public java.lang.String getUName() { return mUName != null ? mUName : ""; }
        DName() { this((android.net.http.SslCertificate) null, (java.lang.String) null); }

        /* The attributes of an RFC 2253 or 1779 name, in order: type and value, the value unquoted and unescaped. */
        private static java.util.List<String[]> parse(String dn) {
            java.util.ArrayList<String[]> out = new java.util.ArrayList<>();
            StringBuilder key = new StringBuilder(), value = new StringBuilder();
            boolean inValue = false, quoted = false;
            for (int i = 0; i < dn.length(); i++) {
                char ch = dn.charAt(i);
                if (!inValue) {
                    if (ch == '=') inValue = true;
                    else if (ch != ',' && ch != ';' && ch != '+') key.append(ch);
                    continue;
                }
                if (ch == '\\' && i + 1 < dn.length()) { value.append(dn.charAt(++i)); continue; }
                if (ch == '"') { quoted = !quoted; continue; }
                if (!quoted && (ch == ',' || ch == ';' || ch == '+')) {
                    out.add(new String[] { key.toString(), value.toString().trim() });
                    key.setLength(0);
                    value.setLength(0);
                    inValue = false;
                    continue;
                }
                value.append(ch);
            }
            if (inValue) out.add(new String[] { key.toString(), value.toString().trim() });
            return out;
        }
    }
}
