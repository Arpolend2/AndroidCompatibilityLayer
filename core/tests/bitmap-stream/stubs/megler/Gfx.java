package megler;

public final class Gfx {
    public static boolean capture;
    public static byte[] decoded;
    public static int decodeCount;
    public static int bufferCapacity;

    public static long bmDecode(byte[] data, int offset, int length, int sample, int[] size, boolean boundsOnly) {
        decodeCount++;
        bufferCapacity = data.length;
        if (capture) decoded = java.util.Arrays.copyOfRange(data, offset, offset + length);
        size[0] = 4;
        size[1] = 5;
        return 1;
    }
}
