package megler;
public class Native {
    public static int starts, stops;
    public static boolean micStart(int rate, int channels) { ++starts; return true; }
    public static void micStop() { ++stops; }
    public static int micRead(short[] samples, int offset, int count, boolean blocking) { return 0; }
}
