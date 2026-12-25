#include <assert.h>
#include <stdlib.h>
#include <string.h>

#include "../../src/drivers/mg_java_wifi.c"

static int stores;
static const char *profiles;
static int profile_count;

mg_jobj *mg_dvm_new_array(const char *class_name, i32 len)
{
    mg_jobj *arr = calloc(1, sizeof(*arr));
    assert(!strcmp(class_name, "[Ljava/lang/String;"));
    arr->u.oarr.v = calloc((size_t)len + 1, sizeof(*arr->u.oarr.v));
    return arr;
}
mg_jobj *mg_dvm_new_string(const char *text)
{
    mg_jobj *obj = calloc(1, sizeof(*obj));
    obj->native = strdup(text);
    return obj;
}
void mg_dvm_ref_store(mg_jobj **slot, mg_jobj *value) { stores++; *slot = value; }
static int MEGLER_CB known(void *user, char *out, int size)
{
    (void)user;
    if (profile_count < 0) return -1;
    assert(strlen(profiles) + 1 <= (size_t)size);
    strcpy(out, profiles);
    return profile_count;
}
int main(void)
{
    mg_jcall call = {0};
    mg_jobj *result;
    Wifi_known(&call);
    assert(call.ret.l == NULL);
    g_host.known = known;
    profile_count = -1;
    Wifi_known(&call);
    assert(call.ret.l == NULL);
    profiles = "psk\tfirst\nopen\tsecond\n";
    profile_count = 2;
    Wifi_known(&call);
    result = call.ret.l;
    assert(result && stores == 2);
    assert(!strcmp(result->u.oarr.v[0]->native, "psk\tfirst"));
    assert(!strcmp(result->u.oarr.v[1]->native, "open\tsecond"));
    free(result->u.oarr.v[0]->native); free(result->u.oarr.v[0]);
    free(result->u.oarr.v[1]->native); free(result->u.oarr.v[1]);
    free(result->u.oarr.v); free(result);
    profiles = "";
    profile_count = 0;
    Wifi_known(&call);
    assert(call.ret.l && stores == 2);
    free(call.ret.l->u.oarr.v); free(call.ret.l);
    return 0;
}
