#include <jni.h>
#include <sqlite3.h>
#include <stdint.h>

#define PTR(type, handle) ((type *)(intptr_t)(handle))
#define HANDLE(ptr) ((jlong)(intptr_t)(ptr))
#define DB PTR(sqlite3, db)
#define ST PTR(sqlite3_stmt, stmt)
#define JNI(type, name) JNIEXPORT type JNICALL Java_megler_Sqlite_##name

JNI(jlong, open)(JNIEnv *env, jclass cls, jstring path, jint flags)
{
    const char *name = (*env)->GetStringUTFChars(env, path, NULL);
    if (!name) return 0;
    sqlite3 *db = NULL;
    int mode = (flags & 1) ? SQLITE_OPEN_READONLY : SQLITE_OPEN_READWRITE;
    if (flags & 0x10000000) mode |= SQLITE_OPEN_CREATE;
    int rc = sqlite3_open_v2(name, &db, mode, NULL);
    (*env)->ReleaseStringUTFChars(env, path, name);
    if (rc == SQLITE_OK) return HANDLE(db);
    sqlite3_close(db);
    return 0;
}

JNI(jint, exec)(JNIEnv *env, jclass cls, jlong db, jstring sql)
{
    const char *text = (*env)->GetStringUTFChars(env, sql, NULL);
    if (!text) return SQLITE_NOMEM;
    int rc = sqlite3_exec(DB, text, NULL, NULL, NULL);
    (*env)->ReleaseStringUTFChars(env, sql, text);
    return rc;
}

JNI(jlong, prepare)(JNIEnv *env, jclass cls, jlong db, jstring sql)
{
    const char *text = (*env)->GetStringUTFChars(env, sql, NULL);
    if (!text) return 0;
    sqlite3_stmt *stmt = NULL;
    sqlite3_prepare_v2(DB, text, -1, &stmt, NULL);
    (*env)->ReleaseStringUTFChars(env, sql, text);
    return HANDLE(stmt);
}

JNI(void, close)(JNIEnv *env, jclass cls, jlong db) { sqlite3_close(DB); }
JNI(jint, errcode)(JNIEnv *env, jclass cls, jlong db) { return sqlite3_errcode(DB); }
JNI(jstring, errmsg)(JNIEnv *env, jclass cls, jlong db) { return (*env)->NewStringUTF(env, sqlite3_errmsg(DB)); }
JNI(jint, changes)(JNIEnv *env, jclass cls, jlong db) { return sqlite3_changes(DB); }
JNI(jlong, lastInsertRowid)(JNIEnv *env, jclass cls, jlong db) { return sqlite3_last_insert_rowid(DB); }
JNI(jint, autocommit)(JNIEnv *env, jclass cls, jlong db) { return sqlite3_get_autocommit(DB); }
JNI(void, busyTimeout)(JNIEnv *env, jclass cls, jlong db, jint ms) { sqlite3_busy_timeout(DB, ms); }
JNI(void, finalizeStatement)(JNIEnv *env, jclass cls, jlong stmt) { sqlite3_finalize(ST); }
JNI(jint, paramCount)(JNIEnv *env, jclass cls, jlong stmt) { return sqlite3_bind_parameter_count(ST); }
JNI(jint, readOnly)(JNIEnv *env, jclass cls, jlong stmt) { return sqlite3_stmt_readonly(ST); }
JNI(jint, bindNull)(JNIEnv *env, jclass cls, jlong stmt, jint i) { return sqlite3_bind_null(ST, i); }
JNI(jint, bindLong)(JNIEnv *env, jclass cls, jlong stmt, jint i, jlong v) { return sqlite3_bind_int64(ST, i, v); }
JNI(jint, bindDouble)(JNIEnv *env, jclass cls, jlong stmt, jint i, jdouble v) { return sqlite3_bind_double(ST, i, v); }

JNI(jint, bindString)(JNIEnv *env, jclass cls, jlong stmt, jint i, jstring v)
{
    const char *text = (*env)->GetStringUTFChars(env, v, NULL);
    if (!text) return SQLITE_NOMEM;
    int rc = sqlite3_bind_text(ST, i, text, -1, SQLITE_TRANSIENT);
    (*env)->ReleaseStringUTFChars(env, v, text);
    return rc;
}

JNI(jint, bindBlob)(JNIEnv *env, jclass cls, jlong stmt, jint i, jbyteArray v)
{
    jbyte *data = (*env)->GetByteArrayElements(env, v, NULL);
    if (!data) return SQLITE_NOMEM;
    int rc = sqlite3_bind_blob(ST, i, data, (*env)->GetArrayLength(env, v), SQLITE_TRANSIENT);
    (*env)->ReleaseByteArrayElements(env, v, data, JNI_ABORT);
    return rc;
}

JNI(jint, step)(JNIEnv *env, jclass cls, jlong stmt) { return sqlite3_step(ST); }
JNI(jint, columnCount)(JNIEnv *env, jclass cls, jlong stmt) { return sqlite3_column_count(ST); }
JNI(jstring, columnName)(JNIEnv *env, jclass cls, jlong stmt, jint i) { return (*env)->NewStringUTF(env, sqlite3_column_name(ST, i)); }
JNI(jint, columnType)(JNIEnv *env, jclass cls, jlong stmt, jint i) { return sqlite3_column_type(ST, i); }
JNI(jlong, columnLong)(JNIEnv *env, jclass cls, jlong stmt, jint i) { return sqlite3_column_int64(ST, i); }
JNI(jdouble, columnDouble)(JNIEnv *env, jclass cls, jlong stmt, jint i) { return sqlite3_column_double(ST, i); }

JNI(jstring, columnText)(JNIEnv *env, jclass cls, jlong stmt, jint i)
{
    const unsigned char *text = sqlite3_column_text(ST, i);
    return text ? (*env)->NewStringUTF(env, (const char *)text) : NULL;
}

JNI(jbyteArray, columnBlob)(JNIEnv *env, jclass cls, jlong stmt, jint i)
{
    const void *data = sqlite3_column_blob(ST, i);
    int len = sqlite3_column_bytes(ST, i);
    jbyteArray result = (*env)->NewByteArray(env, len);
    if (len && result) (*env)->SetByteArrayRegion(env, result, 0, len, data);
    return result;
}
