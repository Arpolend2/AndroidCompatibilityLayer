.class public Lt/WatchFinalizable;
.super Ljava/lang/Object;
.field public static done:I
.method public finalize()V
    .registers 2
    sget v0, Lt/WatchFinalizable;->done:I
    add-int/lit8 v0, v0, 1
    sput v0, Lt/WatchFinalizable;->done:I
    return-void
.end method
