.class public Lt/SlowFrame;
.super Ljava/lang/Object;

.method public static outer()V
    .registers 1
    const/16 v0, 20
    invoke-static {v0}, Lt/SlowFrame;->recurse(I)V
    return-void
.end method

.method public static recurse(I)V
    .registers 2
    if-eqz p0, :last
    add-int/lit8 v0, p0, -1
    invoke-static {v0}, Lt/SlowFrame;->recurse(I)V
    return-void
    :last
    invoke-static {}, Lt/SlowFrame;->inner()V
    return-void
.end method

.method public static inner()V
    .registers 0
    invoke-static {}, Lt/SlowFrame;->hold()V
    return-void
.end method

.method public static native hold()V
.end method
