$ErrorActionPreference = 'Stop'
$root = (Resolve-Path (Join-Path $PSScriptRoot '..\..\..')).Path
$scratch = Join-Path ([IO.Path]::GetTempPath()) ('acl-contacts-' + [Guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $scratch | Out-Null
$jdk = $null
try {
    $jdk = docker create --network none eclipse-temurin:21-jdk
    if ($LASTEXITCODE -ne 0) { throw 'Could not create the local JDK fixture container' }
    docker cp "${jdk}:/opt/java/openjdk/include" $scratch
    if ($LASTEXITCODE -ne 0) { throw 'Could not stage JNI headers' }
    docker run --rm --network none `
        --mount "type=bind,source=$root,target=/src,readonly" `
        --mount "type=bind,source=$scratch,target=/fixture" `
        gcc:14 gcc -O0 -fPIC -shared -pthread -DSQLITE_OMIT_LOAD_EXTENSION `
        -I/fixture/include -I/fixture/include/linux -I/src/build/sqlite `
        /src/core/tests/guest-contacts/host/sqlite_bridge.c /src/build/sqlite/sqlite3.c -o /fixture/sqlite-test.so
    if ($LASTEXITCODE -ne 0) { throw 'Could not build the host SQLite fixture' }
    $script = @'
set -e
cd /src
cp=build/host-native-alert-framework/classes:build/host-native-alert-framework/stubs:build/ws-sem-clip
javac --release 8 -Xlint:-options -cp "$cp" -d /tmp/contacts \
    core/framework/src/android/content/{ContentResolver,ContentProvider,ContentProviderClient,ContentProviderOperation,ContentProviderResult,OperationApplicationException}.java \
    core/framework/src/android/database/ContentObserver.java core/framework/src/android/database/sqlite/{SQLiteDatabase,SQLiteSession}.java \
    core/framework/src/megler/{Sqlite,DescriptorStat}.java core/framework-overlay/android/content/{CursorEntityIterator,Entity}.java \
    core/framework-overlay/android/content/res/AssetFileDescriptor.java core/framework-overlay/android/os/ParcelFileDescriptor.java \
    core/framework-overlay/android/provider/{ContactsContract,SyncStateContract}.java \
    core/framework-overlay/megler/{ContactsProvider,SharedMicrogIdentity}.java \
    core/tests/job-content/host/megler/Services.java core/tests/guest-contacts/host/megler/*.java \
    core/tests/guest-contacts/ContactsStoreTest.java
mkdir /tmp/guest-contacts /tmp/future-contacts
java -Dcontacts.data=/tmp/guest-contacts -cp "/tmp/contacts:$cp" ContactsStoreTest /fixture/sqlite-test.so create
java -Dcontacts.data=/tmp/guest-contacts -cp "/tmp/contacts:$cp" ContactsStoreTest /fixture/sqlite-test.so reopen
java -Dcontacts.data=/tmp/future-contacts -cp "/tmp/contacts:$cp" ContactsStoreTest /fixture/sqlite-test.so future-schema
echo CONTACTS_STORE_TEST_OK
# done
'@
    (($script -replace "`r", '') + "`n# done") | docker run --rm -i --network none `
        --mount "type=bind,source=$root,target=/src,readonly" `
        --mount "type=bind,source=$scratch,target=/fixture,readonly" eclipse-temurin:21-jdk bash
    if ($LASTEXITCODE -ne 0) { throw 'Contacts JVM fixture failed' }
} finally {
    if ($jdk) { docker rm $jdk | Out-Null }
    Remove-Item -LiteralPath $scratch -Recurse
}
