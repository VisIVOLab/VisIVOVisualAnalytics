// test_lut_panel.cpp
// The colour map editor, built offscreen: the one widget the floating dialog and
// the panel under a viewer both host, the panel's live editing, and the toggle
// that shows it and remembers the choice. A process of its own because it links
// QtWidgets and VTK, which the main suite deliberately does not.

#include "LUTCustomizerDialog.h"
#include "LUTCustomizerWidget.h"
#include "LutEditorPrefs.h"
#include "LutPanelDock.h"
#include "ColorMaps.h"
#include "LutScale.h"
#include "theme/SegmentedToggle.h"
#include "qcustomplot.h"

#include <vtkFloatArray.h>
#include <vtkImageData.h>
#include <vtkLookupTable.h>
#include <vtkNew.h>
#include <vtkPointData.h>

#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QToolButton>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QMainWindow>
#include <QPointer>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

namespace {

// 8 x 8 ramp 0..63, enough for a histogram and a range.
vtkSmartPointer<vtkImageData> rampImage()
{
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetDimensions(8, 8, 1);
    vtkNew<vtkFloatArray> scalars;
    scalars->SetNumberOfComponents(1);
    scalars->SetNumberOfTuples(64);
    for (int i = 0; i < 64; ++i)
        scalars->SetValue(i, static_cast<float>(i));
    image->GetPointData()->SetScalars(scalars);
    return image;
}

vtkSmartPointer<vtkLookupTable> ramp0to63()
{
    auto lut = vtkSmartPointer<vtkLookupTable>::New();
    lut->SetObjectName(ColorMaps::DefaultColorMap);
    lut->SetTableRange(0.0, 63.0);
    return lut;
}

QAbstractButton *buttonLabelled(QWidget *root, const QString &text)
{
    for (auto *b : root->findChildren<QAbstractButton *>())
        if (b->text().remove(QLatin1Char('&')) == text)
            return b;
    return nullptr;
}

// The text of a function of a source file of the window: from its definition to the closing
// brace at the start of a line. The image window is not built here (it needs the whole app), so
// its wiring is read.
QString functionBody(const QString &file, const QString &signature)
{
    QFile source(QStringLiteral(VISIVO_REPO_ROOT) + QLatin1Char('/') + file);
    if (!source.open(QIODevice::ReadOnly | QIODevice::Text))
        return {};
    const QString text = QString::fromUtf8(source.readAll());
    const qsizetype from = text.indexOf(signature);
    const qsizetype to = from < 0 ? -1 : text.indexOf(QStringLiteral("\n}\n"), from);
    return to < 0 ? QString() : text.mid(from, to - from);
}

// NoFocus: the platform never gave the editor the focus, so the run says nothing.
enum class Teardown { NoFocus, CalledBack, NotCalledBack };

// What the image window does with qApp's focusChanged, around a colour editor window of its
// own. Says whether the slot ran once the window's destructor had begun.
Teardown destroyWithEditorFocused(bool severFirst)
{
    bool destroying = false;
    bool calledBack = false;

    class Viewer : public QMainWindow
    {
    public:
        Viewer(bool sever, bool &destroying) : m_sever(sever), m_destroying(destroying) {}
        ~Viewer() override
        {
            m_destroying = true;
            if (m_sever)
                QObject::disconnect(qApp, nullptr, this, nullptr);
        }

    private:
        const bool m_sever;
        bool &m_destroying;
    };

    auto *viewer = new Viewer(severFirst, destroying);
    QObject::connect(qApp, &QApplication::focusChanged, viewer,
                     [&destroying, &calledBack](QWidget *, QWidget *) {
                         calledBack = calledBack || destroying;
                     });
    viewer->show();
    auto *editor = new LUTCustomizerDialog(viewer);
    editor->show();
    editor->activateWindow();
    auto *field = editor->findChild<QLineEdit *>(QStringLiteral("lineMin"));
    viewer->hide();   // as closing does; the editor window stays on show
    editor->activateWindow();
    if (field)
        field->setFocus();
    const bool focused =
            QTest::qWaitFor([field]() { return field && field->hasFocus(); }, 2000);
    delete viewer;
    if (!focused)
        return Teardown::NoFocus;
    return calledBack ? Teardown::CalledBack : Teardown::NotCalledBack;
}

}  // namespace

class TestLutPanel : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void dialogHostsTheEditorAndKeepsItsApi();
    void dialogKeepsApplyAndNeedsIt();
    void unbindLetsGoOfTheLayersImageAndTable();
    void theEditorSaysWhichEndOfTheRangeWasTouched();
    void aConstantPlaneOpensOnASpanAroundItsValue();
    void aCrossedRangeIsRefusedWithANote();
    void aCrossedRangeMovesTheAutoEndOfAHostThatHasOne();
    void twoTypedEndsThatCrossAreRefusedWhateverTheHost();
    void showLutRangeKeepsAnEndBeingTyped();
    void aCrossedRangeKeepsThePendingColourMap();
    void aHostCanRefuseACrossedRange();
    void aCrossedLogRangeNeedsAPositiveMax();
    void aLayerHostSaysWhyALogMaxIsRefused();
    void resettingAnEndClearsTheRefusalInAnApplyEditor();
    void theEndsShownStayDistinctAfterAHostMovedOne();
    void panelEditorEditsLive();
    void bindingTheEditorIsNotAnEdit();
    void aTypedRangeAppliesWhenTheFieldIsLeft();
    void draggingALineAppliesOnRelease();
    void thePanelToggleShowsAndRemembers();
    void closingThePanelKeepsThePanelChoice();
    void poppingOutGoesBackToTheWindow();
    void aViewerGoingWithItsEditorOpenIsNotCalledBackByTheApplication();
    void theImageWindowCutsTheApplicationSignalsFirstOfAll();
    void anEditorBoundAgainAfterAMapPickKeepsTheNewMapOnApply();
    void theImageWindowBindsItsEditorsAgainAfterAChangeFromOutside();

private:
    QTemporaryDir m_settingsDir;
};

void TestLutPanel::initTestCase()
{
    // The remembered choice goes to a folder of this run, not the user's settings.
    QCoreApplication::setOrganizationName(QStringLiteral("VisIVOLutPanelTest"));
    QCoreApplication::setApplicationName(QStringLiteral("lutpanel"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, m_settingsDir.path());
}

void TestLutPanel::dialogHostsTheEditorAndKeepsItsApi()
{
    LUTCustomizerDialog dialog;
    QVERIFY(dialog.editor());
    QCOMPARE(dialog.editor()->parentWidget(), &dialog);
    QVERIFY(!dialog.editor()->liveApply());

    auto image = rampImage();
    auto lut = ramp0to63();
    dialog.init(image, lut, LutScale::Mode::Sqrt, 2.0);
    QCOMPARE(dialog.scaleMode(), LutScale::Mode::Sqrt);
    QCOMPARE(dialog.scaleGamma(), 2.0);
}

void TestLutPanel::dialogKeepsApplyAndNeedsIt()
{
    LUTCustomizerDialog dialog;
    auto image = rampImage();
    auto lut = ramp0to63();
    dialog.init(image, lut, LutScale::Mode::Linear, 2.0);
    QSignalSpy updated(&dialog, &LUTCustomizerDialog::lutUpdated);

    // A change in the window waits for Apply, as it always did.
    auto *scale = dialog.findChild<SegmentedToggle *>(QStringLiteral("comboScale"));
    QVERIFY(scale);
    scale->setCurrentIndex(static_cast<int>(LutScale::Mode::Sqrt));
    QCOMPARE(updated.count(), 0);

    auto *apply = buttonLabelled(&dialog, QStringLiteral("Apply"));
    QVERIFY(apply);
    QVERIFY(apply->isVisibleTo(&dialog));
    apply->click();
    QCOMPARE(updated.count(), 1);
    QCOMPARE(dialog.scaleMode(), LutScale::Mode::Sqrt);
}

void TestLutPanel::unbindLetsGoOfTheLayersImageAndTable()
{
    // A layer removed while the editor is bound to it (a field of the cube window): the
    // editor must not keep its plane or its table alive.
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    const int imageRefs = image->GetReferenceCount();
    const int lutRefs = lut->GetReferenceCount();
    editor.unbind();
    QCOMPARE(image->GetReferenceCount(), imageRefs - 1);
    QCOMPARE(lut->GetReferenceCount(), lutRefs - 1);
    QVERIFY(!editor.isEnabled());
    // Bound again, it works as before.
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    editor.setEnabled(true);
    QCOMPARE(editor.scaleMode(), LutScale::Mode::Linear);
}

void TestLutPanel::theEditorSaysWhichEndOfTheRangeWasTouched()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QCOMPARE(editor.minEnd(), LUTCustomizerWidget::RangeEnd::Untouched);
    QCOMPARE(editor.maxEnd(), LUTCustomizerWidget::RangeEnd::Untouched);
    // Typing in Min only: Min is typed, Max untouched.
    auto *lineMin = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    QVERIFY(lineMin);
    lineMin->clear();
    QTest::keyClicks(lineMin, QStringLiteral("5"));
    QVERIFY(editor.rangeEdited());
    QCOMPARE(editor.minEnd(), LUTCustomizerWidget::RangeEnd::Typed);
    QCOMPARE(editor.maxEnd(), LUTCustomizerWidget::RangeEnd::Untouched);
    // Binding again starts from nothing touched.
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QCOMPARE(editor.minEnd(), LUTCustomizerWidget::RangeEnd::Untouched);
    QVERIFY(!editor.rangeEdited());
}

namespace {
QString hintText(QWidget *editor)
{
    // The note line is one of the editor's labels: all their texts together, to look in.
    QString all;
    for (auto *label : editor->findChildren<QLabel *>())
        all += label->text() + QLatin1Char('\n');
    return all;
}

void typeEnd(QLineEdit *line, const QString &text, bool finish)
{
    line->setText(text);
    emit line->textEdited(text);
    if (finish)
        emit line->editingFinished();
}
}  // namespace

void TestLutPanel::aConstantPlaneOpensOnASpanAroundItsValue()
{
    // A plane of one value (a variable that is constant in the run): the table has no width. The
    // editor opens on a small span around the value, and a Min typed below it is taken, not
    // refused as "Min must be below Max"; the reset buttons put back that span.
    auto image = vtkSmartPointer<vtkImageData>::New();
    image->SetDimensions(4, 4, 1);
    vtkNew<vtkFloatArray> scalars;
    scalars->SetNumberOfComponents(1);
    scalars->SetNumberOfTuples(16);
    for (int i = 0; i < 16; ++i)
        scalars->SetValue(i, 1.0f);
    image->GetPointData()->SetScalars(scalars);
    auto lut = vtkSmartPointer<vtkLookupTable>::New();
    lut->SetObjectName(ColorMaps::DefaultColorMap);
    lut->SetTableRange(1.0, 1.0);

    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    auto *lineMin = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    auto *lineMax = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    QVERIFY(lineMin && lineMax);
    const double lo = lineMin->text().toDouble();
    const double hi = lineMax->text().toDouble();
    QVERIFY(lo < 1.0 && hi > 1.0);

    QSignalSpy applied(&editor, &LUTCustomizerWidget::lutUpdated);
    typeEnd(lineMin, QStringLiteral("0.5"), true);
    QVERIFY(!hintText(&editor).contains(QStringLiteral("must be below")));
    QVERIFY(applied.count() >= 1);
    QVERIFY(lut->GetTableRange()[0] < lut->GetTableRange()[1]);

    // The reset buttons: the span the editor opened on.
    auto *resetMin = editor.findChild<QToolButton *>(QStringLiteral("btnResetMin"));
    auto *resetMax = editor.findChild<QToolButton *>(QStringLiteral("btnResetMax"));
    QVERIFY(resetMin && resetMax);
    resetMin->click();
    resetMax->click();
    QVERIFY(lineMin->text().toDouble() < lineMax->text().toDouble());
}

void TestLutPanel::aCrossedRangeIsRefusedWithANote()
{
    // A layer's range is only what is set: a Min above the Max is not applied, and the user is
    // told, rather than the edit silently doing nothing.
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    QVERIFY(min);
    QVERIFY(min->styleSheet().isEmpty());
    typeEnd(min, QStringLiteral("80"), true);
    QCOMPARE(updated.count(), 0);
    QCOMPARE(lut->GetTableRange()[0], 0.0);
    QCOMPARE(lut->GetTableRange()[1], 63.0);
    QVERIFY(!min->styleSheet().isEmpty());
    QVERIFY(hintText(&editor).contains(QStringLiteral("Min must be below Max")));
    // A range that holds is applied and the note goes back to the usual hint.
    typeEnd(min, QStringLiteral("10"), true);
    QCOMPARE(updated.count(), 1);
    QCOMPARE(lut->GetTableRange()[0], 10.0);
    QVERIFY(min->styleSheet().isEmpty());
    QVERIFY(!hintText(&editor).contains(QStringLiteral("must be below")));
}

void TestLutPanel::aCrossedRangeMovesTheAutoEndOfAHostThatHasOne()
{
    // The simulation fields have an end that follows the plane: the typed end stands, the
    // host moves the other. The editor hands the host what was typed, the table untouched.
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.setHostMovesCrossedEnd(true);
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    int seen = 0;
    double requested[2] = { 0.0, 0.0 };
    double tableAtEmit[2] = { -1.0, -1.0 };
    bool crossedAtEmit = false;
    QObject::connect(&editor, &LUTCustomizerWidget::lutUpdated, &editor, [&]() {
        ++seen;
        crossedAtEmit = editor.rangeCrossed();
        requested[0] = editor.requestedMin();
        requested[1] = editor.requestedMax();
        tableAtEmit[0] = lut->GetTableRange()[0];
        tableAtEmit[1] = lut->GetTableRange()[1];
        // The host moves the Max past the typed Min.
        lut->SetTableRange(80.0, 90.0);
    });
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    auto *max = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    typeEnd(min, QStringLiteral("80"), true);
    QCOMPARE(seen, 1);
    QVERIFY(crossedAtEmit);
    QCOMPARE(requested[0], 80.0);
    QCOMPARE(requested[1], 63.0);
    QCOMPARE(tableAtEmit[0], 0.0);
    QVERIFY(!editor.rangeCrossed());
    QVERIFY(!editor.rangeEdited());
    // The fields now show the range the host settled on.
    QCOMPARE(min->text().toDouble(), 80.0);
    QCOMPARE(max->text().toDouble(), 90.0);
    QVERIFY(min->styleSheet().isEmpty());
}

void TestLutPanel::twoTypedEndsThatCrossAreRefusedWhateverTheHost()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.setHostMovesCrossedEnd(true);
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    auto *max = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    typeEnd(min, QStringLiteral("50"), false);
    typeEnd(max, QStringLiteral("20"), true);
    QCOMPARE(updated.count(), 0);
    QVERIFY(!min->styleSheet().isEmpty());
    QVERIFY(!max->styleSheet().isEmpty());
    QVERIFY(hintText(&editor).contains(QStringLiteral("cross")));
    QCOMPARE(lut->GetTableRange()[0], 0.0);
}

void TestLutPanel::showLutRangeKeepsAnEndBeingTyped()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    auto *max = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    // The host's table moved (another plane arrived) while Min is typed and not applied.
    typeEnd(min, QStringLiteral("5"), false);
    lut->SetTableRange(2.0, 40.0);
    editor.showLutRange(/*onlyUntouched=*/true);
    QCOMPARE(min->text().toDouble(), 5.0);
    QCOMPARE(max->text().toDouble(), 40.0);
    editor.showLutRange();
    QCOMPARE(min->text().toDouble(), 2.0);
}

void TestLutPanel::aCrossedRangeKeepsThePendingColourMap()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.setHostMovesCrossedEnd(true);
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    auto *combo = editor.findChild<QComboBox *>(QStringLiteral("comboLut"));
    QVERIFY(combo && combo->count() > 2);
    const QString other = combo->itemText(1) == QString::fromStdString(lut->GetObjectName())
            ? combo->itemText(2) : combo->itemText(1);
    combo->setCurrentText(other);
    QString mapAtEmit;
    QObject::connect(&editor, &LUTCustomizerWidget::lutUpdated, &editor,
                     [&]() { mapAtEmit = QString::fromStdString(lut->GetObjectName()); });
    typeEnd(editor.findChild<QLineEdit *>(QStringLiteral("lineMin")), QStringLiteral("80"), true);
    QCOMPARE(mapAtEmit, other);
}

void TestLutPanel::aHostCanRefuseACrossedRange()
{
    // The other end was fixed by the user earlier: the host says so, nothing is applied, and the
    // typed value stays for them to correct.
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.setHostMovesCrossedEnd(true);
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QObject::connect(&editor, &LUTCustomizerWidget::lutUpdated, &editor,
                     [&]() { editor.refuseCrossedRange(QStringLiteral("Max is set to 63: reset it.")); });
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    typeEnd(min, QStringLiteral("80"), true);
    QVERIFY(!min->styleSheet().isEmpty());
    QVERIFY(hintText(&editor).contains(QStringLiteral("Max is set to 63")));
    QVERIFY(editor.rangeEdited());
    QCOMPARE(min->text(), QStringLiteral("80"));
}

void TestLutPanel::aCrossedLogRangeNeedsAPositiveMax()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.setHostMovesCrossedEnd(true);
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Log, 2.0);
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);
    auto *max = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    typeEnd(max, QStringLiteral("-1"), true);
    QCOMPARE(updated.count(), 0);
    QVERIFY(hintText(&editor).contains(QStringLiteral("Max above zero")));
}

void TestLutPanel::aLayerHostSaysWhyALogMaxIsRefused()
{
    // An image layer (no auto ends): a Log Max of 0 or below names the log scale, not Min.
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Log, 2.0);
    typeEnd(editor.findChild<QLineEdit *>(QStringLiteral("lineMax")), QStringLiteral("-5"), true);
    QVERIFY(hintText(&editor).contains(QStringLiteral("log scale needs a Max above zero")));
    QVERIFY(!hintText(&editor).contains(QStringLiteral("Min must be below Max")));
}

void TestLutPanel::resettingAnEndClearsTheRefusalInAnApplyEditor()
{
    // The floating editor applies on Apply, not on Reset: the refusal of the typed range must
    // not outlive the Reset that puts the end back.
    LUTCustomizerWidget editor;   // not in panel mode: no live apply
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    auto *max = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    typeEnd(min, QStringLiteral("80"), false);
    QMetaObject::invokeMethod(&editor, "updateLut", Qt::DirectConnection);
    QVERIFY(!max->styleSheet().isEmpty());
    editor.findChild<QToolButton *>(QStringLiteral("btnResetMin"))->click();
    QVERIFY(max->styleSheet().isEmpty());
    QVERIFY(min->styleSheet().isEmpty());
    QVERIFY(!hintText(&editor).contains(QStringLiteral("must be below")));
}

void TestLutPanel::theEndsShownStayDistinctAfterAHostMovedOne()
{
    // Six digits would write 100 and 100.0001 alike, and the next apply would read a crossed
    // range back out of the fields.
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.setHostMovesCrossedEnd(true);
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QObject::connect(&editor, &LUTCustomizerWidget::lutUpdated, &editor,
                     [&]() { lut->SetTableRange(100.0, 100.0001); });
    typeEnd(editor.findChild<QLineEdit *>(QStringLiteral("lineMin")), QStringLiteral("100"), true);
    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    auto *max = editor.findChild<QLineEdit *>(QStringLiteral("lineMax"));
    QVERIFY(min->text().toDouble() < max->text().toDouble());
    // Bound again (the editor closed and reopened): the same.
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QVERIFY(min->text().toDouble() < max->text().toDouble());
}

void TestLutPanel::panelEditorEditsLive()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    QVERIFY(editor.liveApply());
    // Nothing to apply, but a way back to the window.
    auto *apply = buttonLabelled(&editor, QStringLiteral("Apply"));
    QVERIFY(apply);
    QVERIFY(apply->isHidden());
    QVERIFY(buttonLabelled(&editor, QStringLiteral("Open in window")));

    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);

    auto *scale = editor.findChild<SegmentedToggle *>(QStringLiteral("comboScale"));
    QVERIFY(scale);
    scale->setCurrentIndex(static_cast<int>(LutScale::Mode::Sqrt));
    QCOMPARE(updated.count(), 1);
    QCOMPARE(editor.scaleMode(), LutScale::Mode::Sqrt);
}

void TestLutPanel::bindingTheEditorIsNotAnEdit()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);

    auto image = rampImage();
    auto lut = ramp0to63();
    // Rebinding to another layer (a different stretch) fills the controls; it
    // must not write the layer back, or selecting a layer would change it.
    editor.init(image, lut, LutScale::Mode::Square, 3.0);
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QCOMPARE(updated.count(), 0);
    QCOMPARE(editor.scaleMode(), LutScale::Mode::Linear);
}

void TestLutPanel::aTypedRangeAppliesWhenTheFieldIsLeft()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);

    auto *min = editor.findChild<QLineEdit *>(QStringLiteral("lineMin"));
    QVERIFY(min);
    // Half a number is not a range: typing alone applies nothing.
    min->setText(QStringLiteral("5"));
    emit min->textEdited(QStringLiteral("5"));
    QCOMPARE(updated.count(), 0);
    emit min->editingFinished();
    QCOMPARE(updated.count(), 1);
    QCOMPARE(lut->GetTableRange()[0], 5.0);
    QCOMPARE(lut->GetTableRange()[1], 63.0);
}

void TestLutPanel::draggingALineAppliesOnRelease()
{
    LUTCustomizerWidget editor;
    editor.setPanelMode();
    editor.resize(700, 300);
    editor.show();
    auto image = rampImage();
    auto lut = ramp0to63();
    editor.init(image, lut, LutScale::Mode::Linear, 2.0);
    QSignalSpy updated(&editor, &LUTCustomizerWidget::lutUpdated);

    auto *plot = editor.findChild<QCustomPlot *>(QStringLiteral("plot"));
    QVERIFY(plot);
    plot->replot();
    QVERIFY(plot->itemCount() >= 2);
    // Real mouse events, as a user drags: press a few pixels beside the Min line
    // (at 0), move to 10, let go. The press must take the line, not pan (#823).
    const double rangeBefore = plot->xAxis->range().lower;
    const auto send = [plot](QEvent::Type type, double x, Qt::MouseButton button,
                             Qt::MouseButtons buttons) {
        const QPointF at(plot->xAxis->coordToPixel(x), plot->axisRect()->center().y());
        QMouseEvent e(type, at, plot->mapToGlobal(at), button, buttons, Qt::NoModifier);
        QApplication::sendEvent(plot, &e);
    };
    const double fourPixels = plot->xAxis->pixelToCoord(plot->xAxis->coordToPixel(0.0) + 4);
    send(QEvent::MouseButtonPress, fourPixels, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, 10.0, Qt::NoButton, Qt::LeftButton);
    // Moving alone changes nothing on the layer.
    QCOMPARE(updated.count(), 0);
    QCOMPARE(lut->GetTableRange()[0], 0.0);
    send(QEvent::MouseButtonRelease, 10.0, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(updated.count(), 1);
    QVERIFY(qAbs(lut->GetTableRange()[0] - 10.0) < 0.5);
    QCOMPARE(lut->GetTableRange()[1], 63.0);
    QCOMPARE(plot->xAxis->range().lower, rangeBefore);   // the plot did not pan
    // A release that ends no drag applies nothing.
    send(QEvent::MouseButtonRelease, 10.0, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(updated.count(), 1);

    // A click on a line without a drag leaves nothing highlighted.
    send(QEvent::MouseButtonPress, 10.0, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, 10.0, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(updated.count(), 1);
    QVERIFY(plot->selectedItems().isEmpty());

    // Away from both lines a drag pans the plot and moves no line.
    send(QEvent::MouseButtonPress, 30.0, Qt::LeftButton, Qt::LeftButton);
    send(QEvent::MouseMove, 40.0, Qt::NoButton, Qt::LeftButton);
    send(QEvent::MouseButtonRelease, 40.0, Qt::LeftButton, Qt::NoButton);
    QCOMPARE(updated.count(), 1);
    QVERIFY(plot->xAxis->range().lower != rangeBefore);
}

void TestLutPanel::thePanelToggleShowsAndRemembers()
{
    QMainWindow window;
    auto *dock = new LutPanelDock(&window);
    window.addDockWidget(Qt::BottomDockWidgetArea, dock);
    window.show();
    QVERIFY(!dock->panelShown());
    QVERIFY(!dock->toggleAction()->isChecked());
    QSignalSpy shown(dock, &LutPanelDock::shownChanged);

    dock->toggleAction()->setChecked(true);
    QVERIFY(dock->panelShown());
    QCOMPARE(shown.count(), 1);
    QCOMPARE(shown.last().first().toBool(), true);
    // Showing it is choosing it for the Edit buttons (not for the next window).
    QVERIFY(LutPanelDock::preferred());
}

void TestLutPanel::closingThePanelKeepsThePanelChoice()
{
    QMainWindow window;
    auto *dock = new LutPanelDock(&window);
    window.addDockWidget(Qt::BottomDockWidgetArea, dock);
    window.show();
    dock->setPanelShown(true);
    QVERIFY(dock->toggleAction()->isChecked());

    // The panel's own Close button, as the title-bar X does.
    auto *close = buttonLabelled(dock->editor(), QStringLiteral("Close"));
    QVERIFY(close);
    close->click();
    QVERIFY(!dock->panelShown());
    QVERIFY(!dock->toggleAction()->isChecked());
    // The next Edit click still opens the panel.
    QVERIFY(LutPanelDock::preferred());
}

void TestLutPanel::poppingOutGoesBackToTheWindow()
{
    QMainWindow window;
    auto *dock = new LutPanelDock(&window);
    window.addDockWidget(Qt::BottomDockWidgetArea, dock);
    window.show();
    dock->setPanelShown(true);
    QSignalSpy popped(dock, &LutPanelDock::popOutRequested);

    auto *popOut = buttonLabelled(dock->editor(), QStringLiteral("Open in window"));
    QVERIFY(popOut);
    popOut->click();
    QCOMPARE(popped.count(), 1);
    QVERIFY(!dock->panelShown());
    QVERIFY(!dock->toggleAction()->isChecked());
    QVERIFY(!LutPanelDock::preferred());
}

// #1137: the colour editor window still open is hidden while the viewer's base class deletes
// its children, which moves the focus.
void TestLutPanel::aViewerGoingWithItsEditorOpenIsNotCalledBackByTheApplication()
{
    // The control: does this platform call back a window that does not cut the connections?
    // Where it does not, there is nothing to test here; the source test below still pins the cut.
    const Teardown control = destroyWithEditorFocused(false);
    if (control == Teardown::NoFocus)
        QSKIP("The colour editor could not take the focus on this platform.");
    if (control == Teardown::NotCalledBack)
        QSKIP("Destroying the window does not call back the application here, even uncut.");

    const Teardown severed = destroyWithEditorFocused(true);
    if (severed == Teardown::NoFocus)
        QSKIP("The colour editor could not take the focus on this platform.");
    QVERIFY(severed != Teardown::CalledBack);
}

void TestLutPanel::theImageWindowCutsTheApplicationSignalsFirstOfAll()
{
    const QString body = functionBody(QStringLiteral("src/gui/vtkWindowImage.cpp"),
                                      QStringLiteral("vtkWindowImage::~vtkWindowImage()"));
    QVERIFY(!body.isEmpty());
    QStringList statements;
    for (const QString &line : body.mid(body.indexOf(QLatin1Char('{')) + 1).split(QLatin1Char('\n')))
        if (const QString code = line.trimmed();
            !code.isEmpty() && !code.startsWith(QStringLiteral("//")))
            statements << code;
    QVERIFY(!statements.isEmpty());
    QCOMPARE(statements.first(),
             QStringLiteral("QObject::disconnect(qApp, nullptr, this, nullptr);"));
}

// #1138: the viewer's pick rewrites the layer's table (ImageLayer::setColorMap builds it so);
// the window then binds the open editor again, as updateLUTCustomizer does.
void TestLutPanel::anEditorBoundAgainAfterAMapPickKeepsTheNewMapOnApply()
{
    const auto image = rampImage();
    const auto lut = ramp0to63();
    LUTCustomizerDialog dialog;
    dialog.init(image, lut, LutScale::Mode::Linear, 2.0);
    auto *map = dialog.findChild<QComboBox *>(QStringLiteral("comboLut"));
    QVERIFY(map);
    auto *apply = buttonLabelled(&dialog, QStringLiteral("Apply"));
    QVERIFY(apply);
    const QString first = map->currentText();
    QVERIFY(first != QStringLiteral("Viridis"));

    // Left on the old map, the editor's Apply puts it back: why the window binds it again.
    LutScale::build(lut, "Viridis", LutScale::Mode::Linear, 0.0, 63.0, 2.0);
    apply->click();
    QCOMPARE(QString::fromStdString(lut->GetObjectName()), first);

    LutScale::build(lut, "Viridis", LutScale::Mode::Linear, 0.0, 63.0, 2.0);
    dialog.init(image, lut, LutScale::Mode::Linear, 2.0);
    QCOMPARE(map->currentText(), QStringLiteral("Viridis"));
    apply->click();
    QCOMPARE(QString::fromStdString(lut->GetObjectName()), QStringLiteral("Viridis"));
}

void TestLutPanel::theImageWindowBindsItsEditorsAgainAfterAChangeFromOutside()
{
    const QString window = QStringLiteral("src/gui/vtkWindowImage.cpp");
    const auto body = [&window](const char *signature) {
        return functionBody(window, QString::fromLatin1(signature));
    };
    const QString follow = body("void vtkWindowImage::followColorMapChange(");
    QVERIFY(follow.contains(QStringLiteral("updateLUTCustomizer()")));
    // The combo, "More maps…" and the copilot's set_colormap.
    const QString pick = body("void vtkWindowImage::applyColorMap(");
    QVERIFY(pick.indexOf(QStringLiteral("followColorMapChange("))
            > pick.indexOf(QStringLiteral("setCurrentColorMap(")));
    QVERIFY(body("void vtkWindowImage::undoCopilotActions()")
                    .contains(QStringLiteral("followColorMapChange(")));
    QVERIFY(functionBody(QStringLiteral("src/gui/vtkWindowImage_Blend.cpp"),
                         QStringLiteral("void vtkWindowImage::applyRgbComposite("))
                    .contains(QStringLiteral("followColorMapChange(")));
    QVERIFY(functionBody(QStringLiteral("src/gui/vtkWindowImage_ResultPlots.cpp"),
                         QStringLiteral("void vtkWindowImage::showHistogramPanel()"))
                    .contains(QStringLiteral("updateLUTCustomizer()")));
}

QTEST_MAIN(TestLutPanel)
#include "test_lut_panel.moc"
