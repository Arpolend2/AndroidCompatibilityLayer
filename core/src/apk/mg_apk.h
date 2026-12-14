/* What an APK says about itself: its manifest, its resources (as far as a label and an icon), its native libraries. */
#ifndef MG_APK_H
#define MG_APK_H

#include "../mg_base.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct mg_apk_meta {
    char name[96], value[200];
} mg_apk_meta;

/* android:screenOrientation of the launcher activity, reduced to what a shell can act on before the app runs. */
enum { MG_APK_UNSPECIFIED = 0, MG_APK_LANDSCAPE, MG_APK_PORTRAIT };

/* Maximum app splits kept by bundle unpacking and opened by the runtime. */
#define MG_APK_MAX_SPLITS 96
/* As many of the permissions a manifest asks for as are kept: Google Play services asks for some two hundred, an app for fifty. */
#define MG_APK_MAX_PERMISSIONS 256

typedef struct mg_apk_info {
    char error[200];               /* why the APK could not be read at all */
    char package[160], label[160], version_name[64];
    int version_code, min_sdk, target_sdk;
    char abis[8][24];              /* every ABI there is native code for: in the APKs read, and in a bundle's splits that were left out */
    int nabis;
    char abi[24];                  /* the one this layer would use; empty when none */
    bool has_code;                 /* android:hasCode: whether the app has Java code of its own */
    char activity[200];            /* the launcher activity's class, fully qualified */
    int orientation;               /* how the launcher activity asks to be held: MG_APK_UNSPECIFIED, _LANDSCAPE or _PORTRAIT */
    char application[200];         /* the Application subclass, if any */
    char native_library[96];       /* android.app.lib_name of the launcher activity */
    char func_name[96];            /* android.app.func_name */
    /*
     * For a launcher activity that names its library and is a Java class of the app's own (with bytecode to run): whether the
     * library exports NativeActivity's entry, as read from the APK -- 1 yes, 0 no (the app is a Java one then), -1 not known
     * (the start loads the library and asks it: core/src/run/mg_run.c); -2 when it was not looked for.
     */
    int native_entry;
    mg_apk_meta meta[48];          /* <meta-data> of the application and the launcher activity */
    int nmeta;
    /* The platform's libraries the application asks for (<uses-library android:name>, required or not), in the manifest's order. */
    char uses_libraries[8][96];
    int nuses_libraries;
    /* The manifest's sharedUserId, empty when none: "android.uid.system" for an app of the platform's own (Settings). */
    char shared_user_id[96];
    /*
     * The permissions the manifest asks for (<uses-permission>, <uses-permission-sdk-23>), each once, in its order, with
     * android:maxSdkVersion, the last Android each is asked on (0: every one). What the package of the app's own declares to
     * Windows is made from them (core/src/appx/mg_appx_manifest.c). A name too long for its place is left out: none of the
     * platform's is.
     */
    char permissions[MG_APK_MAX_PERMISSIONS][96];
    int permission_max_sdk[MG_APK_MAX_PERMISSIONS];
    int npermissions;
    /*
     * Whether the manifest has a receiver of Google Play services' SMS Retriever: its action SMS_RETRIEVED, or the permission
     * only Google Play services holds as the receiver's. Such an app is handed the text message with its code by Google Play
     * services, which the app hosts here and which hears the phone's messages for it, and needs no SMS permission of its own.
     * (The report looks in the app's code too, for an app that registers its receiver at run time: report() in mg_apk.c.)
     */
    bool sms_retriever;
    /*
     * Whether the app carries Google Play services' client libraries: the meta-data com.google.android.gms.version, which
     * every one of them puts in the manifest it is merged into. One without them cannot call the SMS Retriever.
     */
    bool google_client;
    char engine[32];
    bool supported, runnable;
    char reason[240];
    char icon_path[200];           /* the icon's entry, when one was found ... */
    int icon_apk;                  /* ... in this APK: 0 the base, n the nth of the splits given to mg_apk_read_app */
    u32 icon_id, label_id;         /* the resources the manifest names as the icon and the label, 0 for none */
    char notes[8][200];
    int nnotes;
    /*
     * Split APKs. A split's own manifest names it (split="config.armeabi_v7a") and, for a split of a feature split, the
     * feature it belongs to (configForSplit); a feature split says so (android:isFeatureSplit). These are empty and false
     * for a base or a whole APK.
     */
    char split[96], config_for_split[96], uses_split[96];
    bool feature_split, uses_split_declared;
    /*
     * A base's: whether it says it is not whole without splits -- android:isSplitRequired, android:requiredSplitTypes (which
     * kinds, as "base__abi,base__density"), Google Play's com.android.vending.splits.required -- and those kinds.
     */
    bool split_required;
    char required_split_types[160];
    bool isolated_splits;
    /* The splits the app was read with (mg_apk_read_app), by their names, in the order given. */
    char splits[MG_APK_MAX_SPLITS][96];
    bool split_feature[MG_APK_MAX_SPLITS];
    /* For isolated splits: a feature's parent or a configuration's owner, indexed in splits; -1 is the base. */
    int split_parent[MG_APK_MAX_SPLITS];
    int nsplits;
    /* What the unpacking of the bundle the app came in left out (its record, core/src/apk/mg_bundle.h): the splits' names. */
    char left_out[32][96];
    int nleft_out;
} mg_apk_info;

/* False, with info->error set, only when the file is not a readable APK. */
bool mg_apk_read_info(const char *apk_path, mg_apk_info *info);
/* Whether the APK is microG's Google Play services (it has files under org/microg/), not Google's own. */
bool mg_apk_is_microg(const char *path);
/* Whether `package` is a name Google Play services go by: com.google.android.gms, or another ending in .android.gms, as
 * ReVanced's MicroG RE is app.revanced.android.gms (with mg_apk_is_microg, a microG the shell hosts for the apps that ask for it). */
bool mg_apk_gms_name(const char *package);
/*
 * The same for an app in several APKs: the base at apk_path and its splits, read as one app, as Android has it once the
 * splits are installed -- the base's manifest, the native libraries of every APK, the icon wherever the densest picture
 * of it is. A split that is another app's or no split at all is left out and noted. `record_dir`, when not NULL, is a
 * folder megler_bundle_unpack made, whose record says what of the bundle was left out: a bundle's splits for other
 * processors count as the app's ABIs. False if the base cannot be read or the isolated split graph is invalid.
 */
bool mg_apk_read_app(const char *apk_path, const char *const *splits, int nsplits, const char *record_dir, mg_apk_info *info);
/* The split APKs in a folder: its .apk files, sorted by name, as malloc'd paths in a malloc'd array (free each, then it). */
int mg_apk_list_splits(const char *dir, char ***paths);
void mg_apk_free_list(char **paths, int n);
void mg_apk_info_free(mg_apk_info *info);
const char *mg_apk_meta_value(const mg_apk_info *info, const char *name);
/* The drawable at `path` of the APK (an adaptive icon, a vector, ...) drawn as an icon: a PNG, malloc'd, or NULL (mg_icon.h). */
u8 *mg_apk_icon_draw(const char *apk_path, const char *path, size_t *size);

#ifdef __cplusplus
}
#endif

#endif
