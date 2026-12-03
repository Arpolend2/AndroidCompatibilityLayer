package megler;

public final class Manifest {
    public static final class Component {
        public String name, kind, parentActivity, process;
        public boolean enabled = true;
    }
    public static Component target;
    public static Component activity(String name) { return target != null && target.name.equals(name) ? target : null; }
    public static String processOf(Component component) { return component.process == null ? "test.app" : component.process; }
}
