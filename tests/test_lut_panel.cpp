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
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QMouseEvent>
#include <QMainWindow>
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
    void panelEditorEditsLive();
    void bindingTheEditorIsNotAnEdit();
    void aTypedRangeAppliesWhenTheFieldIsLeft();
    void draggingALineAppliesOnRelease();
    void thePanelToggleShowsAndRemembers();
    void closingThePanelKeepsThePanelChoice();
    void poppingOutGoesBackToTheWindow();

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

QTEST_MAIN(TestLutPanel)
#include "test_lut_panel.moc"
