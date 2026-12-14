package megler;

import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.net.Uri;
import android.os.PatternMatcher;
import java.util.List;
import java.util.Set;

final class ActivityIntentMatch {
    private ActivityIntentMatch() {}

    static String typeOf(Intent intent) {
        String type = intent.getType();
        if (type != null || !"content".equals(intent.getScheme())) return type;
        Context context = ContextImpl.app();
        return context == null ? null : intent.resolveType(context.getContentResolver());
    }

    static boolean matches(Manifest.Filter filter, Intent intent, String type) {
        if (filter.activityDataIncomplete) return false;
        String action = intent.getAction();
        if (action == null ? filter.actions.isEmpty() : !filter.actions.contains(action)) return false;
        Set<String> categories = intent.getCategories();
        if (categories != null)
            for (String category : categories) if (!filter.categories.contains(category)) return false;

        Uri data = intent.getData();
        String scheme = data == null || data.getScheme() == null ? "" : data.getScheme();
        boolean hasTypes = !filter.mimeTypes.isEmpty();
        if (filter.schemes.isEmpty()) {
            if (!hasTypes) return type == null && data == null;
            if (!scheme.isEmpty() && !"content".equals(scheme) && !"file".equals(scheme)) return false;
        } else {
            boolean schemeMatches = false;
            for (String candidate : filter.schemes)
                if (scheme.equals(value(filter, candidate))) { schemeMatches = true; break; }
            if (!schemeMatches) return false;
            boolean sspMatches = data != null && patternMatches(filter, filter.ssps, data.getSchemeSpecificPart());
            if (!sspMatches) {
                if (filter.hosts.isEmpty()) {
                    if (!filter.ssps.isEmpty()) return false;
                } else if (data == null || !authorityMatches(filter, data)
                        || (!filter.paths.isEmpty() && !patternMatches(filter, filter.paths, data.getPath()))) {
                    return false;
                }
            }
        }
        if (!hasTypes) return type == null;
        if (type == null) return false;
        for (String candidate : filter.mimeTypes)
            if (mimeMatches(value(filter, candidate), type)) return true;
        return false;
    }

    private static boolean authorityMatches(Manifest.Filter filter, Uri data) {
        for (int i = 0; i < filter.hosts.size(); i++) {
            String host = value(filter, filter.hosts.get(i));
            String port = i < filter.ports.size() ? value(filter, filter.ports.get(i)) : null;
            try {
                IntentFilter.AuthorityEntry authority = new IntentFilter.AuthorityEntry(host, port);
                if (port != null && (authority.getPort() < 0 || authority.getPort() > 65535)) continue;
                if (authority.match(data) >= 0) return true;
            } catch (NumberFormatException ignored) {
                // An invalid port cannot authorize a match for this entry.
            }
        }
        return false;
    }

    private static boolean patternMatches(Manifest.Filter filter, List<PatternMatcher> patterns, String value) {
        for (PatternMatcher candidate : patterns) {
            String text = value(filter, candidate.getPath());
            PatternMatcher pattern = text == candidate.getPath() ? candidate : new PatternMatcher(text, candidate.getType());
            if (pattern.match(value)) return true;
        }
        return false;
    }

    static String value(Manifest.Filter filter, String text) {
        return filter.usesOwnResources ? Manifest.val(text) : text;
    }

    private static boolean mimeMatches(String candidate, String type) {
        if (candidate == null) return false;
        if (candidate.equals(type) || "*".equals(candidate) || "*/*".equals(candidate) || "*/*".equals(type)) return true;
        int slash = type.indexOf('/');
        if (slash < 1) return false;
        String base = type.substring(0, slash);
        return candidate.equals(base) || candidate.equals(base + "/*")
                || (type.endsWith("/*") && candidate.startsWith(base + "/"));
    }
}
