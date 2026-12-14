import android.content.Context;
import android.content.ContextWrapper;
import android.content.res.AssetManager;
import android.content.res.Resources;
import android.content.res.Configuration;
import android.net.http.SslCertificate;
import android.os.Bundle;
import android.os.Looper;
import android.util.DisplayMetrics;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Paths;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.Date;

public final class SslCertificateTest {
    private static void check(boolean ok, String detail) {
        if (!ok) throw new AssertionError(detail);
    }

    private static Context context() {
        Resources resources = new Resources(new AssetManager(), new DisplayMetrics(), new Configuration());
        Resources.Theme theme = resources.newTheme();
        return new ContextWrapper(null) {
            @Override public Resources getResources() { return resources; }
            @Override public Resources.Theme getTheme() { return theme; }
            @Override public Object getSystemService(String service) { return null; }
            @Override public String getPackageName() { return "test.certificate"; }
        };
    }

    private static void layout(ScrollView view, int width, int height) {
        view.measure(View.MeasureSpec.makeMeasureSpec(width, View.MeasureSpec.EXACTLY),
                     View.MeasureSpec.makeMeasureSpec(height, View.MeasureSpec.EXACTLY));
        view.layout(0, 0, width, height);
        ViewGroup rows = (ViewGroup) view.getChildAt(0);
        check(rows.getWidth() == width && view.getHeight() == height, "certificate uses the available viewport");
        for (int i = 0; i < rows.getChildCount(); i++) {
            View row = rows.getChildAt(i);
            check(row.getWidth() > 0 && row.getRight() <= width && row.getHeight() > 0, "row fits viewport: " + i);
        }
        check(((TextView) rows.getChildAt(rows.getChildCount() - 1)).getText().toString().matches(".*([0-9A-F]{2}:){19}[0-9A-F]{2}"),
            "last row shows a SHA-1 fingerprint");
        if (width > height) {
            check(rows.getHeight() > height, "short landscape viewport requires scrolling");
            view.scrollTo(0, rows.getHeight());
            check(view.getScrollY() > 0 && view.getScrollY() + height >= rows.getHeight(), "last row can be reached");
        }
    }

    public static void main(String[] args) throws Exception {
        X509Certificate source;
        try (InputStream pem = Files.newInputStream(Paths.get(args[0]))) {
            source = (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(pem);
        }
        SslCertificate certificate = new SslCertificate(source);
        check("Parity Fixture".equals(certificate.getIssuedTo().getCName()), "subject common name");
        check("Megler".equals(certificate.getIssuedBy().getOName()), "issuer organization");
        Date original = source.getNotAfter();
        certificate.getValidNotAfterDate().setTime(0);
        check(original.equals(certificate.getValidNotAfterDate()), "validity getter returns a defensive copy");
        Bundle state = SslCertificate.saveState(certificate);
        SslCertificate restored = SslCertificate.restoreState(state);
        check(source.equals(restored.getX509Certificate()) && original.equals(restored.getValidNotAfterDate()),
            "real DER and dates survive state round trip");
        state.putByteArray("x509-certificate", new byte[] {1, 2, 3});
        restored = SslCertificate.restoreState(state);
        check(restored.getX509Certificate() == null && "Parity Fixture".equals(restored.getIssuedTo().getCName()),
            "invalid DER retains metadata");
        SslCertificate.DName quoted = new SslCertificate.DName(certificate, "CN=\"Doe, Jane\"+OU=Team,O=First\\, Second");
        check("Doe, Jane".equals(quoted.getCName()) && "Team".equals(quoted.getUName()) && "First, Second".equals(quoted.getOName()),
            "quoted and escaped name parts");
        Looper.prepareMainLooper();
        ScrollView view = (ScrollView) certificate.inflateCertificateView(context());
        layout(view, 360, 640);
        layout(view, 720, 160);
    }
}
