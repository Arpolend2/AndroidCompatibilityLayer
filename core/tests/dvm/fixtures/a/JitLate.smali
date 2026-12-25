# What t.Jit.lateNames meets only in its later turns, never before it is compiled: a class linked and initialised then
# (its <clinit> sets base), an instance field of every width, static fields, a static method, a virtual one, a constructor.
.class public Lt/JitLate;
.super Ljava/lang/Object;

.field public count:I
.field public wide:J
.field public little:B
.field public name:Ljava/lang/String;
.field public static base:I
.field public static last:I
.field public static sum:J

.method static constructor <clinit>()V
    .registers 1
    const/16 v0, 0x64
    sput v0, Lt/JitLate;->base:I
    return-void
.end method

.method public constructor <init>()V
    .registers 1
    invoke-direct {p0}, Ljava/lang/Object;-><init>()V
    return-void
.end method

.method public static twice(I)I
    .registers 2
    add-int v0, p0, p0
    return v0
.end method

.method public plus(I)I
    .registers 3
    iget v0, p0, Lt/JitLate;->count:I
    add-int/2addr v0, p1
    return v0
.end method

# What lateNames left in the statics: the sum of the turns' numbers, a thousand times, and the last turn's.
.method public static state()J
    .registers 6
    sget-wide v0, Lt/JitLate;->sum:J
    const-wide/16 v2, 0x3e8
    mul-long/2addr v0, v2
    sget v4, Lt/JitLate;->last:I
    int-to-long v2, v4
    add-long/2addr v0, v2
    return-wide v0
.end method
