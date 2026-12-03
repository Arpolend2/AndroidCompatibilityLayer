package com.aurora.gplayapi.model;

public final class Artwork {
    private final int type;
    private final String url;
    public Artwork(int type, String url) { this.type = type; this.url = url; }
    public String getUrl() { return url; }
}
