// The colour picker of every viewer (ColourSheet.h) opens on the colour it was given
// (#1114). The dialog is built and read, never shown.

#include "ColourSheet.h"

#include <QtTest/QtTest>

#include <memory>

class TestColourSheet : public QObject
{
    Q_OBJECT

private slots:
    void opensOnTheCurrentColour()
    {
        const QColor current(255, 128, 255);
        const std::unique_ptr<QColorDialog> dlg(
                visivo::makeColourPicker(nullptr, current, QStringLiteral("Surface colour")));
        QCOMPARE(dlg->currentColor(), current);
    }

    void keepsTheOpacity()
    {
        const QColor current(10, 200, 30, 100);
        const std::unique_ptr<QColorDialog> dlg(visivo::makeColourPicker(
                nullptr, current, QStringLiteral("Region colour"), true));
        QCOMPARE(dlg->currentColor(), current);
    }
};

QTEST_MAIN(TestColourSheet)
#include "test_colour_sheet.moc"
