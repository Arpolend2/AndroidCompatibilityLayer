import android.content.IntentFilter;
import android.net.Uri;
import android.os.PatternMatcher;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Iterator;
import java.util.List;

public final class IntentFilterIteratorsTest {
    private static <T> List<T> values(Iterator<T> iterator) {
        if (iterator == null) throw new AssertionError("Expected a populated iterator");
        List<T> values = new ArrayList<>();
        iterator.forEachRemaining(values::add);
        return values;
    }

    private static void checkPattern(int kind, String pattern, String accepted, String rejected) {
        PatternMatcher matcher = new PatternMatcher(pattern, kind);
        if (!matcher.match(accepted) || matcher.match(rejected) || matcher.match(null))
            throw new AssertionError("Unexpected match for " + pattern);
    }

    public static void main(String[] args) throws Exception {
        IntentFilter filter = new IntentFilter();
        if (filter.schemesIterator() != null || filter.typesIterator() != null
                || filter.authoritiesIterator() != null || filter.pathsIterator() != null
                || filter.schemeSpecificPartsIterator() != null || filter.meglerHasComplexDataConstraints())
            throw new AssertionError("Empty filters should have null iterators");

        filter.addDataScheme("http");
        filter.addDataScheme("https");
        if (!values(filter.schemesIterator()).equals(Arrays.asList("http", "https")))
            throw new AssertionError("The browser filter should enumerate both web schemes");
        if (filter.typesIterator() != null)
            throw new AssertionError("A scheme-only filter should have no type iterator");

        filter.addDataType("text/html");
        filter.addDataType("application/xhtml+xml");
        if (!values(filter.typesIterator()).equals(Arrays.asList("text/html", "application/xhtml+xml")))
            throw new AssertionError("The filter should enumerate both MIME types");

        filter.addDataAuthority("*.example.com", "443");
        filter.addDataAuthority(new IntentFilter.AuthorityEntry("example.org", null));
        filter.addDataPath("/docs", PatternMatcher.PATTERN_PREFIX);
        PatternMatcher part = new PatternMatcher("account", PatternMatcher.PATTERN_LITERAL);
        filter.addDataSchemeSpecificPart(part);
        IntentFilter copy = new IntentFilter(filter);
        if (!filter.meglerHasComplexDataConstraints() || !copy.meglerHasComplexDataConstraints())
            throw new AssertionError("Adding data must keep the complex-filter matching guard");
        List<IntentFilter.AuthorityEntry> authorities = values(copy.authoritiesIterator());
        if (authorities.size() != 2 || !"*.example.com".equals(authorities.get(0).getHost())
                || authorities.get(0).getPort() != 443 || authorities.get(1).getPort() != -1)
            throw new AssertionError("Authority iteration must retain the original host and optional port in order");
        PatternMatcher path = values(copy.pathsIterator()).get(0);
        if (!"/docs".equals(path.getPath()) || path.getType() != PatternMatcher.PATTERN_PREFIX)
            throw new AssertionError("Path iteration must retain the pattern and type");
        if (!values(copy.schemeSpecificPartsIterator()).equals(Arrays.asList(part)))
            throw new AssertionError("The copy must retain the scheme-specific part");
        filter.addDataPath("/different", PatternMatcher.PATTERN_LITERAL);
        if (copy.countDataPaths() != 1 || copy.getDataPath(0) != path || filter.countDataPaths() != 2)
            throw new AssertionError("Copying the filter must not share the path list");

        IntentFilter.AuthorityEntry wildcard = authorities.get(0);
        if (wildcard.match(Uri.parse("https://Docs.Example.COM:443/")) != IntentFilter.MATCH_CATEGORY_PORT
                || wildcard.match(Uri.parse("https://docs.example.com/")) != IntentFilter.NO_MATCH_DATA
                || wildcard.match(Uri.parse("https://example.com:443/")) != IntentFilter.NO_MATCH_DATA
                || wildcard.match(Uri.parse("https://docs.example.com.evil:443/")) != IntentFilter.NO_MATCH_DATA)
            throw new AssertionError("Wildcard authorities must match only the host suffix and configured port");
        IntentFilter.AuthorityEntry exact = authorities.get(1);
        if (exact.match(Uri.parse("https://Example.ORG:8443/"), true) != IntentFilter.MATCH_CATEGORY_HOST
                || exact.match(Uri.parse("https://notexample.org/")) != IntentFilter.NO_MATCH_DATA
                || exact.match(Uri.parse("mailto:docs@example.org")) != IntentFilter.NO_MATCH_DATA
                || !exact.match(new IntentFilter.AuthorityEntry("example.org", null))
                || exact.match(new IntentFilter.AuthorityEntry("*.example.org", null))
                || exact.match(new IntentFilter.AuthorityEntry("example.org", "443")))
            throw new AssertionError("Exact authority matching must distinguish hosts, wildcards, and ports");

        if (new IntentFilter().getHosts() != null
                || !Arrays.equals(copy.getHosts(), new String[] {"*.example.com", "example.org"})
                || !copy.hasDataAuthority(new IntentFilter.AuthorityEntry("*.example.com", "443"))
                || !copy.hasDataPath("/docs/a") || copy.hasDataPath("/news")
                || !copy.hasDataPath(new PatternMatcher("/docs", PatternMatcher.PATTERN_PREFIX))
                || copy.hasDataPath(new PatternMatcher("/docs", PatternMatcher.PATTERN_LITERAL))
                || !copy.hasDataSchemeSpecificPart("account") || copy.hasDataSchemeSpecificPart("accounts"))
            throw new AssertionError("Filter queries must use stored authorities and patterns");
        copy.getHostsList().clear();
        if (copy.getHosts().length != 2) throw new AssertionError("Host list must be a snapshot");

        checkPattern(PatternMatcher.PATTERN_LITERAL, "a.b", "a.b", "axb");
        checkPattern(PatternMatcher.PATTERN_PREFIX, "a.", "a.b", "axb");
        checkPattern(PatternMatcher.PATTERN_SUFFIX, ".b", "a.b", "abx");
        checkPattern(PatternMatcher.PATTERN_SIMPLE_GLOB, "/.*\\/end", "/a/end", "/a/b/end");
        checkPattern(PatternMatcher.PATTERN_SIMPLE_GLOB, "ab*.", "ac", "a");
        checkPattern(PatternMatcher.PATTERN_SIMPLE_GLOB, "a\\*", "a*", "aa");
        checkPattern(PatternMatcher.PATTERN_ADVANCED_GLOB, "[a-f]{2,3}[^0-9]+", "afXYZ", "af7");
        checkPattern(PatternMatcher.PATTERN_ADVANCED_GLOB, "[\\]]{2}\\+.{1,}", "]]+abc", "]+abc");
        if (new PatternMatcher("a*a", PatternMatcher.PATTERN_ADVANCED_GLOB).match("aa")
                || new PatternMatcher("[a-z", PatternMatcher.PATTERN_ADVANCED_GLOB).match("a")
                || new PatternMatcher("a{2147483648}", PatternMatcher.PATTERN_ADVANCED_GLOB).match("a"))
            throw new AssertionError("Advanced globs must not backtrack or accept malformed bounds");
    }
}
