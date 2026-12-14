package megler;

import java.sql.Connection;
import java.sql.DriverManager;
import java.sql.SQLException;
import java.sql.Statement;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicLong;

public final class Sqlite {
    private static final AtomicLong ids = new AtomicLong();
    private static final ConcurrentHashMap<Long, Connection> connections = new ConcurrentHashMap<>();
    private static final ThreadLocal<SQLException> lastError = new ThreadLocal<>();

    public static long open(String path, int flags) {
        try {
            long id = ids.incrementAndGet();
            connections.put(id, DriverManager.getConnection("jdbc:sqlite:" + path + "?busy_timeout=0"));
            return id;
        } catch (SQLException e) {
            lastError.set(e);
            return 0;
        }
    }

    public static int exec(long db, String sql) {
        try (Statement statement = connections.get(db).createStatement()) {
            statement.execute(sql);
            return 0;
        } catch (SQLException e) {
            lastError.set(e);
            return e.getErrorCode();
        }
    }

    public static void close(long db) {
        try {
            connections.remove(db).close();
        } catch (SQLException e) {
            throw new AssertionError(e);
        }
    }

    public static int errcode(long ignored) { return lastError.get().getErrorCode(); }
    public static String errmsg(long ignored) { return lastError.get().getMessage(); }
}
