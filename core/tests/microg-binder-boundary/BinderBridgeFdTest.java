package megler;

import android.os.Binder;
import android.os.IBinder;
import android.os.Parcel;
import android.os.ParcelFileDescriptor;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.ServerSocket;
import java.net.Socket;
import java.util.concurrent.LinkedBlockingQueue;
import java.util.concurrent.TimeUnit;

public final class BinderBridgeFdTest {
    private static void check(boolean value, String message) {
        if (!value) throw new AssertionError(message);
    }

    private static final class Marker implements BinderBridge.MarkerTransport {
        final InputStream input;
        final OutputStream output;
        final LinkedBlockingQueue<int[]> incoming;
        final LinkedBlockingQueue<int[]> outgoing;
        Marker(InputStream input, OutputStream output, LinkedBlockingQueue<int[]> incoming,
               LinkedBlockingQueue<int[]> outgoing) {
            this.input = input; this.output = output; this.incoming = incoming; this.outgoing = outgoing;
        }
        @Override public void send(int[] descriptors) throws java.io.IOException {
            int[] copies = new int[descriptors.length];
            int count = 0;
            try {
                for (; count < descriptors.length; count++)
                    copies[count] = ParcelFileDescriptor.fromFd(descriptors[count]).detachFd();
                outgoing.add(copies);
                output.write(0);
                output.flush();
            } catch (java.io.IOException | RuntimeException e) {
                for (int i = 0; i < count; i++) ParcelFileDescriptor.adoptFd(copies[i]).close();
                throw e;
            }
        }
        @Override public int[] receive() throws java.io.IOException {
            if (input.read() < 0) return null;
            try {
                int[] values = incoming.poll(5, TimeUnit.SECONDS);
                if (values == null) throw new java.io.IOException("Missing marker");
                return values;
            } catch (InterruptedException e) {
                Thread.currentThread().interrupt();
                throw new java.io.IOException(e);
            }
        }
    }

    private static void invalidWireDoesNotImport() throws Exception {
        ParcelFileDescriptor[] pair = ParcelFileDescriptor.createSocketPair();
        Parcel data = Parcel.obtain();
        try {
            data.writeFileDescriptor(pair[0].getFileDescriptor());
            data.writeFileDescriptor(pair[1].getFileDescriptor());
            byte[] wire = data.meglerMarshallBinders(new Parcel.MeglerBinderExporter() {
                @Override public long exportBinder(IBinder binder) { throw new AssertionError(); }
                @Override public int exportFileDescriptor(ParcelFileDescriptor fd) { return 0; }
            });
            final int[] seen = {0, 0};
            Parcel.MeglerBinderImporter importer = new Parcel.MeglerBinderImporter() {
                @Override public IBinder importBinder(long handle) { throw new AssertionError(); }
                @Override public void validateFileDescriptor(int index) {
                    if (index != 0 || seen[0]++ != 0) throw new IllegalArgumentException("duplicate descriptor");
                }
                @Override public ParcelFileDescriptor importFileDescriptor(int index) {
                    seen[1]++;
                    throw new AssertionError("descriptor imported before validation");
                }
            };
            try { Parcel.meglerUnmarshallBinders(wire, importer); throw new AssertionError("duplicate accepted"); }
            catch (IllegalArgumentException expected) { check(seen[1] == 0, "partial import"); }
        } finally {
            data.recycle(); pair[0].close(); pair[1].close();
        }
    }

    private static void failureKeepsReturnedDescriptor() throws Exception {
        try (ServerSocket listener = new ServerSocket(0);
             Socket clientSocket = new Socket("127.0.0.1", listener.getLocalPort());
             Socket peer = listener.accept()) {
            BinderBridge.MarkerTransport failing = new BinderBridge.MarkerTransport() {
                @Override public void send(int[] descriptors) throws java.io.IOException {
                    throw new java.io.IOException("injected send failure");
                }
                @Override public int[] receive() throws java.io.IOException {
                    return clientSocket.getInputStream().read() < 0 ? null : new int[0];
                }
            };
            BinderBridge bridge = new BinderBridge(clientSocket.getInputStream(), clientSocket.getOutputStream(),
                null, clientSocket::close, -1, 0, failing);
            ParcelFileDescriptor[] pair = ParcelFileDescriptor.createSocketPair();
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.meglerEnableDeferredFdReturns();
                pair[0].writeToParcel(data, android.os.Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                try { bridge.remoteRoot().transact(1, data, reply, 0); throw new AssertionError("send succeeded"); }
                catch (android.os.RemoteException expected) {}
                check(pair[0].getFileDescriptor().valid(), "failed return closed original");
            } finally {
                bridge.close(); bridge.awaitClosed();
                data.recycle(); reply.recycle(); pair[0].close(); pair[1].close();
            }
        }
    }

    private static void invalidFrameClosesDescriptors() throws Exception {
        LinkedBlockingQueue<int[]> toServer = new LinkedBlockingQueue<>(), toClient = new LinkedBlockingQueue<>();
        try (ServerSocket listener = new ServerSocket(0);
             Socket clientSocket = new Socket("127.0.0.1", listener.getLocalPort());
             Socket serverSocket = listener.accept()) {
            Marker sender = new Marker(clientSocket.getInputStream(), clientSocket.getOutputStream(), toClient, toServer);
            Marker receiver = new Marker(serverSocket.getInputStream(), serverSocket.getOutputStream(), toServer, toClient);
            BinderBridge bridge = new BinderBridge(serverSocket.getInputStream(), serverSocket.getOutputStream(),
                null, serverSocket::close, -1, 0, receiver);
            ParcelFileDescriptor[] pair = ParcelFileDescriptor.createSocketPair();
            try {
                sender.send(new int[] {pair[0].getFd()});
                new java.io.DataOutputStream(clientSocket.getOutputStream()).writeInt(-1);
                bridge.awaitClosed();
                check(pair[0].getFileDescriptor().valid(), "invalid frame closed sender's descriptor");
            } finally {
                bridge.close(); pair[0].close(); pair[1].close();
            }
        }
        check(android.system.Os.openCount() == 0, "invalid frame leaked descriptors");
    }

    private static void providerDescriptorRoundTrip() throws Exception {
        java.lang.reflect.Field self = android.content.pm.ApplicationInfo.class.getDeclaredField("sSelf");
        self.setAccessible(true);
        self.set(null, new android.content.pm.ApplicationInfo());
        String authority = "com.google.fixture.files";
        android.net.Uri uri = android.net.Uri.parse("content://" + authority + "/file");
        android.content.pm.ProviderInfo info = new android.content.pm.ProviderInfo();
        info.packageName = "com.google.android.gms";
        info.authority = authority;
        info.exported = info.enabled = true;
        LinkedBlockingQueue<int[]> toClient = new LinkedBlockingQueue<>(), toServer = new LinkedBlockingQueue<>();
        ParcelFileDescriptor[] pair = ParcelFileDescriptor.createReliableSocketPair();
        ParcelFileDescriptor[] assetPair = ParcelFileDescriptor.createReliableSocketPair();
        ParcelFileDescriptor[] typedPair = ParcelFileDescriptor.createReliableSocketPair();
        try (ParcelFileDescriptor providerEnd = pair[0];
             ParcelFileDescriptor peer = pair[1];
             ParcelFileDescriptor assetEnd = assetPair[0];
             ParcelFileDescriptor assetPeer = assetPair[1];
             ParcelFileDescriptor typedEnd = typedPair[0];
             ParcelFileDescriptor typedPeer = typedPair[1];
             ServerSocket listener = new ServerSocket(0);
             Socket clientSocket = new Socket("127.0.0.1", listener.getLocalPort());
             Socket serverSocket = listener.accept()) {
            android.content.ContentProvider provider = new android.content.ContentProvider() {
                @Override public boolean onCreate() { return true; }
                @Override public String getType(android.net.Uri u) { return null; }
                @Override public android.database.Cursor query(android.net.Uri u, String[] p, String s, String[] a,
                        String sort) { return null; }
                @Override public android.net.Uri insert(android.net.Uri u, android.content.ContentValues v) { return null; }
                @Override public int update(android.net.Uri u, android.content.ContentValues v, String s, String[] a) { return 0; }
                @Override public int delete(android.net.Uri u, String s, String[] a) { return 0; }
                @Override public ParcelFileDescriptor openFile(android.net.Uri u, String mode) throws java.io.FileNotFoundException {
                    check("rw".equals(mode) && uri.equals(u), "provider receives the original file mode and URI");
                    return providerEnd;
                }
                @Override public android.content.res.AssetFileDescriptor openAssetFile(android.net.Uri u, String mode)
                        throws java.io.FileNotFoundException {
                    check("rw".equals(mode) && uri.equals(u), "asset provider receives the original mode and URI");
                    return new android.content.res.AssetFileDescriptor(assetEnd, 13, 17);
                }
                @Override public android.content.res.AssetFileDescriptor openTypedAssetFile(android.net.Uri u,
                        String mime, android.os.Bundle options) throws java.io.FileNotFoundException {
                    check(uri.equals(u) && "text/plain".equals(mime) &&
                        "fixture".equals(options.getString("key")), "typed asset parameters");
                    return new android.content.res.AssetFileDescriptor(typedEnd, 7, 9);
                }
            };
            SharedMicrogServiceRouter router = new SharedMicrogServiceRouter(new android.content.ContextWrapper(null),
                intent -> null, null, new SharedMicrogServiceRouter.ProviderResolver() {
                    @Override public android.content.pm.ProviderInfo resolve(String ignored) { return info; }
                    @Override public android.content.ContentProvider provider(String ignored) { return provider; }
                });
            router.enableProviderDescriptors();
            Marker clientMarker = new Marker(clientSocket.getInputStream(), clientSocket.getOutputStream(), toClient, toServer);
            Marker serverMarker = new Marker(serverSocket.getInputStream(), serverSocket.getOutputStream(), toServer, toClient);
            BinderBridge server = new BinderBridge(serverSocket.getInputStream(), serverSocket.getOutputStream(),
                router.root(), serverSocket::close, -1, 0, serverMarker);
            BinderBridge client = new BinderBridge(clientSocket.getInputStream(), clientSocket.getOutputStream(),
                null, clientSocket::close, -1, 0, clientMarker);
            try {
                SharedMicrogClientRouter proxy = new SharedMicrogClientRouter(client.remoteRoot(), Runnable::run);
                try (ParcelFileDescriptor returned = proxy.provider(authority).openFile(uri, "rw")) {
                    android.system.Os.write(returned.getFileDescriptor(), new byte[] {42}, 0, 1);
                    byte[] read = new byte[1];
                    check(android.system.Os.read(peer.getFileDescriptor(), read, 0, 1) == 1 && read[0] == 42,
                        "client writes directly to the original provider endpoint");
                    returned.closeWithError("provider error");
                }
                try { peer.checkError(); throw new AssertionError("reliable provider status was lost"); }
                catch (java.io.IOException expected) {
                    check("provider error".equals(expected.getMessage()), "provider error reaches the client");
                }
                try (android.content.res.AssetFileDescriptor asset = proxy.provider(authority).openAssetFile(uri, "rw")) {
                    check(asset.getStartOffset() == 13 && asset.getLength() == 17 &&
                        asset.getParcelFileDescriptor().canDetectErrors(),
                        "asset range and reliable descriptor are preserved over Binder");
                    asset.getParcelFileDescriptor().closeWithError("asset error");
                }
                try { assetPeer.checkError(); throw new AssertionError("asset descriptor status was lost"); }
                catch (java.io.IOException expected) {
                    check("asset error".equals(expected.getMessage()), "asset descriptor error reaches the client");
                }
                android.os.Bundle options = new android.os.Bundle();
                options.putString("key", "fixture");
                try (android.content.res.AssetFileDescriptor asset =
                        proxy.provider(authority).openTypedAssetFile(uri, "text/plain", options)) {
                    check(asset.getStartOffset() == 7 && asset.getLength() == 9 &&
                        asset.getParcelFileDescriptor().canDetectErrors(), "typed asset range and reliable descriptor");
                    android.system.Os.write(asset.getFileDescriptor(), new byte[] {43}, 0, 1);
                    byte[] read = new byte[1];
                    check(android.system.Os.read(typedPeer.getFileDescriptor(), read, 0, 1) == 1 && read[0] == 43,
                        "typed asset uses the provider descriptor");
                    asset.getParcelFileDescriptor().closeWithError("typed asset error");
                }
                try { typedPeer.checkError(); throw new AssertionError("typed asset descriptor status was lost"); }
                catch (java.io.IOException expected) {
                    check("typed asset error".equals(expected.getMessage()), "typed asset descriptor error");
                }
            } finally {
                client.close(); server.close(); router.close();
                client.awaitClosed(); server.awaitClosed();
            }
        }
        check(android.system.Os.openCount() == 0, "provider descriptor transfer leaked descriptors");
    }

    private static void providerReplyFailureClosesDescriptor() throws Exception {
        String authority = "com.google.fixture.failure";
        android.content.pm.ProviderInfo info = new android.content.pm.ProviderInfo();
        info.packageName = "com.google.android.gms";
        info.authority = authority;
        info.exported = info.enabled = true;
        ParcelFileDescriptor[] pair = ParcelFileDescriptor.createReliableSocketPair();
        LinkedBlockingQueue<int[]> toClient = new LinkedBlockingQueue<>(), toServer = new LinkedBlockingQueue<>();
        try (ParcelFileDescriptor providerEnd = pair[0]; ParcelFileDescriptor peer = pair[1];
             ServerSocket listener = new ServerSocket(0);
             Socket clientSocket = new Socket("127.0.0.1", listener.getLocalPort());
             Socket serverSocket = listener.accept()) {
            android.content.ContentProvider provider = new android.content.ContentProvider() {
                @Override public boolean onCreate() { return true; }
                @Override public String getType(android.net.Uri u) { return null; }
                @Override public android.database.Cursor query(android.net.Uri u, String[] p, String s, String[] a, String sort) { return null; }
                @Override public android.net.Uri insert(android.net.Uri u, android.content.ContentValues v) { return null; }
                @Override public int update(android.net.Uri u, android.content.ContentValues v, String s, String[] a) { return 0; }
                @Override public int delete(android.net.Uri u, String s, String[] a) { return 0; }
                @Override public ParcelFileDescriptor openFile(android.net.Uri u, String mode) { return providerEnd; }
            };
            SharedMicrogServiceRouter router = new SharedMicrogServiceRouter(new android.content.ContextWrapper(null),
                intent -> null, null, new SharedMicrogServiceRouter.ProviderResolver() {
                    @Override public android.content.pm.ProviderInfo resolve(String ignored) { return info; }
                    @Override public android.content.ContentProvider provider(String ignored) { return provider; }
                });
            router.enableProviderDescriptors();
            Marker serverMarker = new Marker(serverSocket.getInputStream(), serverSocket.getOutputStream(), toServer, toClient);
            BinderBridge.MarkerTransport failing = new BinderBridge.MarkerTransport() {
                @Override public void send(int[] descriptors) throws java.io.IOException {
                    if (descriptors.length != 0) throw new java.io.IOException("injected response failure");
                    serverMarker.send(descriptors);
                }
                @Override public int[] receive() throws java.io.IOException { return serverMarker.receive(); }
            };
            BinderBridge server = new BinderBridge(serverSocket.getInputStream(), serverSocket.getOutputStream(),
                router.root(), serverSocket::close, -1, 0, failing);
            BinderBridge client = new BinderBridge(clientSocket.getInputStream(), clientSocket.getOutputStream(),
                null, clientSocket::close, -1, 0,
                new Marker(clientSocket.getInputStream(), clientSocket.getOutputStream(), toClient, toServer));
            try {
                Parcel data = Parcel.obtain(), reply = Parcel.obtain();
                try {
                    data.writeString(authority);
                    data.writeString("content://" + authority + "/file");
                    data.writeString("r");
                    try {
                        client.remoteRoot().transact(SharedMicrogServiceRouter.PROVIDER_OPEN_DESCRIPTOR, data, reply, 0);
                        throw new AssertionError("provider reply unexpectedly succeeded");
                    } catch (android.os.RemoteException expected) { }
                } finally { data.recycle(); reply.recycle(); }
                server.awaitClosed();
                try { peer.checkError(); throw new AssertionError("missing failed transfer status"); }
                catch (java.io.IOException expected) {
                    check("Binder descriptor transfer failed".equals(expected.getMessage()), "failed transfer status");
                }
                long deadline = System.nanoTime() + TimeUnit.SECONDS.toNanos(5);
                while (providerEnd.getFileDescriptor().valid() && System.nanoTime() < deadline) Thread.yield();
                check(!providerEnd.getFileDescriptor().valid(), "failed provider reply retained its descriptor");
            } finally {
                client.close(); server.close(); router.close();
                client.awaitClosed(); server.awaitClosed();
            }
        }
        check(android.system.Os.openCount() == 0, "failed provider reply leaked descriptors");
    }

    public static void main(String[] args) throws Exception {
        invalidWireDoesNotImport();
        failureKeepsReturnedDescriptor();
        invalidFrameClosesDescriptors();
        providerDescriptorRoundTrip();
        providerReplyFailureClosesDescriptor();
        LinkedBlockingQueue<int[]> toClient = new LinkedBlockingQueue<>(), toServer = new LinkedBlockingQueue<>();
        try (ServerSocket listener = new ServerSocket(0);
             Socket clientSocket = new Socket("127.0.0.1", listener.getLocalPort());
             Socket serverSocket = listener.accept()) {
            Marker clientMarker = new Marker(clientSocket.getInputStream(), clientSocket.getOutputStream(), toClient, toServer);
            Marker serverMarker = new Marker(serverSocket.getInputStream(), serverSocket.getOutputStream(), toServer, toClient);
            java.util.concurrent.atomic.AtomicReference<ParcelFileDescriptor> serverReceived = new java.util.concurrent.atomic.AtomicReference<>();
            java.util.concurrent.CountDownLatch oneWay = new java.util.concurrent.CountDownLatch(1);
            IBinder root = new Binder() {
                @Override protected boolean onTransact(int code, Parcel data, Parcel reply, int flags) {
                    if (code == 2) {
                        ParcelFileDescriptor received = data.readTypedObject(ParcelFileDescriptor.CREATOR);
                        try { received.close(); }
                        catch (java.io.IOException e) { throw new IllegalStateException(e); }
                        oneWay.countDown();
                        return true;
                    }
                    if (code != 1 && code != 3) return false;
                    ParcelFileDescriptor received = data.readTypedObject(ParcelFileDescriptor.CREATOR);
                    serverReceived.set(received);
                    check(received.canDetectErrors(), "status descriptor is transferred");
                    if (code == 3)
                        received.writeToParcel(reply, android.os.Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                    else reply.writeTypedObject(received, android.os.Parcelable.PARCELABLE_WRITE_RETURN_VALUE);
                    return true;
                }
            };
            BinderBridge server = new BinderBridge(serverSocket.getInputStream(), serverSocket.getOutputStream(),
                root, serverSocket::close, -1, 0, serverMarker);
            BinderBridge client = new BinderBridge(clientSocket.getInputStream(), clientSocket.getOutputStream(),
                null, clientSocket::close, -1, 0, clientMarker);
            ParcelFileDescriptor[] pair = ParcelFileDescriptor.createReliableSocketPair();
            Parcel data = Parcel.obtain(), reply = Parcel.obtain();
            try {
                data.writeTypedObject(pair[0], 0);
                check(client.remoteRoot().transact(1, data, reply, 0), "round trip");
                ParcelFileDescriptor returned = reply.readTypedObject(ParcelFileDescriptor.CREATOR);
                check(returned.canDetectErrors(), "returned status descriptor");
                returned.closeWithError("failure");
                try { pair[1].checkError(); throw new AssertionError("missing remote error"); }
                catch (java.io.IOException expected) { check("failure".equals(expected.getMessage()), "error status"); }
                Parcel tooMany = Parcel.obtain(), ignored = Parcel.obtain();
                try {
                    for (int i = 0; i < 17; i++) tooMany.writeFileDescriptor(pair[1].getFileDescriptor());
                    try { client.remoteRoot().transact(1, tooMany, ignored, 0); throw new AssertionError("FD limit"); }
                    catch (android.os.RemoteException expected) {}
                    check(pair[1].getFileDescriptor().valid(), "failed transfer closed original");
                } finally { tooMany.recycle(); ignored.recycle(); }
                Parcel async = Parcel.obtain();
                try {
                    async.writeTypedObject(pair[1], 0);
                    check(client.remoteRoot().transact(2, async, null, IBinder.FLAG_ONEWAY), "one-way send");
                    check(oneWay.await(5, TimeUnit.SECONDS), "one-way delivery");
                } finally { async.recycle(); }
                ParcelFileDescriptor[] directPair = ParcelFileDescriptor.createReliableSocketPair();
                Parcel direct = Parcel.obtain(), directReply = Parcel.obtain();
                try {
                    direct.writeTypedObject(directPair[0], 0);
                    check(client.remoteRoot().transact(3, direct, directReply, 0), "direct return");
                    ParcelFileDescriptor directResult = ParcelFileDescriptor.CREATOR.createFromParcel(directReply);
                    check(directResult.canDetectErrors(), "direct return status descriptor");
                    directResult.close();
                } finally {
                    direct.recycle(); directReply.recycle(); directPair[0].close(); directPair[1].close();
                }
            } finally {
                data.recycle(); reply.recycle();
                if (serverReceived.get() != null) serverReceived.get().close();
                pair[0].close(); pair[1].close();
                client.close(); server.close();
                client.awaitClosed(); server.awaitClosed();
            }
        }
        check(android.system.Os.openCount() == 0, "descriptors leaked");
        System.out.println("BinderBridgeFdTest: PASS");
    }
}
