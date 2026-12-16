#include "core/IAppRepository.h"
#include "core/Validation.h"
#include "sync/IOperationLog.h"

#include <QtTest>
#include <type_traits>

using namespace ThatDoIt;

namespace {

QDateTime timestamp()
{
    return QDateTime(QDate(2026, 1, 2), QTime(12, 0), Qt::UTC);
}

Space validSpace()
{
    Space space;
    space.id = createId();
    space.name = QStringLiteral("Работа");
    space.kind = Space::Kind::Category;
    space.syncScope = Space::SyncScope::UserDevices;
    space.createdAt = timestamp();
    return space;
}

Entry validPoint()
{
    Entry entry;
    entry.id = createId();
    entry.spaceId = createId();
    entry.kind = Entry::Kind::Point;
    entry.text = QStringLiteral("Обычный пункт");
    entry.date = QDate(2026, 1, 2);
    entry.position = 0;
    entry.createdAt = timestamp();
    return entry;
}

Operation validOperation()
{
    Operation operation;
    operation.opId = createId();
    operation.deviceId = createId();
    operation.sequence = 1;
    operation.authorId = createId();
    operation.spaceId = createId();
    operation.entityId = createId();
    operation.type = QStringLiteral("entry.create");
    operation.payload = QJsonObject{{QStringLiteral("text"), QStringLiteral("Пункт")}};
    operation.causalState.insert(createId(), 4);
    operation.createdAt = timestamp();
    return operation;
}

} // namespace

class CoreSmokeTest : public QObject
{
    Q_OBJECT

private slots:
    void identifiersAreUuidBased()
    {
        const Id first = createId();
        const Id second = createId();
        QVERIFY(isValidId(first));
        QVERIFY(isValidId(second));
        QVERIFY(first != second);
        QVERIFY(!isValidId(QString()));
        QVERIFY(!isValidId(QStringLiteral("not-a-device-id")));
    }

    void spaceContract()
    {
        const Space space = validSpace();
        QString error;
        QVERIFY2(validate(space, &error), qPrintable(error));

        Space invalid = space;
        invalid.name = QStringLiteral("  ");
        QVERIFY(!validate(invalid));

        invalid = space;
        invalid.syncScope = static_cast<Space::SyncScope>(99);
        QVERIFY(!validate(invalid));
    }

    void entryContract()
    {
        Entry point = validPoint();
        QString error;
        QVERIFY2(validate(point, &error), qPrintable(error));
        QVERIFY(point.isTopLevel());
        QVERIFY(!point.isCompleted());
        QCOMPARE(point.position, 0);

        point.completedAt = timestamp();
        QVERIFY(point.isCompleted());
        QVERIFY(validate(point));

        point.parentId = createId();
        QVERIFY(!point.isTopLevel());
        QVERIFY(validate(point));

        Entry invalid = point;
        invalid.parentId = QStringLiteral("");
        QVERIFY(!validate(invalid));

        invalid = point;
        invalid.date = QDate();
        QVERIFY(!validate(invalid));

        invalid = point;
        invalid.position = -1;
        QVERIFY(!validate(invalid));

        invalid = point;
        invalid.description = QStringLiteral("У пункта нет описания");
        QVERIFY(!validate(invalid));

        Entry task = validPoint();
        task.id = createId();
        task.kind = Entry::Kind::Task;
        task.description = QStringLiteral("Описание задачи");
        task.time = QTime(15, 30);
        QVERIFY2(validate(task, &error), qPrintable(error));
    }

    void operationContract()
    {
        const Operation operation = validOperation();
        QString error;
        QVERIFY2(validate(operation, &error), qPrintable(error));
        QCOMPARE(operation.schemaVersion, Operation::CurrentSchemaVersion);

        Operation invalid = operation;
        invalid.opId = QStringLiteral("invalid");
        QVERIFY(!validate(invalid));

        invalid = operation;
        invalid.deviceId = QString();
        QVERIFY(!validate(invalid));

        invalid = operation;
        invalid.sequence = 0;
        QVERIFY(!validate(invalid));

        invalid = operation;
        invalid.causalState.insert(operation.deviceId, 0);
        QVERIFY(!validate(invalid));
    }

    void attachmentDeviceAndConflictContracts()
    {
        AttachmentMetadata attachment;
        attachment.sha256 = QString(64, QLatin1Char('a'));
        attachment.size = 128;
        attachment.mimeType = QStringLiteral("image/png");
        attachment.displayName = QStringLiteral("photo.png");
        QString error;
        QVERIFY2(validate(attachment, &error), qPrintable(error));

        AttachmentMetadata invalidAttachment = attachment;
        invalidAttachment.displayName = QStringLiteral("../photo.png");
        QVERIFY(!validate(invalidAttachment));

        Device device;
        device.id = createId();
        device.ownerId = createId();
        device.name = QStringLiteral("Телефон");
        device.platform = Device::Platform::Android;
        QVERIFY2(validate(device, &error), qPrintable(error));

        Conflict conflict;
        conflict.id = createId();
        conflict.spaceId = createId();
        conflict.entityId = createId();
        conflict.field = QStringLiteral("text");
        conflict.operationIds = {createId(), createId()};
        conflict.createdAt = timestamp();
        QVERIFY2(validate(conflict, &error), qPrintable(error));
        QVERIFY(!conflict.isResolved());

        conflict.resolutionOperationId = createId();
        QVERIFY(conflict.isResolved());
        QVERIFY(validate(conflict));
    }

    void uiAndSyncCompileAgainstAbstractContracts()
    {
        static_assert(std::is_abstract_v<IAppRepository>, "UI repository must remain abstract");
        static_assert(std::is_abstract_v<IOperationLog>, "Sync journal must remain abstract");

        IAppRepository *repository = nullptr;
        IOperationLog *operationLog = nullptr;
        QCOMPARE(repository, nullptr);
        QCOMPARE(operationLog, nullptr);
    }
};

QTEST_GUILESS_MAIN(CoreSmokeTest)

#include "tst_core_smoke.moc"
