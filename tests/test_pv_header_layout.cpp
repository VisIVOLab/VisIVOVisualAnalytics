// test_pv_header_layout.cpp
// The PV diagram's path panel (Start, End, Vertices, ...) shows a point as the
// cube's own summary, "(x, y)  RA (J2000)=...  Dec (J2000)=...", which is longer
// than the third of the window a group gets: it was cut at the right ("Dec (J").
// At every width a PV window or pane can have, each label in the panel is whole:
// one that can wrap does, one that cannot fits.
//
// A process of its own: it needs QtWidgets, QCustomPlot and VTK, which
// VisIVOTests does not link.

#include "PvDiagramWidget.h"
#include "theme/VisivoTheme.h"

#include <QApplication>
#include <QFrame>
#include <QLabel>
#include <QLayout>
#include <QtTest/QtTest>

namespace {

PvDiagramWidget::PvPathInfo longPathInfo()
{
    PvDiagramWidget::PvPathInfo info;
    info.startPoint = QStringLiteral("(123.4, 456.7)  RA (J2000)=12h34m56.789s  "
                                     "Dec (J2000)=-12°34'56.78\"");
    info.endPoint = QStringLiteral("(321.0, 98.5)  RA (J2000)=12h35m06.123s  "
                                   "Dec (J2000)=-12°36'01.50\"");
    info.vertexCount = 3;
    info.vertexOffsetsText = QStringLiteral("1 at 0.0 arcsec, 2 at 412.5 arcsec, 3 at 913.2 arcsec");
    info.lengthPixels = 913.25;
    info.spectralAxisLabel = QStringLiteral("VOPT (m/s) [BARYCENT]");
    info.spatialUnit = QStringLiteral("arcsec");
    info.pixelScaleArcsecPerPixel = 4.0;
    info.stepArcsec = 4.0;
    return info;
}

/// What of the path panel is cut at the widget's current width.
QStringList clippedLabels(PvDiagramWidget &w)
{
    QStringList out;
    const QFrame *header = w.findChild<QFrame *>(QStringLiteral("pvDiagramHeader"));
    if (!header)
        return { QStringLiteral("no path panel") };
    for (const QLabel *label : header->findChildren<QLabel *>()) {
        if (label->text().isEmpty() || !label->isVisibleTo(&w))
            continue;
        const int right = label->mapTo(&w, QPoint(label->width(), 0)).x();
        if (right > w.width())
            out << QStringLiteral("\"%1\" reaches %2 px past the window")
                           .arg(label->text().left(30)).arg(right - w.width());
        if (label->wordWrap()) {
            if (label->height() + 1 < label->heightForWidth(label->width()))
                out << QStringLiteral("\"%1\": wrapped text taller than its box")
                               .arg(label->text().left(30));
        } else if (label->sizeHint().width() > label->width()) {
            out << QStringLiteral("\"%1\": hint %2 px, box %3 px")
                           .arg(label->text().left(30)).arg(label->sizeHint().width())
                           .arg(label->width());
        }
    }
    return out;
}

}   // namespace

class TestPvHeaderLayout : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(VisivoTheme::loadBundledFonts());
        VisivoTheme::applyTo(qApp);
    }

    void pathPanelIsWholeAtEveryWidth_data()
    {
        QTest::addColumn<int>("width");
        for (int width = 560; width <= 1400; width += 40)
            QTest::newRow(qPrintable(QString::number(width))) << width;
    }
    void pathPanelIsWholeAtEveryWidth()
    {
        QFETCH(int, width);
        PvDiagramWidget w;
        w.resize(width, 700);
        w.show();
        (void)QTest::qWaitForWindowExposed(&w);
        const int nx = 8, ny = 6;
        QVector<double> positions, spectral, values;
        for (int i = 0; i < nx; ++i)
            positions << i * 10.0;
        for (int j = 0; j < ny; ++j)
            spectral << 1.0e6 + j * 5.0e3;
        for (int k = 0; k < nx * ny; ++k)
            values << 0.001 * k;
        w.setPvData(positions, spectral, values, nx, ny, QStringLiteral("Offset (arcsec)"),
                    QStringLiteral("VOPT (m/s)"), QStringLiteral("PV"), longPathInfo());
        QTest::qWait(50);   // the layout settles over a few passes as the text changes
        // A window grows to its layout's minimum: what is measured is the width asked.
        QVERIFY2(w.width() == width, qPrintable(QStringLiteral("asked %1 px, the window is %2 px")
                                                        .arg(width).arg(w.width())));
        const QString clipped = clippedLabels(w).join(QStringLiteral("\n"));
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }
};

QTEST_MAIN(TestPvHeaderLayout)
#include "test_pv_header_layout.moc"
