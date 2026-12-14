import android.os.PersistableBundle;
import java.io.StringReader;
import java.io.StringWriter;
import java.util.Arrays;
import org.xmlpull.v1.XmlPullParser;
import org.xmlpull.v1.XmlPullParserException;
import org.xmlpull.v1.XmlPullParserFactory;
import org.xmlpull.v1.XmlSerializer;

public final class PersistableXmlTest {
    private static void check(boolean ok, String message) {
        if (!ok) throw new AssertionError(message);
    }

    private static XmlPullParser parser(String xml) throws Exception {
        XmlPullParser in = XmlPullParserFactory.newInstance().newPullParser();
        in.setInput(new StringReader(xml));
        in.nextTag();
        return in;
    }

    private static void rejected(String xml) throws Exception {
        try {
            PersistableBundle.restoreFromXml(parser(xml));
        } catch (XmlPullParserException expected) {
            return;
        }
        throw new AssertionError("accepted malformed XML: " + xml);
    }

    public static void main(String[] args) throws Exception {
        XmlPullParser in = parser("<document><entry><boolean name='dismissed' value='true'/>"
                + "<null name='optional'/><int-array name='items' num='2'><item value='-2'/><item value='3'/></int-array>"
                + "<pbundle_as_map name='nested'><string name='text'>a &amp; b</string></pbundle_as_map>"
                + "</entry><next/></document>");
        in.nextTag();
        PersistableBundle parsed = PersistableBundle.restoreFromXml(in);
        check(parsed.getBoolean("dismissed") && parsed.containsKey("optional") && parsed.get("optional") == null,
                "scalar and explicit null");
        check(Arrays.equals(parsed.getIntArray("items"), new int[] {-2, 3}), "typed array");
        check("a & b".equals(parsed.getPersistableBundle("nested").getString("text")), "nested escaped string");
        check(in.getEventType() == XmlPullParser.END_TAG && "entry".equals(in.getName())
                && in.nextTag() == XmlPullParser.START_TAG && "next".equals(in.getName()), "parser stops at its boundary");

        parsed.putStringArray("words", new String[] {"", "<value>", null});
        parsed.putLong("number", 3000000000L);
        StringWriter xml = new StringWriter();
        XmlSerializer out = XmlPullParserFactory.newInstance().newSerializer();
        out.setOutput(xml);
        out.startTag(null, "entry");
        parsed.saveToXml(out);
        out.endTag(null, "entry");
        out.endDocument();
        PersistableBundle roundTrip = PersistableBundle.restoreFromXml(parser(xml.toString()));
        check(Arrays.equals(parsed.getStringArray("words"), roundTrip.getStringArray("words"))
                && roundTrip.getLong("number") == 3000000000L && roundTrip.containsKey("optional"), "XML round trip");
        rejected("<entry><int name='n' value='bad'/></entry>");
        rejected("<entry><int-array name='n' num='2'><item value='3'/></int-array></entry>");
    }
}
