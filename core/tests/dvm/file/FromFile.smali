# The one class of f.dex, which the runtime's tests do not put on the class path either: they write it to a file and open it
# by its path (dalvik.system.DexFile), as an app opens a DEX file it unpacked, through libart.so's OpenCommon with a hook
# on it (mg_dvm_tests_libcore.c, test_dex_opens_hooked).
.class public Lt/FromFile;
.super Ljava/lang/Object;

.method public static answer()I
    .registers 1
    const/16 v0, 0x2b
    return v0
.end method
