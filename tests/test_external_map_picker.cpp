// test_external_map_picker.cpp
// The picker of Add 2-D Map to Session (issue #584): what an accepted dialog
// selected reaches the caller, a cancelled one gives nothing, and a window that
// closes while it is open gives nothing and touches nothing. A stand-in dialog
// replaces the file browser (which needs a backend to list files).

#include "ExternalMapPicker.h"

#include <QApplication>
#include <QDialog>
#include <QTest>
#include <QTimer>

using namespace Qt::StringLiterals;

namespace {

class FakePicker : public QDialog
{
public:
    explicit FakePicker(QWidget *parent) : QDialog(parent) {}
    QStringList selectedFilePaths() const { return { u"/data/a.fits"_s, u"/data/b.fits"_s }; }
};

}   // namespace

class TestExternalMapPicker : public QObject
{
    Q_OBJECT
private slots:
    void anAcceptedPickerHandsOverItsSelection()
    {
        QWidget owner;
        auto *dialog = new FakePicker(&owner);
        QPointer<FakePicker> watch(dialog);
        QTimer::singleShot(0, dialog, &QDialog::accept);
        const auto paths = visivo::externalmap::runFilePicker(&owner, dialog);
        QVERIFY(paths.has_value());
        QCOMPARE(*paths, (QStringList{ u"/data/a.fits"_s, u"/data/b.fits"_s }));
        QVERIFY(!watch);   // and the dialog is gone, deleted by the caller
    }

    void aCancelledPickerGivesNothing()
    {
        QWidget owner;
        auto *dialog = new FakePicker(&owner);
        QTimer::singleShot(0, dialog, &QDialog::reject);
        const auto paths = visivo::externalmap::runFilePicker(&owner, dialog);
        QVERIFY(paths.has_value());
        QVERIFY(paths->isEmpty());
    }

    void aWindowClosedMeanwhileGivesNoAnswer()
    {
        auto *owner = new QWidget;
        auto *dialog = new FakePicker(owner);
        QTimer::singleShot(0, owner, [owner]() { delete owner; });
        const auto paths = visivo::externalmap::runFilePicker(owner, dialog);
        QVERIFY(!paths.has_value());
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    TestExternalMapPicker t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_external_map_picker.moc"
