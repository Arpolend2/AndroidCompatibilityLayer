package ru.androidcompatibilitylayer.storehelper

import android.app.Activity
import android.os.Bundle
import android.os.SystemClock
import android.text.Html
import android.util.Log
import android.view.WindowManager
import com.aurora.gplayapi.PlayClient
import com.aurora.gplayapi.api.TopChartType
import com.aurora.gplayapi.device.DeviceRegistry
import com.aurora.gplayapi.engine.OkHttpEngine
import com.aurora.gplayapi.model.App
import com.aurora.gplayapi.model.AppFile
import com.aurora.gplayapi.session.DefaultPlaySessions
import com.aurora.gplayapi.web.WebPlayClient
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.TimeoutCancellationException
import kotlinx.coroutines.cancel
import kotlinx.coroutines.cancelAndJoin
import kotlinx.coroutines.delay
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeout
import okhttp3.Dispatcher
import okhttp3.OkHttpClient
import okhttp3.Request
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.FileOutputStream
import java.io.IOException
import java.security.MessageDigest
import java.util.Locale
import java.util.UUID
import java.util.concurrent.TimeUnit
import java.util.zip.ZipEntry
import java.util.zip.ZipOutputStream
import kotlin.coroutines.coroutineContext

class StoreHelperActivity : Activity() {
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.IO)
    private val http = OkHttpClient.Builder()
        .connectTimeout(30, TimeUnit.SECONDS)
        .readTimeout(90, TimeUnit.SECONDS)
        .callTimeout(0, TimeUnit.SECONDS)
        .build()
    private val engine = OkHttpEngine(http)
    private val web = WebPlayClient(engine, Locale.getDefault())
    private val play = PlayClient(
        engine,
        DefaultPlaySessions(engine, DeviceRegistry.default, Locale.getDefault())
    )
    private val concurrentUpdatesPlay = PlayClient(
        engine,
        DefaultPlaySessions(engine, DeviceRegistry.default, Locale.getDefault())
    )

    private lateinit var protocolDirectory: File
    private lateinit var outputDirectory: File
    private var lastRequestId = ""
    private var lastDetailsRequestId = ""
    private val browseOutputLock = Any()
    private var activeBrowseId = ""

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(
            WindowManager.LayoutParams.FLAG_NOT_FOCUSABLE or
                WindowManager.LayoutParams.FLAG_NOT_TOUCHABLE or
                WindowManager.LayoutParams.FLAG_NOT_TOUCH_MODAL
        )
        val externalFiles = getExternalFilesDir(null)
        if (externalFiles == null) {
            Log.e(TAG, "External app storage is unavailable.")
            finish()
            return
        }
        protocolDirectory = File(externalFiles, "native-store")
        outputDirectory = File(protocolDirectory, "output")
        if (!protocolDirectory.mkdirs() && !protocolDirectory.isDirectory ||
            !outputDirectory.mkdirs() && !outputDirectory.isDirectory
        ) {
            Log.e(TAG, "Cannot create the store helper protocol directory.")
            finish()
            return
        }
        scope.launch {
            while (isActive) {
                readRequest()
                delay(POLL_INTERVAL_MS)
            }
        }
        scope.launch {
            while (isActive) {
                readDetailsRequest()
                delay(POLL_INTERVAL_MS)
            }
        }
        for (channel in listOf("browse", "updates")) {
            scope.launch { readConcurrentRequests(channel) }
        }
    }

    override fun onDestroy() {
        scope.cancel()
        http.dispatcher.cancelAll()
        http.connectionPool.evictAll()
        super.onDestroy()
    }

    private suspend fun readRequest() {
        val requestFile = File(protocolDirectory, "request.json")
        if (!requestFile.isFile) return
        val request = try {
            JSONObject(requestFile.readText(Charsets.UTF_8))
        } catch (exception: Exception) {
            Log.e(TAG, "Cannot read the manager request.", exception)
            return
        }
        val id = request.optString("requestId")
        if (!REQUEST_ID.matches(id) || id == lastRequestId) return
        lastRequestId = id
        try {
            when (request.optString("action")) {
                "search" -> search(id, request.optString("query"))
                "popular" -> popular(id)
                "download" -> download(id, request.optString("packageName"),
                    request.optString("minimumVersionCode"))
                "updates" -> checkUpdates(id, request.getJSONArray("packages"))
                else -> throw IllegalArgumentException("Unsupported store helper request.")
            }
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (exception: Exception) {
            Log.e(TAG, "Store request failed.", exception)
            writeResult(JSONObject()
                .put("requestId", id)
                .put("ok", false)
                .put("action", request.optString("action"))
                .put("error", exception.message ?: exception.javaClass.simpleName))
        }
    }

    private suspend fun readConcurrentRequests(channel: String) {
        var lastId = ""
        var job: Job? = null
        var browseHttp: OkHttpClient? = null
        val requestFile = File(protocolDirectory, "$channel-request.json")
        try {
            while (scope.isActive) {
                val request = try {
                    if (requestFile.isFile) JSONObject(requestFile.readText(Charsets.UTF_8)) else null
                } catch (exception: Exception) {
                    Log.e(TAG, "Cannot read the concurrent store request.", exception)
                    null
                }
                val id = request?.optString("requestId") ?: ""
                if (request != null && REQUEST_ID.matches(id) && id != lastId) {
                    lastId = id
                    if (channel == "browse") {
                        synchronized(browseOutputLock) { activeBrowseId = id }
                        job?.cancel()
                        browseHttp?.dispatcher?.cancelAll()
                    } else {
                        job?.cancelAndJoin()
                    }
                    browseHttp = if (channel == "browse" && request.optString("action") != "cancel")
                        http.newBuilder().dispatcher(Dispatcher()).build() else null
                    val requestWeb = browseHttp?.let { WebPlayClient(OkHttpEngine(it), Locale.getDefault()) } ?: web
                    job = if (request.optString("action") == "cancel") null else scope.launch {
                        try {
                            when (request.optString("action")) {
                                "search" -> if (channel == "browse") search(id, request.optString("query"), channel, requestWeb)
                                    else throw IllegalArgumentException("Invalid store request channel.")
                                "popular" -> if (channel == "browse") popular(id, channel, requestWeb)
                                    else throw IllegalArgumentException("Invalid store request channel.")
                                "updates" -> if (channel == "updates") checkUpdates(id, request.getJSONArray("packages"), channel)
                                    else throw IllegalArgumentException("Invalid store request channel.")
                                else -> throw IllegalArgumentException("Unsupported store helper request.")
                            }
                        } catch (cancelled: CancellationException) {
                            throw cancelled
                        } catch (exception: Exception) {
                            if (!isActive) return@launch
                            Log.e(TAG, "Concurrent store request failed.", exception)
                            writeResult(JSONObject().put("requestId", id).put("ok", false)
                                .put("action", request.optString("action"))
                                .put("error", exception.message ?: exception.javaClass.simpleName), channel)
                        }
                    }
                }
                delay(POLL_INTERVAL_MS)
            }
        } finally {
            job?.cancel()
            browseHttp?.dispatcher?.cancelAll()
        }
    }

    private suspend fun search(id: String, query: String, channel: String = "", client: WebPlayClient = web) {
        val normalized = query.trim()
        require(normalized.isNotEmpty() && normalized.length <= 128) {
            "Enter a search query of 1-128 characters."
        }
        writeProgress(id, "Searching Google Play...", -1, channel)
        coroutineContext.ensureActive()
        val apps = client.search.results(normalized).clusters
            .flatMap { cluster -> cluster.apps }
        writeApps(id, "search", apps, channel, client)
    }

    private suspend fun popular(id: String, channel: String = "", client: WebPlayClient = web) {
        writeProgress(id, "", -1, channel)
        coroutineContext.ensureActive()
        val apps = client.charts.cluster("APPLICATION", TopChartType.TOP_SELLING_FREE).apps
        writeApps(id, "popular", apps, channel, client)
    }

    private suspend fun checkUpdates(id: String, packages: JSONArray, channel: String = "") {
        val results = JSONArray()
        val seen = mutableSetOf<String>()
        for (index in 0 until packages.length()) {
            val packageName = packages.getString(index)
            require(PACKAGE_NAME.matches(packageName) && seen.add(packageName)) {
                "Invalid app package list."
            }
            writeProgress(id, "", -1, channel)
            val item = JSONObject().put("packageName", packageName)
            try {
                // Web metadata does not include versionCode; the Play API supplies it.
                val client = if (channel == "updates") concurrentUpdatesPlay else play
                val playApp = withTimeout(30_000) { client.apps.details(packageName) }
                require(playApp.packageName == packageName && playApp.versionCode > 0) {
                    "Google Play did not return an app version."
                }
                item.put("versionCode", playApp.versionCode.toString())
                    .put("versionName", playApp.versionName.take(128))
            } catch (timeout: TimeoutCancellationException) {
                Log.w(TAG, "App update check timed out.")
            } catch (cancelled: CancellationException) {
                throw cancelled
            } catch (exception: Exception) {
                Log.w(TAG, "Could not check an app update.")
            }
            results.put(item)
        }
        writeResult(JSONObject().put("requestId", id).put("ok", true)
            .put("action", "updates").put("updates", results), channel)
    }

    private suspend fun readDetailsRequest() {
        val requestFile = File(protocolDirectory, "details-request.json")
        if (!requestFile.isFile) return
        val request = try {
            JSONObject(requestFile.readText(Charsets.UTF_8))
        } catch (exception: Exception) {
            Log.e(TAG, "Cannot read the store details request.", exception)
            return
        }
        val id = request.optString("requestId")
        if (!REQUEST_ID.matches(id) || id == lastDetailsRequestId) return
        lastDetailsRequestId = id
        val packageName = request.optString("packageName")
        val result = JSONObject().put("requestId", id).put("packageName", packageName)
        try {
            require(PACKAGE_NAME.matches(packageName)) { "Invalid app package name." }
            val app = web.apps.details(packageName)
            require(app.packageName == packageName) { "Google Play returned a different app package." }
            val screenshots = JSONArray()
            app.screenshots.asSequence()
                .map { it.url }
                .filter { it.startsWith("https://") && it.length <= 2048 }
                .distinct()
                .take(MAX_SCREENSHOTS)
                .forEach { screenshots.put(it) }
            result.put("ok", true).put("screenshots", screenshots)
        } catch (cancelled: CancellationException) {
            throw cancelled
        } catch (exception: Exception) {
            Log.e(TAG, "Could not load store screenshots.", exception)
            result.put("ok", false)
        }
        writeJson(File(protocolDirectory, "details-result.json"), result)
    }

    private suspend fun writeApps(id: String, action: String, candidates: List<App>, channel: String = "",
                                  client: WebPlayClient = web) {
        val selected = candidates
            .filter { PACKAGE_NAME.matches(it.packageName) }
            .distinctBy { it.packageName }
            .take(MAX_SEARCH_RESULTS)
        val apps = JSONArray()
        selected.forEachIndexed { index, candidate ->
            coroutineContext.ensureActive()
            if (action != "popular")
                writeProgress(id, "Loading app details ${index + 1}/${selected.size}...", -1, channel)
            val app = if (candidate.displayName.isBlank())
                client.apps.details(candidate.packageName) else candidate
            apps.put(JSONObject()
                .put("packageName", app.packageName)
                .put("title", app.displayName.ifBlank { app.packageName })
                .put("developer", app.developerName)
                .put("iconUrl", app.iconArtwork.url.takeIf { it.startsWith("https://") } ?: "")
                .put("description", Html.fromHtml(
                    app.description.ifBlank { app.shortDescription },
                    Html.FROM_HTML_MODE_COMPACT
                ).toString().trim().take(MAX_DESCRIPTION_LENGTH)))
        }
        writeResult(JSONObject()
            .put("requestId", id)
            .put("ok", true)
            .put("action", action)
            .put("apps", apps), channel)
    }

    private suspend fun download(id: String, packageName: String, minimumVersionCode: String) {
        require(PACKAGE_NAME.matches(packageName)) { "Invalid app package name." }
        awaitDownloadResume(id)
        writeProgress(id, "Loading app details...", -1)
        val app = play.apps.details(packageName)
        awaitDownloadResume(id)
        if (minimumVersionCode.isNotEmpty()) {
            val installed = minimumVersionCode.toLong()
            require(installed > 0 && app.versionCode > installed) {
                "The app is no longer newer than the installed version."
            }
        }
        require(app.packageName == packageName) { "Google Play returned a different app package." }
        require(app.versionCode > 0) { "Google Play returned an invalid app version." }
        require(app.offerType > 0) { "Google Play did not return a supported app offer." }
        require(app.assetPacks.isEmpty()) {
            "This app uses asset packs that the manager cannot install."
        }

        writeProgress(id, "Resolving app files...", -1)
        val files = play.delivery.resolve(packageName, app.versionCode, app.offerType)
        awaitDownloadResume(id)
        val apkFiles = files.filter { it.type == AppFile.Type.BASE || it.type == AppFile.Type.SPLIT }
        val expansionFiles = files.filter { it.type == AppFile.Type.OBB || it.type == AppFile.Type.PATCH }
        require(apkFiles.count { it.type == AppFile.Type.BASE } == 1) {
            "Google Play did not return exactly one base APK."
        }
        require(apkFiles.size <= MAX_APK_COUNT) { "The app has too many APK splits to install." }
        require(expansionFiles.size <= MAX_EXPANSION_COUNT) {
            "The app has too many expansion files to install."
        }
        require(files.size == apkFiles.size + expansionFiles.size) {
            "Google Play returned an unsupported app file."
        }
        require(files.none { it.patch != null }) {
            "Google Play returned a binary patch instead of a complete app."
        }
        val totalSize = files.fold(0L) { total, file ->
            require(file.size > 0 && file.size <= MAX_ARCHIVE_SIZE - total) {
                "The app files exceed the manager's 512 MiB import limit."
            }
            total + file.size
        }
        val expansionManifest = if (expansionFiles.isEmpty()) null else JSONObject()
            .put("package_name", packageName)
            .put("expansions", JSONArray().apply {
                expansionFiles.forEach { file ->
                    val name = expansionPath(packageName, file)
                    put(JSONObject()
                        .put("file", name)
                        .put("install_path", name))
                }
            })
        val manifestBytes = expansionManifest?.toString()?.toByteArray(Charsets.UTF_8)
        require(totalSize + (manifestBytes?.size ?: 0) <= MAX_ARCHIVE_SIZE) {
            "The app files exceed the manager's 512 MiB import limit."
        }

        val archiveId = UUID.fromString(id).toString()
        require(archiveId == id) { "Invalid download request ID." }
        val extension = if (expansionFiles.isEmpty()) "apks" else "xapk"
        val archive = File(outputDirectory, "$archiveId.$extension")
        val partial = File(outputDirectory, "$archiveId.$extension.part")
        check(!archive.exists() && partial.createNewFile()) {
            "The temporary app bundle already exists."
        }
        try {
            withContext(Dispatchers.IO) {
                ZipOutputStream(FileOutputStream(partial)).use { zip ->
                    if (manifestBytes != null) {
                        zip.putNextEntry(ZipEntry("manifest.json"))
                        zip.write(manifestBytes)
                        zip.closeEntry()
                    }
                    var downloaded = 0L
                    var lastProgressAt = 0L
                    var lastProgressPercent = -1
                    files.forEachIndexed { index, file ->
                        awaitDownloadResume(id)
                        val entryName = when (file.type) {
                            AppFile.Type.BASE -> "base.apk"
                            AppFile.Type.SPLIT -> "split_${index}.apk"
                            AppFile.Type.OBB, AppFile.Type.PATCH -> expansionPath(packageName, file)
                        }
                        downloaded += downloadIntoZip(id, zip, file, entryName, downloaded, totalSize) {
                            val percent = it
                            val now = SystemClock.elapsedRealtime()
                            if (percent != lastProgressPercent && (percent == 100 || now - lastProgressAt >= 500)) {
                                writeProgress(id, "Downloading app files...", percent)
                                lastProgressAt = now
                                lastProgressPercent = percent
                            }
                        }
                    }
                }
            }
            awaitDownloadResume(id)
            check(partial.length() > 0 && partial.renameTo(archive)) {
                "Could not save the completed app bundle."
            }
        } catch (exception: Exception) {
            partial.delete()
            throw exception
        }
        writeResult(JSONObject()
            .put("requestId", id)
            .put("ok", true)
            .put("action", "download")
            .put("packageName", packageName)
            .put("archivePath", archive.absolutePath)
            .put("archiveType", extension))
    }

    private suspend fun awaitDownloadResume(requestId: String) {
        val control = File(protocolDirectory, "download-control.json")
        while (true) {
            if (!control.exists()) return
            val state = JSONObject(control.readText(Charsets.UTF_8))
            if (state.optString("requestId") != requestId || !state.getBoolean("paused")) return
            delay(POLL_INTERVAL_MS)
        }
    }

    private suspend fun downloadIntoZip(
        requestId: String,
        zip: ZipOutputStream,
        file: AppFile,
        entryName: String,
        alreadyDownloaded: Long,
        totalSize: Long,
        reportProgress: (Int) -> Unit
    ): Long {
        require(file.url.startsWith("https://")) { "Google Play returned an insecure download URL." }
        require(file.sha1.matches(HEX_SHA1)) { "Google Play returned an invalid file checksum." }
        if (file.sha256.isNotEmpty()) {
            require(file.sha256.matches(HEX_SHA256)) { "Google Play returned an invalid file checksum." }
        }
        val sha1 = MessageDigest.getInstance("SHA-1")
        val sha256 = MessageDigest.getInstance("SHA-256")
        zip.putNextEntry(ZipEntry(entryName))
        var actual = 0L
        var retries = 0
        val buffer = ByteArray(64 * 1024)
        while (true) {
            awaitDownloadResume(requestId)
            val builder = Request.Builder().url(file.url).get()
            if (actual > 0) builder.header("Range", "bytes=$actual-")
            var readFailure: IOException? = null
            http.newCall(builder.build()).execute().use { response ->
                require(response.isSuccessful) { "Google Play file download failed (HTTP ${response.code})." }
                require(response.request.url.isHttps) { "Google Play redirected to an insecure download URL." }
                if (actual > 0) {
                    val range = response.header("Content-Range") ?: ""
                    val match = Regex("^bytes (\\d+)-(\\d+)/(\\d+)$").matchEntire(range)
                    require(response.code == 206 && match != null &&
                        match.groupValues[1].toLongOrNull() == actual &&
                        match.groupValues[2].toLongOrNull() == file.size - 1 &&
                        match.groupValues[3].toLongOrNull() == file.size) {
                        "Google Play cannot resume this download."
                    }
                }
                val body = response.body ?: throw IllegalStateException("Google Play returned an empty file.")
                body.byteStream().use { input ->
                    while (true) {
                        awaitDownloadResume(requestId)
                        val count = try {
                            input.read(buffer)
                        } catch (exception: IOException) {
                            if (actual != file.size) readFailure = exception
                            break
                        }
                        awaitDownloadResume(requestId)
                        if (count < 0) {
                            if (actual != file.size) readFailure = IOException("The download ended early.")
                            break
                        }
                        actual += count
                        require(actual <= file.size && actual <= totalSize) {
                            "Google Play sent a file larger than advertised."
                        }
                        zip.write(buffer, 0, count)
                        sha1.update(buffer, 0, count)
                        sha256.update(buffer, 0, count)
                        val percent = ((alreadyDownloaded + actual) * 100 / totalSize).toInt()
                        reportProgress(percent.coerceIn(0, 100))
                    }
                }
            }
            if (readFailure == null) break
            if (++retries > 3 || actual >= file.size) throw readFailure!!
        }
        zip.closeEntry()
        require(actual == file.size) { "The downloaded file size does not match Google Play metadata." }
        require(sha1.digest().hex().equals(file.sha1, ignoreCase = true)) {
            "The downloaded file failed its SHA-1 check."
        }
        if (file.sha256.isNotEmpty()) {
            require(sha256.digest().hex().equals(file.sha256, ignoreCase = true)) {
                "The downloaded file failed its SHA-256 check."
            }
        }
        return actual
    }

    private fun expansionPath(packageName: String, file: AppFile): String {
        val name = file.name
        require(name.isNotBlank() && name.matches(SAFE_FILE_NAME)) {
            "Google Play returned an unsafe expansion file name."
        }
        return "Android/obb/$packageName/$name"
    }

    private fun writeProgress(id: String, status: String, percent: Int, channel: String = "") {
        writeChannelJson(File(protocolDirectory, if (channel.isEmpty()) "progress.json" else "$channel-progress.json"), JSONObject()
            .put("requestId", id)
            .put("status", status)
            .put("progress", percent), channel)
    }

    private fun writeResult(result: JSONObject, channel: String = "") {
        writeChannelJson(File(protocolDirectory, if (channel.isEmpty()) "result.json" else "$channel-result.json"), result, channel)
    }

    private fun writeChannelJson(destination: File, value: JSONObject, channel: String) {
        if (channel == "browse") {
            synchronized(browseOutputLock) {
                if (value.optString("requestId") == activeBrowseId) writeJson(destination, value)
            }
        } else {
            writeJson(destination, value)
        }
    }

    private fun writeJson(destination: File, value: JSONObject) {
        val temporary = File(destination.parentFile, "${destination.name}.tmp")
        FileOutputStream(temporary).use { output ->
            output.write(value.toString().toByteArray(Charsets.UTF_8))
            output.fd.sync()
        }
        android.system.Os.rename(temporary.absolutePath, destination.absolutePath)
    }

    private fun ByteArray.hex(): String = joinToString("") { byte -> "%02x".format(byte) }

    private companion object {
        const val TAG = "ACLNativeStore"
        const val POLL_INTERVAL_MS = 250L
        const val MAX_SEARCH_RESULTS = 15
        const val MAX_DESCRIPTION_LENGTH = 32000
        const val MAX_SCREENSHOTS = 20
        const val MAX_APK_COUNT = 11
        const val MAX_EXPANSION_COUNT = 16
        const val MAX_ARCHIVE_SIZE = 512L * 1024 * 1024
        val REQUEST_ID = Regex("^[A-Za-z0-9_-]{1,80}$")
        val PACKAGE_NAME = Regex("^[A-Za-z_][A-Za-z0-9_]*(\\.[A-Za-z_][A-Za-z0-9_]*)+$")
        val SAFE_FILE_NAME = Regex("^[A-Za-z0-9._-]{1,200}$")
        val HEX_SHA1 = Regex("^[0-9a-fA-F]{40}$")
        val HEX_SHA256 = Regex("^[0-9a-fA-F]{64}$")
    }
}
