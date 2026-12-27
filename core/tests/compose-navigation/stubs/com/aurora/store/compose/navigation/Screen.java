package com.aurora.store.compose.navigation;

interface Key {}
public class Screen implements Key {
    public static final class Main extends Screen {}
    public static final class Details extends Screen {}
}
