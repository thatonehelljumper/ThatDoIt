#include "core/AttachmentPolicy.h"
#include "storage/SqliteRepository.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <memory>

using namespace ThatDoIt;

namespace {

class TemporaryPaths final : public IStoragePaths
{
public:
    explicit TemporaryPaths(QString path)
        : m_path(std::move(path))
    {
    }

    [[nodiscard]] QString dataDirectory() const override
    {
        return m_path;
    }

private:
    QString m_path;
};

QByteArray pngBytes()
{
    return QByteArray::fromBase64(
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAQAAAC1HAwCAAAAC0lEQVR42mNk+A8AAQUBAScY42YAAAAASUVORK5CYII=");
}

bool writeBytes(const QString &path, const QByteArray &bytes)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    const bool written = file.write(bytes) == bytes.size();
    file.close();
    return written;
}

struct Fixture
{
    QTemporaryDir directory;
    std::unique_ptr<SqliteRepository> repository;
    QString error;

    Fixture()
    {
        openRepository();
    }

    QString dataPath() const
    {
        return QDir(directory.path()).filePath(QStringLiteral("data"));
    }

    QString sourcePath(const QString &name = QStringLiteral("my photo.png")) const
    {
        return QDir(directory.path()).filePath(name);
    }

    void openRepository()
    {
        repository = std::make_unique<SqliteRepository>(std::make_unique<TemporaryPaths>(dataPath()));
    }

    bool open()
    {
        return directory.isValid() && repository->open(&error);
    }

    bool reopen()
    {
        repository.reset();
        openRepository();
        return repository->open(&error);
    }
};

Entry makeEntry(const QString &text)
{
    Entry entry;
    entry.id = createId();
    entry.spaceId = SqliteRepository::builtInDiaryId();
    entry.kind = Entry::Kind::Task;
    entry.text = text;
    entry.description = QString();
    entry.date = QDate(2026, 12, 16);
    entry.createdAt = QDateTime(QDate(2026, 12, 16), QTime(12, 0), Qt::UTC);
    return entry;
}

QVector<Operation> localOperations(const std::unique_ptr<SqliteRepository> &repository)
{
    return repository->operations(repository->deviceId(), 1, repository->lastSequence(repository->deviceId()));
}

int countOperations(const QVector<Operation> &operations, const QString &type)
{
    return static_cast<int>(std::count_if(operations.cbegin(), operations.cend(), [&type](const Operation &operation) {
        return operation.type == type;
    }));
}

QString sha256(const QByteArray &bytes)
{
    return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

} // namespace

class AttachmentTest : public QObject
{
    Q_OBJECT

private slots:
    void deduplicatesBlobAndRestoresLinksAfterReopen()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        QVERIFY(writeBytes(fixture.sourcePath(), pngBytes()));
        Entry first = makeEntry(QStringLiteral("Первая задача"));
        Entry second = makeEntry(QStringLiteral("Вторая задача"));
        QVERIFY2(fixture.repository->createEntry(first, &fixture.error), qPrintable(fixture.error));
        QVERIFY2(fixture.repository->createEntry(second, &fixture.error), qPrintable(fixture.error));

        const QUrl source = QUrl::fromLocalFile(fixture.sourcePath());
        const auto firstMetadata = fixture.repository->addImageAttachment(first.id, source, &fixture.error);
        QVERIFY2(firstMetadata, qPrintable(fixture.error));
        const auto secondMetadata = fixture.repository->addImageAttachment(second.id, source, &fixture.error);
        QVERIFY2(secondMetadata, qPrintable(fixture.error));
        QCOMPARE(firstMetadata->sha256, sha256(pngBytes()));
        QCOMPARE(secondMetadata->sha256, firstMetadata->sha256);
        QCOMPARE(firstMetadata->size, qint64(pngBytes().size()));
        QCOMPARE(firstMetadata->mimeType, QStringLiteral("image/png"));
        QCOMPARE(firstMetadata->displayName, QStringLiteral("my photo.png"));
        QCOMPARE(fixture.repository->attachments(first.id).size(), 1);
        QCOMPARE(fixture.repository->attachments(second.id).size(), 1);
        QCOMPARE(countOperations(localOperations(fixture.repository), QStringLiteral("entry.attachment_add")), 2);

        const QString blobPath = fixture.repository->attachmentBlobPath(firstMetadata->sha256);
        QVERIFY(!blobPath.isEmpty());
        QCOMPARE(QFileInfo(blobPath).size(), qint64(pngBytes().size()));
        QCOMPARE(QDir(QFileInfo(blobPath).absolutePath()).entryList(QDir::Files).size(), 1);
        QVERIFY(QFileInfo::exists(fixture.sourcePath()));

        const Id firstId = first.id;
        const Id secondId = second.id;
        const QString expectedHash = firstMetadata->sha256;
        QVERIFY2(fixture.reopen(), qPrintable(fixture.error));
        QCOMPARE(fixture.repository->schemaVersion(), 7);
        QCOMPARE(fixture.repository->attachments(firstId).size(), 1);
        QCOMPARE(fixture.repository->attachments(secondId).size(), 1);
        QCOMPARE(fixture.repository->attachments(firstId).front().displayName, QStringLiteral("my photo.png"));
        QVERIFY(fixture.repository->hasAttachmentBlob(expectedHash));
        QVERIFY(fixture.repository->missingBlobHashes().isEmpty());

        const auto repeated = fixture.repository->addImageAttachment(firstId, source, &fixture.error);
        QVERIFY2(repeated, qPrintable(fixture.error));
        QCOMPARE(fixture.repository->attachments(firstId).size(), 1);
        QCOMPARE(countOperations(localOperations(fixture.repository), QStringLiteral("entry.attachment_add")), 2);
        QCOMPARE(QDir(QFileInfo(blobPath).absolutePath()).entryList(QDir::Files).size(), 1);
    }

    void removingOneLinkPreservesOtherLinksAndBlob()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        QVERIFY(writeBytes(fixture.sourcePath(), pngBytes()));
        Entry first = makeEntry(QStringLiteral("Первая ссылка"));
        Entry second = makeEntry(QStringLiteral("Вторая ссылка"));
        QVERIFY(fixture.repository->createEntry(first));
        QVERIFY(fixture.repository->createEntry(second));
        const QUrl source = QUrl::fromLocalFile(fixture.sourcePath());
        const auto metadata = fixture.repository->addImageAttachment(first.id, source, &fixture.error);
        QVERIFY2(metadata, qPrintable(fixture.error));
        QVERIFY(fixture.repository->addImageAttachment(second.id, source, &fixture.error));

        QVERIFY2(fixture.repository->removeAttachment(first.id, metadata->sha256, &fixture.error), qPrintable(fixture.error));
        QVERIFY(fixture.repository->attachments(first.id).isEmpty());
        QCOMPARE(fixture.repository->attachments(second.id).size(), 1);
        QVERIFY(fixture.repository->hasAttachmentBlob(metadata->sha256));
        QVERIFY(QFileInfo::exists(fixture.sourcePath()));
        QCOMPARE(countOperations(localOperations(fixture.repository), QStringLiteral("entry.attachment_remove")), 1);

        QVERIFY2(fixture.repository->removeAttachment(first.id, metadata->sha256, &fixture.error), qPrintable(fixture.error));
        QCOMPARE(countOperations(localOperations(fixture.repository), QStringLiteral("entry.attachment_remove")), 1);
        QVERIFY(fixture.repository->hasAttachmentBlob(metadata->sha256));
        QVERIFY(!fixture.repository->removeAttachment(first.id, QStringLiteral("../not-a-hash"), &fixture.error));
    }

    void remoteLinksExposeMissingHashesUntilBlobIsImported()
    {
        Fixture source;
        Fixture target;
        QVERIFY2(source.open(), qPrintable(source.error));
        QVERIFY2(target.open(), qPrintable(target.error));
        QVERIFY(writeBytes(source.sourcePath(), pngBytes()));
        Entry entry = makeEntry(QStringLiteral("Удалённое изображение"));
        QVERIFY(source.repository->createEntry(entry));
        const auto metadata = source.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(source.sourcePath()), &source.error);
        QVERIFY2(metadata, qPrintable(source.error));

        const QVector<Operation> sent = localOperations(source.repository);
        QCOMPARE(sent.size(), 2);
        QVERIFY2(target.repository->applyRemote(sent, &target.error), qPrintable(target.error));
        QCOMPARE(target.repository->attachments(entry.id).size(), 1);
        QCOMPARE(target.repository->attachments(entry.id).front().sha256, metadata->sha256);
        QVERIFY(!target.repository->hasAttachmentBlob(metadata->sha256));
        QCOMPARE(target.repository->missingBlobHashes(), QVector<QString>({metadata->sha256}));
        QVERIFY(target.repository->entry(entry.id));

        // Importing the selected content also repairs an already known link without
        // adding a duplicate local operation or attachment row.
        const auto restored = target.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(source.sourcePath()), &target.error);
        QVERIFY2(restored, qPrintable(target.error));
        QVERIFY(target.repository->hasAttachmentBlob(metadata->sha256));
        QVERIFY(target.repository->missingBlobHashes().isEmpty());
        QCOMPARE(target.repository->attachments(entry.id).size(), 1);
        QCOMPARE(target.repository->lastSequence(target.repository->deviceId()), Operation::Sequence(0));

        QVERIFY2(target.repository->applyRemote(sent, &target.error), qPrintable(target.error));
        QCOMPARE(target.repository->attachments(entry.id).size(), 1);
        QVERIFY(source.repository->removeAttachment(entry.id, metadata->sha256));
        const Operation removal = localOperations(source.repository).back();
        QCOMPARE(removal.type, QStringLiteral("entry.attachment_remove"));
        QVERIFY2(target.repository->applyRemote({removal}, &target.error), qPrintable(target.error));
        QVERIFY(target.repository->attachments(entry.id).isEmpty());
        QVERIFY(target.repository->hasAttachmentBlob(metadata->sha256));
        QVERIFY(target.repository->missingBlobHashes().isEmpty());
    }

    void networkChunkRejectsHashMismatchAndAcceptsVerifiedRetry()
    {
        Fixture source;
        Fixture target;
        QVERIFY2(source.open(), qPrintable(source.error));
        QVERIFY2(target.open(), qPrintable(target.error));
        QVERIFY(writeBytes(source.sourcePath(), pngBytes()));
        Entry entry = makeEntry(QStringLiteral("Проверка сетевого изображения"));
        QVERIFY(source.repository->createEntry(entry));
        const auto metadata = source.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(source.sourcePath()), &source.error);
        QVERIFY2(metadata, qPrintable(source.error));
        const QVector<Operation> sent = localOperations(source.repository);
        QVERIFY2(target.repository->applyRemote(sent, &target.error), qPrintable(target.error));

        QVERIFY(!target.repository->receiveAttachmentBlobChunk(
            metadata->sha256, metadata->size, 1, QByteArray(), &target.error));
        QCOMPARE(target.repository->incomingAttachmentBlobSize(metadata->sha256), 0);
        QVERIFY(!target.repository->receiveAttachmentBlobChunk(
            metadata->sha256, metadata->size, 0, QByteArray(metadata->size, 'x'), &target.error));
        QVERIFY(target.error.contains(QStringLiteral("SHA-256")));
        QVERIFY(!target.repository->hasAttachmentBlob(metadata->sha256));
        QCOMPARE(target.repository->incomingAttachmentBlobSize(metadata->sha256), 0);

        QVERIFY2(target.repository->receiveAttachmentBlobChunk(
            metadata->sha256, metadata->size, 0, pngBytes(), &target.error), qPrintable(target.error));
        QVERIFY(target.repository->hasAttachmentBlob(metadata->sha256));
        QCOMPARE(target.repository->incomingAttachmentBlobSize(metadata->sha256), 0);
    }

    void rejectsWrongTypeEmptyAndOversizedFilesWithoutVisibleBlob()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        Entry entry = makeEntry(QStringLiteral("Проверка ограничений"));
        QVERIFY(fixture.repository->createEntry(entry));

        QVERIFY(writeBytes(fixture.sourcePath(QStringLiteral("not-image.png")), QByteArray("plain text")));
        QVERIFY(!fixture.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(fixture.sourcePath(QStringLiteral("not-image.png"))), &fixture.error));
        QVERIFY(fixture.error.contains(QStringLiteral("Supported formats")));
        QVERIFY(fixture.repository->attachments(entry.id).isEmpty());

        QVERIFY(writeBytes(fixture.sourcePath(QStringLiteral("empty.png")), QByteArray()));
        QVERIFY(!fixture.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(fixture.sourcePath(QStringLiteral("empty.png"))), &fixture.error));
        QVERIFY(fixture.error.contains(QStringLiteral("empty")));

        const QString largePath = fixture.sourcePath(QStringLiteral("large.png"));
        {
            QFile large(largePath);
            QVERIFY(large.open(QIODevice::WriteOnly));
            QVERIFY(large.seek(AttachmentPolicy::MaximumImageBytes));
            QVERIFY(large.putChar('x'));
        }
        QVERIFY(!fixture.repository->addImageAttachment(entry.id, QUrl::fromLocalFile(largePath), &fixture.error));
        QVERIFY(fixture.error.contains(QStringLiteral("20 MiB")));
        QVERIFY(fixture.repository->attachments(entry.id).isEmpty());
        QVERIFY(fixture.repository->missingBlobHashes().isEmpty());
        QVERIFY(fixture.repository->attachmentBlobPath(QStringLiteral("../../secret")).isEmpty());
    }

    void interruptedTemporaryCopyNeverAppearsAsVerifiedBlob()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        Entry entry = makeEntry(QStringLiteral("Возобновление копирования"));
        QVERIFY(fixture.repository->createEntry(entry));
        const QString expectedHash = sha256(pngBytes());
        const QString blobs = QDir(fixture.dataPath()).filePath(QStringLiteral("blobs"));
        QVERIFY(QDir().mkpath(blobs));
        QVERIFY(writeBytes(QDir(blobs).filePath(expectedHash + QStringLiteral(".part")), pngBytes().left(12)));
        QVERIFY(!fixture.repository->hasAttachmentBlob(expectedHash));
        QVERIFY(fixture.repository->attachmentBlobPath(expectedHash).isEmpty());

        QVERIFY(writeBytes(fixture.sourcePath(), pngBytes()));
        const auto imported = fixture.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(fixture.sourcePath()), &fixture.error);
        QVERIFY2(imported, qPrintable(fixture.error));
        QCOMPARE(imported->sha256, expectedHash);
        QVERIFY(fixture.repository->hasAttachmentBlob(expectedHash));
        QCOMPARE(QFileInfo(fixture.repository->attachmentBlobPath(expectedHash)).size(), qint64(pngBytes().size()));
        QVERIFY(QFile::remove(QDir(blobs).filePath(expectedHash + QStringLiteral(".part"))));
    }

    void attachmentLinkAndOperationCommitOrRollBackTogether()
    {
        Fixture fixture;
        QVERIFY2(fixture.open(), qPrintable(fixture.error));
        QVERIFY(writeBytes(fixture.sourcePath(), pngBytes()));
        Entry entry = makeEntry(QStringLiteral("Атомарная ссылка"));
        QVERIFY(fixture.repository->createEntry(entry));
        const Operation::Sequence before = fixture.repository->lastSequence(fixture.repository->deviceId());
        const QString connectionName = QStringLiteral("attachment_failure_%1").arg(createId());
        {
            QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
            database.setDatabaseName(fixture.repository->databasePath());
            QVERIFY(database.open());
            QSqlQuery query(database);
            QVERIFY(query.exec(QStringLiteral(
                "CREATE TRIGGER fail_attachment_operation BEFORE INSERT ON operations "
                "WHEN NEW.type = 'entry.attachment_add' "
                "BEGIN SELECT RAISE(ABORT, 'forced attachment journal failure'); END")));

            QVERIFY(!fixture.repository->addImageAttachment(
                entry.id, QUrl::fromLocalFile(fixture.sourcePath()), &fixture.error));
            QVERIFY(fixture.repository->attachments(entry.id).isEmpty());
            QCOMPARE(fixture.repository->lastSequence(fixture.repository->deviceId()), before);
            QVERIFY(fixture.repository->hasAttachmentBlob(sha256(pngBytes())));

            QVERIFY(query.exec(QStringLiteral("DROP TRIGGER fail_attachment_operation")));
            database.close();
        }
        QSqlDatabase::removeDatabase(connectionName);

        const auto imported = fixture.repository->addImageAttachment(
            entry.id, QUrl::fromLocalFile(fixture.sourcePath()), &fixture.error);
        QVERIFY2(imported, qPrintable(fixture.error));
        QCOMPARE(fixture.repository->attachments(entry.id).size(), 1);
        QCOMPARE(fixture.repository->lastSequence(fixture.repository->deviceId()), before + 1);
        const Operation operation = localOperations(fixture.repository).back();
        QCOMPARE(operation.type, QStringLiteral("entry.attachment_add"));
        QCOMPARE(operation.entityId, entry.id);
        QCOMPARE(operation.payload.value(QStringLiteral("sha256")).toString(), imported->sha256);
        QCOMPARE(operation.payload.value(QStringLiteral("mime_type")).toString(), imported->mimeType);
        QCOMPARE(qint64(operation.payload.value(QStringLiteral("size")).toDouble()), imported->size);
        QCOMPARE(operation.payload.value(QStringLiteral("display_name")).toString(), imported->displayName);
    }
};

QTEST_GUILESS_MAIN(AttachmentTest)

#include "tst_attachments.moc"
