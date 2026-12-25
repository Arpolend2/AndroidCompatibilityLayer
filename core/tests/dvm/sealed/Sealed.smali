# The one class of s.dex, which the runtime's tests hand over in memory enciphered (each byte XORed with a key), as a
# protector's packed code is: a protector's hook on libart.so's OpenCommon deciphers it, and the class can only load from
# what that hook handed back (mg_dvm_tests_libcore.c, test_dex_opens_hooked; core/tests/guest/t_art.cpp).
.class public Lt/Sealed;
.super Ljava/lang/Object;

.method public static answer()I
    .registers 1
    const/16 v0, 0x2c
    return v0
.end method
