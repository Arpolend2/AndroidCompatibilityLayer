.class public Lt/WatchStatics;
.super Ljava/lang/Object;
.field public static holder:Ljava/lang/Object;
.field public static stash:[Ljava/lang/Object;
# The store comes after a jump back: compiled when the JIT compiles at its first jump back (MEGLER_JIT_THRESHOLD=1).
.method public static set(Ljava/lang/Object;)V
    .registers 2
    const/4 v0, 0x0
    :loop
    if-nez v0, :store
    const/4 v0, 0x1
    goto :loop
    :store
    sput-object p0, Lt/WatchStatics;->holder:Ljava/lang/Object;
    return-void
.end method
# Of set's frame, the same, its parameter not stored: what set left in the frame stack, overwritten.
.method public static forget(Ljava/lang/Object;)V
    .registers 2
    const/4 v0, 0x0
    :loop
    if-nez v0, :done
    const/4 v0, 0x1
    goto :loop
    :done
    return-void
.end method
