package guest;

import java.io.Serializable;

public final class Message implements Serializable {
    private static final long serialVersionUID = 1L;
    public final Command command = Command.SEND;
    public final Class<?> payloadType = int.class;
    public enum Command { SEND }
}
