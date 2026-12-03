package com.aurora.gplayapi.data.models;

public final class Artwork {
    private final int type;
    private final String url;
    public boolean reject;
    public Artwork(int type, String url) { this.type = type; this.url = url; }
    public String getUrl() {
        if (reject) throw new IllegalStateException("original getter failure");
        return url;
    }
}
