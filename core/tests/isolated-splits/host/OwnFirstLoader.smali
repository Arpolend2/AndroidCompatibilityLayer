.class public Lt/OwnFirstLoader;
.super Ldalvik/system/PathClassLoader;

.method public constructor <init>(Ljava/lang/String;Ljava/lang/ClassLoader;)V
    .registers 4
    const/4 v0, 0x0
    invoke-direct {p0, p1, v0, p2}, Ldalvik/system/PathClassLoader;-><init>(Ljava/lang/String;Ljava/lang/String;Ljava/lang/ClassLoader;)V
    return-void
.end method

.method public loadClass(Ljava/lang/String;)Ljava/lang/Class;
    .registers 2
    invoke-virtual {p0, p1}, Lt/OwnFirstLoader;->findClass(Ljava/lang/String;)Ljava/lang/Class;
    move-result-object p1
    return-object p1
.end method
