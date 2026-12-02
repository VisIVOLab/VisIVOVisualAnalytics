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

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QPushButton>
#include <QFrame>
#include <QLabel>
#include <QGroupBox>
#include <QLayout>
#include <QStyle>
#include <QStyleOptionGroupBox>
#include <QScopeGuard>
#include <QtTest/QtTest>

#include <algorithm>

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
                out << QStringLiteral("\"%1\": wrapped text needs %2 px, its box is %3 px high "
                                      "and %4 wide")
                               .arg(label->text().left(30)).arg(label->heightForWidth(label->width()))
                               .arg(label->height()).arg(label->width());
        } else if (label->sizeHint().width() > label->width()) {
            out << QStringLiteral("\"%1\": hint %2 px, box %3 px")
                           .arg(label->text().left(30)).arg(label->sizeHint().width())
                           .arg(label->width());
        }
    }
    // A group's title is written along its top edge: it must lie inside the box.
    for (const QGroupBox *box : header->findChildren<QGroupBox *>()) {
        QStyleOptionGroupBox option;
        option.initFrom(box);
        option.text = box->title();
        option.lineWidth = 1;
        option.subControls = QStyle::SC_GroupBoxFrame | QStyle::SC_GroupBoxLabel;
        option.textAlignment = Qt::AlignLeft;
        const QRect title = box->style()->subControlRect(QStyle::CC_GroupBox, &option,
                                                         QStyle::SC_GroupBoxLabel, box);
        const int needs = QFontMetrics(box->font()).horizontalAdvance(box->title());
        if (title.right() > box->width() || title.width() < needs)
            out << QStringLiteral("group \"%1\": title %2 px wide in a %3 px box (needs %4)")
                           .arg(box->title()).arg(title.width()).arg(box->width()).arg(needs);
    }
    // The footer's controls: none reaches past the window, no button is cut short.
    if (const QFrame *footer = w.findChild<QFrame *>(QStringLiteral("pvDiagramFooter"))) {
        for (const QWidget *c : footer->findChildren<QWidget *>()) {
            if (!c->isVisibleTo(&w) || !(qobject_cast<const QPushButton *>(c)
                                         || qobject_cast<const QComboBox *>(c)
                                         || qobject_cast<const QAbstractSpinBox *>(c)
                                         || qobject_cast<const QCheckBox *>(c)))
                continue;
            const int right = c->mapTo(&w, QPoint(c->width(), 0)).x();
            if (right > w.width() || c->width() < c->minimumSizeHint().width())
                out << QStringLiteral("footer control %1: right edge %2 of %3 px, %4 px wide, "
                                      "needs %5")
                               .arg(QString::fromLatin1(c->metaObject()->className())).arg(right)
                               .arg(w.width()).arg(c->width()).arg(c->minimumSizeHint().width());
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
        QTest::addColumn<bool>("wideFont");
        // From the pane of a four-pane cube view on a laptop up to a wide window, and
        // again in a font about 20% wider than the theme's, as Linux renders it.
        for (const bool wide : { false, true })
            for (int width = 290; width <= 1400; width += 20)
                QTest::newRow(qPrintable(QStringLiteral("%1%2").arg(width).arg(wide ? QStringLiteral(" wide") : QString())))
                        << width << wide;
    }
    void pathPanelIsWholeAtEveryWidth()
    {
        QFETCH(int, width);
        QFETCH(bool, wideFont);
        const QString saved = qApp->styleSheet();
        if (wideFont)
            qApp->setStyleSheet(saved + QStringLiteral(
                    "* { font-family: 'Courier New', Courier, monospace; }"));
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
        // A pane this narrow needs more height for its wrapped text than 700 px: give
        // it what the layout asks for at this width (a short pane squeezes the plot).
        for (int pass = 0; pass < 10; ++pass) {
            const int wanted = std::max(700, w.layout()->heightForWidth(width));
            if (wanted == w.height() && pass > 0)
                break;
            w.resize(width, wanted);
            QTest::qWait(50);
        }
        // A window grows to its layout's minimum: what is measured is the width asked.
        const auto restore = qScopeGuard([&saved]() { qApp->setStyleSheet(saved); });
        QVERIFY2(w.width() == width, qPrintable(QStringLiteral("asked %1 px, the window is %2 px")
                                                        .arg(width).arg(w.width())));
        const QString clipped = clippedLabels(w).join(QStringLiteral("\n"));
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
    }
};

QTEST_MAIN(TestPvHeaderLayout)
#include "test_pv_header_layout.moc"
