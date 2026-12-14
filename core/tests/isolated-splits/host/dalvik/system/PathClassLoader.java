package dalvik.system;

public final class PathClassLoader extends ClassLoader {
    public final String path;
    public PathClassLoader(String path, String libs, ClassLoader parent) {
        super(parent);
        this.path = path;
    }
}
