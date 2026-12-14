#include "../picker_host.cpp"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QImage>
#include <cassert>
#include <ctime>
#include <thread>
#include <utime.h>

namespace {
int replies = 0;
int outcome = -1;
QByteArray contents(const QString &path)
{
    QFile file(path);
    assert(file.open(QIODevice::ReadOnly));
    return file.readAll();
}
}

extern "C" void megler_pick_done(unsigned id, int status, int count, const char *const *)
{
    assert(id == 42 && count == 0);
    ++replies;
    outcome = status;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    assert(guestExternalUrl("https://example.test/continue?state=a%2Bb%26c").toEncoded() ==
           "https://example.test/continue?state=a%2Bb%26c");
    assert(guestExternalUrl("mailto:").toEncoded() == "mailto:");
    assert(guestExternalUrl("sms:").toEncoded() == "sms:");
    assert(guestExternalUrl("file:///tmp/private.txt").isEmpty());
    assert(guestExternalUrl("intent://launch").isEmpty());
    assert(guestExternalUrl("https://user:secret@example.test/").isEmpty());
    assert(guestExternalUrl("https://@example.test/").isEmpty());
    assert(guestExternalUrl("mailto:///path").isEmpty());
    assert(guestExternalUrl("https://").isEmpty());
    assert(guestExternalUrl("https://example.test/\nmalformed").isEmpty());
    QTemporaryDir temporary;
    assert(temporary.isValid());
    const QString pictures = temporary.path() + QStringLiteral("/Pictures with spaces");
    assert(QDir().mkdir(pictures));
    const QString source = temporary.path() + QStringLiteral("/photo.jpg");
    QImage image(3, 2, QImage::Format_RGB32);
    image.fill(Qt::red);
    assert(image.save(source, "JPEG"));
    QString error;
    const QString shared = publishImage(source, QStringLiteral("image/jpeg"), pictures, &error);
    assert(!shared.isEmpty() && contents(shared) == contents(source));
    assert(QFileInfo(shared).permissions() == (QFile::ReadOwner | QFile::WriteOwner | QFile::ReadUser | QFile::WriteUser));
    assert(publishImage(source, QStringLiteral("application/pdf"), pictures, &error).isEmpty());
    assert(publishImage(source, QStringLiteral("image/jpeg"), pictures + QStringLiteral("/missing"), &error).isEmpty());
    const QString linked = temporary.path() + QStringLiteral("/linked.jpg");
    assert(QFile::link(source, linked));
    assert(publishImage(linked, QStringLiteral("image/jpeg"), pictures, &error).isEmpty());

    const QString otherPictures = temporary.path() + QStringLiteral("/OtherPictures");
    assert(QDir().mkdir(otherPictures));
    assert(QFile::link(pictures, otherPictures + QStringLiteral("/.androidcompatibilitylayer-viewer")));
    assert(publishImage(source, QStringLiteral("image/*"), otherPictures, &error).isEmpty());

    const QString oversized = temporary.path() + QStringLiteral("/large.jpg");
    QFile large(oversized);
    assert(large.open(QIODevice::WriteOnly) && large.resize(64LL * 1024 * 1024 + 1));
    large.close();
    assert(publishImage(oversized, QStringLiteral("image/jpeg"), pictures, &error).isEmpty());
    const QString untouched = QFileInfo(shared).dir().filePath(QStringLiteral("keep.jpg"));
    assert(QFile::copy(source, untouched));
    utimbuf times = {std::time(nullptr) - 2 * 86400, std::time(nullptr) - 2 * 86400};
    assert(utime(shared.toLocal8Bit().constData(), &times) == 0);
    assert(utime(untouched.toLocal8Bit().constData(), &times) == 0);
    assert(!publishImage(source, QStringLiteral("image/*"), pictures, &error).isEmpty());
    assert(!QFileInfo::exists(shared) && QFileInfo::exists(untouched));

    const QString fullPictures = temporary.path() + QStringLiteral("/FullPictures");
    const QString fullCache = fullPictures + QStringLiteral("/.androidcompatibilitylayer-viewer");
    assert(QDir().mkpath(fullCache));
    for (int i = 0; i < 64; ++i) {
        QFile file(fullCache + QStringLiteral("/image-00000000-0000-0000-0000-%1.jpg").arg(i, 12, 16, QLatin1Char('0')));
        assert(file.open(QIODevice::WriteOnly) && file.write("x") == 1);
    }
    assert(publishImage(source, QStringLiteral("image/jpeg"), fullPictures, &error).isEmpty());

    qputenv("HOME", temporary.path().toUtf8());
    assert(QDir().mkpath(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation)));
    AuroraPickerHost picker;
    picker.setUiReady(true);
    const megler_system_host host = picker.host();
    assert(host.open_image(host.user, 42, source.toUtf8().constData(), "image/jpeg"));
    picker.stop();
    assert(replies == 1 && outcome == MEGLER_PICK_CANCELED);
    QCoreApplication::processEvents();
    assert(replies == 1);
    picker.setUiReady(true);
    assert(host.open_image(host.user, 42, source.toUtf8().constData(), "image/jpeg"));
    assert(QMetaObject::invokeMethod(&picker, "openImageOnUi", Qt::DirectConnection,
        Q_ARG(QString, QStringLiteral("2"))));
    const auto invokers = picker.findChildren<RuntimeManager::IntentsInvoker *>();
    assert(!invokers.isEmpty());
    emit invokers.last()->replyReceived(QJsonObject(), RuntimeManager::Error());
    assert(replies == 2 && outcome == MEGLER_PICK_OK);
    const QDir cache(QStandardPaths::writableLocation(QStandardPaths::PicturesLocation) +
                     QStringLiteral("/.androidcompatibilitylayer-viewer"));
    const QStringList retained = cache.entryList(QDir::Files | QDir::Hidden);
    assert(retained.size() == 2);
    for (const QString &name : retained)
        assert(contents(cache.filePath(name)) == contents(source));
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCoreApplication::processEvents();
    assert(replies == 2);
    assert(host.open_image(host.user, 42, source.toUtf8().constData(), "image/jpeg"));
    QElapsedTimer timer;
    timer.start();
    while (replies < 3 && timer.elapsed() < 2000) QCoreApplication::processEvents();
    assert(replies == 3 && outcome == MEGLER_PICK_FAILED);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    assert(host.open_url);
    host.open_url(host.user, "file:///tmp/private.txt");
    std::thread guest([&] { host.open_url(host.user, "mailto:"); });
    guest.join();
    picker.stop();
    picker.setUiReady(true);
    QCoreApplication::sendPostedEvents(&picker, QEvent::MetaCall);
    assert(picker.findChildren<RuntimeManager::IntentsInvoker *>().isEmpty());
    host.open_url(host.user, "mailto:");
    host.open_url(host.user, "sms:");
    QCoreApplication::sendPostedEvents(&picker, QEvent::MetaCall);
    const auto urlInvokers = picker.findChildren<RuntimeManager::IntentsInvoker *>();
    assert(urlInvokers.size() == 1);
    emit urlInvokers.constFirst()->replyReceived(QJsonObject(), RuntimeManager::Error());
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    assert(picker.findChildren<RuntimeManager::IntentsInvoker *>().isEmpty() && replies == 3);
    return 0;
}
