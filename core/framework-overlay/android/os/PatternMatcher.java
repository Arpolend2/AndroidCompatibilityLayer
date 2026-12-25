package android.os;

public class PatternMatcher implements Parcelable {
    public static final int PATTERN_LITERAL = 0, PATTERN_PREFIX = 1, PATTERN_SIMPLE_GLOB = 2,
            PATTERN_ADVANCED_GLOB = 3, PATTERN_SUFFIX = 4;

    private final String mPattern;
    private final int mType;

    public PatternMatcher(String pattern, int type) {
        mPattern = pattern;
        mType = type;
    }

    public PatternMatcher(Parcel in) {
        this(in == null ? null : in.readString(), in == null ? PATTERN_LITERAL : in.readInt());
    }

    PatternMatcher() { this((Parcel) null); }

    public String getPath() { return mPattern; }
    public int getType() { return mType; }
    public boolean check() { return mPattern != null; }
    @Override public String toString() {
        String kind = mType == PATTERN_LITERAL ? "LITERAL: " : mType == PATTERN_PREFIX ? "PREFIX: " : mType == PATTERN_SIMPLE_GLOB ? "GLOB: "
                : mType == PATTERN_ADVANCED_GLOB ? "ADVANCED: " : mType == PATTERN_SUFFIX ? "SUFFIX: " : "? ";
        return "PatternMatcher{" + kind + mPattern + "}";
    }
    public boolean match(String value) {
        if (mPattern == null || value == null) return false;
        switch (mType) {
            case PATTERN_LITERAL: return mPattern.equals(value);
            case PATTERN_PREFIX: return value.startsWith(mPattern);
            case PATTERN_SUFFIX: return value.endsWith(mPattern);
            case PATTERN_SIMPLE_GLOB: return matchSimpleGlob(mPattern, value);
            case PATTERN_ADVANCED_GLOB: return matchAdvancedGlob(mPattern, value);
            default: return false;
        }
    }

    private static boolean matchSimpleGlob(String pattern, String value) {
        int p = 0, v = 0;
        while (p < pattern.length() && v < value.length()) {
            char atom = pattern.charAt(p++);
            boolean escaped = atom == '\\';
            if (escaped) {
                if (p == pattern.length()) return false;
                atom = pattern.charAt(p++);
            }
            boolean any = atom == '.' && !escaped;
            if (p < pattern.length() && pattern.charAt(p) == '*') {
                p++;
                if (any) {
                    if (p == pattern.length()) return true;
                    if (pattern.charAt(p) == '\\' && ++p == pattern.length()) return false;
                    // Android's simple .* stops at the first literal delimiter and consumes it.
                    int delimiter = value.indexOf(pattern.charAt(p++), v);
                    if (delimiter < 0) return false;
                    v = delimiter + 1;
                } else {
                    while (v < value.length() && value.charAt(v) == atom) v++;
                }
            } else {
                if (!any && value.charAt(v) != atom) return false;
                v++;
            }
        }
        return (p == pattern.length() && v == value.length())
                || (p == pattern.length() - 2 && pattern.startsWith(".*", p));
    }

    private static boolean matchAdvancedGlob(String pattern, String value) {
        int p = 0, v = 0;
        while (p < pattern.length()) {
            char atom = pattern.charAt(p++);
            boolean any = atom == '.';
            boolean inverted = false;
            StringBuilder ranges = null;
            switch (atom) {
                case '*': case '+': case '{': case '}':
                    return false;
                case '\\':
                    if (p == pattern.length()) return false;
                    atom = pattern.charAt(p++);
                    break;
                case '[':
                    inverted = p < pattern.length() && pattern.charAt(p) == '^';
                    if (inverted) p++;
                    ranges = new StringBuilder();
                    while (p < pattern.length() && pattern.charAt(p) != ']') {
                        char first = pattern.charAt(p++);
                        if (first == '\\') {
                            if (p == pattern.length()) return false;
                            first = pattern.charAt(p++);
                        }
                        char last = first;
                        if (p + 1 < pattern.length() && pattern.charAt(p) == '-'
                                && pattern.charAt(p + 1) != ']') {
                            p++;
                            last = pattern.charAt(p++);
                            if (last == '\\') {
                                if (p == pattern.length()) return false;
                                last = pattern.charAt(p++);
                            }
                            if (last < first) return false;
                        }
                        ranges.append(first).append(last);
                    }
                    if (ranges.length() == 0 || p == pattern.length()) return false;
                    p++;
                    break;
            }
            int min = 1, max = 1;
            if (p < pattern.length()) {
                char modifier = pattern.charAt(p);
                if (modifier == '*' || modifier == '+') {
                    p++;
                    min = modifier == '*' ? 0 : 1;
                    max = Integer.MAX_VALUE;
                } else if (modifier == '{') {
                    int end = pattern.indexOf('}', ++p);
                    if (end < 0) return false;
                    int comma = p;
                    while (comma < end && pattern.charAt(comma) != ',') comma++;
                    if (comma == end) {
                        min = max = parseCount(pattern, p, end);
                    } else {
                        min = parseCount(pattern, p, comma);
                        max = comma + 1 == end ? Integer.MAX_VALUE : parseCount(pattern, comma + 1, end);
                    }
                    if (min < 0 || min > max) return false;
                    p = end + 1;
                }
            }
            // Advanced globs consume each atom greedily without backtracking.
            int count = 0;
            while (count < max && v < value.length()) {
                char ch = value.charAt(v);
                if (ranges != null ? inRanges(ranges, ch) == inverted : !any && ch != atom) break;
                v++;
                count++;
            }
            if (count < min) return false;
        }
        return v == value.length();
    }

    private static int parseCount(String pattern, int start, int end) {
        if (start == end) return -1;
        int count = 0;
        for (int i = start; i < end; i++) {
            int digit = pattern.charAt(i) - '0';
            if (digit < 0 || digit > 9 || count > (Integer.MAX_VALUE - digit) / 10) return -1;
            count = count * 10 + digit;
        }
        return count;
    }

    private static boolean inRanges(StringBuilder ranges, char ch) {
        for (int i = 0; i < ranges.length(); i += 2)
            if (ch >= ranges.charAt(i) && ch <= ranges.charAt(i + 1)) return true;
        return false;
    }
    public void dumpDebug(android.util.proto.ProtoOutputStream out, long fieldId) {}
    public int describeContents() { return 0; }

    public void writeToParcel(Parcel out, int flags) {
        out.writeString(mPattern);
        out.writeInt(mType);
    }

    public static final Creator<PatternMatcher> CREATOR = new Creator<PatternMatcher>() {
        public PatternMatcher createFromParcel(Parcel in) { return new PatternMatcher(in); }
        public PatternMatcher[] newArray(int size) { return new PatternMatcher[size]; }
    };
}
