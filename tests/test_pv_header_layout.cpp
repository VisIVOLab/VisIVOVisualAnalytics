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
#include "qcustomplot.h"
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
#include <QImage>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QToolButton>
#include <QLineEdit>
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

void feed(PvDiagramWidget &w)
{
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
}

/// "" when the diagram's own area (inside its axes) can be read: at least 80 x 80 px.
QString axisRectProblem(PvDiagramWidget &w)
{
    auto *plot = w.findChild<QCustomPlot *>(QStringLiteral("pvDiagramPlot"));
    if (!plot)
        return QStringLiteral("no plot");
    const QRect r = plot->axisRect()->rect();
    if (r.width() < 80 || r.height() < 80)
        return QStringLiteral("axis rect %1 x %2 px in a plot of %3 x %4 px")
                .arg(r.width()).arg(r.height()).arg(plot->width()).arg(plot->height());
    return {};
}

/// A diagram whose offsets are four digits long ("1000", "2000", ...), the labels that
/// ran together in a small pane.
void feedLongOffsets(PvDiagramWidget &w)
{
    const int nx = 46, ny = 6;
    QVector<double> positions, spectral, values;
    for (int i = 0; i < nx; ++i)
        positions << i * 100.0;
    for (int j = 0; j < ny; ++j)
        spectral << 1.0e6 + j * 5.0e3;
    for (int k = 0; k < nx * ny; ++k)
        values << 0.001 * k;
    w.setPvData(positions, spectral, values, nx, ny, QStringLiteral("Offset (arcsec)"),
                QStringLiteral("VOPT (m/s)"), QStringLiteral("PV"), longPathInfo());
}

/// "" when the x axis' tick labels, as the plot lays them out now, keep a gap of at
/// least @p gap px between one and the next; else what runs together.
QString tickLabelProblem(PvDiagramWidget &w, int gap)
{
    auto *plot = w.findChild<QCustomPlot *>(QStringLiteral("pvDiagramPlot"));
    if (!plot)
        return QStringLiteral("no plot");
    QCPAxis *axis = plot->xAxis;
    const QVector<double> ticks = axis->tickVector();
    const QVector<QString> labels = axis->tickVectorLabels();
    if (ticks.size() < 2 || ticks.size() != labels.size())
        return QStringLiteral("%1 ticks, %2 labels").arg(ticks.size()).arg(labels.size());
    const QFontMetrics fm(axis->tickLabelFont());
    double previousRight = -1.0e9;
    for (int i = 0; i < ticks.size(); ++i) {
        const double centre = axis->coordToPixel(ticks.at(i));
        const double half = fm.horizontalAdvance(labels.at(i)) / 2.0;
        if (centre - half < previousRight + gap)
            return QStringLiteral("label \"%1\" starts %2 px after the one before it (needs %3), "
                                  "axis %4 px wide, %5 ticks")
                    .arg(labels.at(i)).arg(centre - half - previousRight, 0, 'f', 1)
                    .arg(gap).arg(axis->axisRect()->width()).arg(ticks.size());
        previousRight = centre + half;
    }
    return {};
}

/// What @p c is measured against: the pane, or the popup it stands in (a short pane
/// keeps the path details and the second strip of the footer in popups).
const QWidget *frameOf(const QWidget *c, const QWidget *pane)
{
    for (const QWidget *p = c; p && p != pane; p = p->parentWidget())
        if (p->isWindow())
            return p;
    return pane;
}

/// What of the path panel is cut at the widget's current width.
QStringList clippedLabels(PvDiagramWidget &w)
{
    QStringList out;
    const QFrame *header = w.findChild<QFrame *>(QStringLiteral("pvDiagramHeader"));
    if (!header)
        return { QStringLiteral("no path panel") };
    // A short pane must not squeeze a line below its text: every visible label of the
    // header and of its one-line summary keeps the height of its text.
    QList<QLabel *> labels = header->findChildren<QLabel *>();
    if (const QFrame *summary = w.findChild<QFrame *>(QStringLiteral("pvDiagramSummary")))
        labels += summary->findChildren<QLabel *>();
    for (const QLabel *label : std::as_const(labels)) {
        if (label->text().isEmpty() || !label->isVisibleTo(&w))
            continue;
        const int need = label->wordWrap() ? label->heightForWidth(label->width())
                                           : label->sizeHint().height();
        const QWidget *ref = frameOf(label, &w);
        const int bottom = label->mapTo(ref, QPoint(0, label->height())).y();
        // Text of the groups on a screen too short for them scrolls: below is allowed.
        const bool scrolled = header->isAncestorOf(label) && header->parentWidget()
                && header->parentWidget()->parentWidget()
                && header->height() > header->parentWidget()->parentWidget()->height();
        if (label->height() + 1 < need || (bottom > ref->height() && !scrolled))
            out << QStringLiteral("\"%1\": %2 px high for text of %3 px (bottom %4 of %5)")
                           .arg(label->text().left(30)).arg(label->height()).arg(need)
                           .arg(bottom).arg(ref->height());
    }
    for (const QLabel *label : header->findChildren<QLabel *>()) {
        if (label->text().isEmpty() || !label->isVisibleTo(&w))
            continue;
        const QWidget *ref = frameOf(label, &w);
        const int right = label->mapTo(ref, QPoint(label->width(), 0)).x();
        if (right > ref->width())
            out << QStringLiteral("\"%1\" reaches %2 px past the window")
                           .arg(label->text().left(30)).arg(right - ref->width());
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
        if (!box->isVisibleTo(&w))
            continue;   // a short pane shows the one-line summary instead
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
    // The footer's controls (in the footer, or in the popup of a short pane): none
    // reaches past the pane or its popup, no button is cut short.
    for (const QWidget *c : w.findChildren<QWidget *>()) {
        if (!c->isVisibleTo(&w) || !(qobject_cast<const QPushButton *>(c)
                                     || qobject_cast<const QComboBox *>(c)
                                     || qobject_cast<const QAbstractSpinBox *>(c)
                                     || qobject_cast<const QCheckBox *>(c)))
            continue;
        const QWidget *ref = frameOf(c, &w);
        const int right = c->mapTo(ref, QPoint(c->width(), 0)).x();
        const int bottom = c->mapTo(ref, QPoint(0, c->height())).y();
        if (bottom > ref->height() || c->height() < c->minimumSizeHint().height())
            out << QStringLiteral("footer control %1: %2 px high, needs %3 (bottom %4 of %5)")
                           .arg(QString::fromLatin1(c->metaObject()->className()))
                           .arg(c->height()).arg(c->minimumSizeHint().height())
                           .arg(bottom).arg(ref->height());
        if (right > ref->width() || c->width() < c->minimumSizeHint().width())
            out << QStringLiteral("footer control %1: right edge %2 of %3 px, %4 px wide, "
                                  "needs %5")
                           .arg(QString::fromLatin1(c->metaObject()->className())).arg(right)
                           .arg(ref->width()).arg(c->width()).arg(c->minimumSizeHint().width());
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
        feed(w);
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

    // "Details" and "More" in a short pane open popups: neither takes room from the
    // diagram (its axes keep their size), each stands on the screen with every control
    // whole, and a file made meanwhile has readable axes.
    void popupsKeepThePlotAndStayWhole_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("wideFont");
        for (const bool wide : { false, true })
            for (const QSize s : { QSize(340, 300), QSize(400, 350) })
                QTest::newRow(qPrintable(QStringLiteral("%1x%2%3").arg(s.width()).arg(s.height())
                                                 .arg(wide ? QStringLiteral(" wide") : QString())))
                        << s.width() << s.height() << wide;
    }
    void popupsKeepThePlotAndStayWhole()
    {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, wideFont);
        const QString saved = qApp->styleSheet();
        const auto restore = qScopeGuard([&saved]() { qApp->setStyleSheet(saved); });
        if (wideFont)
            qApp->setStyleSheet(saved + QStringLiteral(
                    "* { font-family: 'Courier New', Courier, monospace; }"));
        QWidget host;
        host.setFixedSize(width, height);
        auto *w = new PvDiagramWidget(&host);
        w->setWindowFlags(Qt::Widget);
        w->setGeometry(0, 0, width, height);
        host.show();
        (void)QTest::qWaitForWindowExposed(&host);
        feed(*w);
        for (int pass = 0; pass < 3; ++pass) {
            QTest::qWait(30);
            w->setGeometry(0, 0, width, height);
        }
        QTest::qWait(30);
        auto *plot = w->findChild<QCustomPlot *>(QStringLiteral("pvDiagramPlot"));
        QVERIFY(plot);
        QVERIFY2(axisRectProblem(*w).isEmpty(), qPrintable(axisRectProblem(*w)));
        const QRect axesBefore = plot->axisRect()->rect();

        const auto popupOf = [&](const char *name) {
            for (auto *f : w->findChildren<QFrame *>(QStringLiteral("pvDiagramPopup")))
                if (f->findChild<QWidget *>(QString::fromLatin1(name)))
                    return f;
            return static_cast<QFrame *>(nullptr);
        };
        const auto open = [&](const QString &text) {
            for (auto *b : w->findChildren<QToolButton *>())
                if (b->isVisibleTo(w) && b->text().startsWith(text)) {
                    b->click();
                    QTest::qWait(50);
                    return true;
                }
            return false;
        };
        // Each state: popup visible, on the screen, text and controls whole, plot as before.
        const auto checkOpen = [&](QFrame *popup) {
            QVERIFY(popup);
            QVERIFY(popup->isVisible());
            const QRect avail = popup->screen()->availableGeometry();
            QVERIFY2(avail.contains(popup->geometry()),
                     qPrintable(QStringLiteral("popup %1x%2 at (%3, %4) off a screen of %5x%6")
                                        .arg(popup->width()).arg(popup->height())
                                        .arg(popup->x()).arg(popup->y())
                                        .arg(avail.width()).arg(avail.height())));
            const QString problems = clippedLabels(*w).join(QStringLiteral("\n"));
            QVERIFY2(problems.isEmpty(), qPrintable(problems));
            QVERIFY2(axisRectProblem(*w).isEmpty(), qPrintable(axisRectProblem(*w)));
            QCOMPARE(plot->axisRect()->rect(), axesBefore);
        };

        QVERIFY(open(QStringLiteral("Details")));
        QFrame *details = popupOf("pvDiagramHeader");
        checkOpen(details);
        QVERIFY(details->findChild<QWidget *>(QStringLiteral("pvDiagramHeaderScroll")));

        QVERIFY(open(QStringLiteral("More")));
        QFrame *more = popupOf("pvDiagramFooterMore");
        checkOpen(more);
        int controls = 0;
        for (const QWidget *c : more->findChildren<QWidget *>())
            if (qobject_cast<const QPushButton *>(c) || qobject_cast<const QComboBox *>(c)
                || qobject_cast<const QLineEdit *>(c))
                ++controls;
        QVERIFY(controls >= 8);   // Save FITS/PNG, mode, from/to, three more buttons

        // A file made now, in this pane, is laid out at a size whose axes can be read.
        const QSize size = w->exportSize();
        QVERIFY(size.width() >= 720 && size.height() >= 480);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString file = dir.filePath(QStringLiteral("pv.png"));
        // The window's own layout is back at once: the axes, and the mouse's reading of
        // a point, are what they were before the file was made.
        const QPoint probe(plot->axisRect()->rect().center());
        const double xBefore = plot->xAxis->pixelToCoord(probe.x());
        const double yBefore = plot->yAxis->pixelToCoord(probe.y());
        const QRect rectBefore = plot->axisRect()->rect();
        QVERIFY(w->exportImage(file));
        QCOMPARE(plot->axisRect()->rect(), rectBefore);
        QCOMPARE(plot->xAxis->pixelToCoord(probe.x()), xBefore);
        QCOMPARE(plot->yAxis->pixelToCoord(probe.y()), yBefore);
        const QImage image(file);
        QVERIFY(image.width() >= size.width() * 2 && image.height() >= size.height() * 2);
        // The layout at that size is what toPainter draws the file with.
        const QRect old = plot->viewport();
        plot->setViewport(QRect(QPoint(0, 0), size));
        plot->plotLayout()->update(QCPLayoutElement::upLayout);
        const QRect inFile = plot->axisRect()->rect();
        plot->setViewport(old);
        plot->plotLayout()->update(QCPLayoutElement::upLayout);
        QVERIFY2(inFile.width() >= 80 && inFile.height() >= 80,
                 qPrintable(QStringLiteral("axis rect %1 x %2 in a file of %3 x %4")
                                    .arg(inFile.width()).arg(inFile.height())
                                    .arg(size.width()).arg(size.height())));
    }

    // The embedding the cube window really has: the pane hands the widget a size
    // that is a quarter of the window, whatever the layout would like. Header and
    // footer then give up their detail (a one-line summary, the secondary buttons
    // behind "More") instead of being squeezed, and the diagram keeps half the pane.
    void fixedPaneKeepsTextWholeAndPlotUsable_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("wideFont");
        for (const bool wide : { false, true })
            for (const QSize s : { QSize(400, 350), QSize(600, 520), QSize(340, 300),
                                   QSize(500, 400), QSize(960, 700) })
                QTest::newRow(qPrintable(QStringLiteral("%1x%2%3").arg(s.width()).arg(s.height())
                                                 .arg(wide ? QStringLiteral(" wide") : QString())))
                        << s.width() << s.height() << wide;
    }
    void fixedPaneKeepsTextWholeAndPlotUsable()
    {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, wideFont);
        const QString saved = qApp->styleSheet();
        const auto restore = qScopeGuard([&saved]() { qApp->setStyleSheet(saved); });
        if (wideFont)
            qApp->setStyleSheet(saved + QStringLiteral(
                    "* { font-family: 'Courier New', Courier, monospace; }"));
        QWidget host;
        host.setFixedSize(width, height);
        auto *w = new PvDiagramWidget(&host);
        w->setWindowFlags(Qt::Widget);
        w->setGeometry(0, 0, width, height);
        host.show();
        (void)QTest::qWaitForWindowExposed(&host);
        feed(*w);
        for (int pass = 0; pass < 4; ++pass) {
            QTest::qWait(30);
            w->setGeometry(0, 0, width, height);
        }
        QTest::qWait(30);
        QCOMPARE(w->size(), QSize(width, height));
        const QString clipped = clippedLabels(*w).join(QStringLiteral("\n"));
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
        QVERIFY2(axisRectProblem(*w).isEmpty(), qPrintable(axisRectProblem(*w)));
        const QWidget *plot = w->findChild<QWidget *>(QStringLiteral("pvDiagramPlot"));
        QVERIFY(plot);
        QVERIFY2(plot->height() * 2 >= height,
                 qPrintable(QStringLiteral("plot %1 px of a %2 px pane").arg(plot->height()).arg(height)));
        const QWidget *footer = w->findChild<QWidget *>(QStringLiteral("pvDiagramFooter"));
        QVERIFY(footer);
        QVERIFY(footer->mapTo(w, QPoint(0, footer->height())).y() <= height);

        // A roomy pane shows the groups whole; a small one the summary (their popup is
        // the test above).
        const QWidget *summary = w->findChild<QWidget *>(QStringLiteral("pvDiagramSummary"));
        const QWidget *scroll = w->findChild<QWidget *>(QStringLiteral("pvDiagramHeaderScroll"));
        QVERIFY(summary && scroll);
        QCOMPARE(summary->isVisibleTo(w), height < 600);
        QCOMPARE(scroll->isVisibleTo(w), height >= 600);
    }

    // A pane that shrinks (the window gets a second pane, the Inspector opens) lays the
    // x axis' ticks out for its new width at once, not at the next replot: labels never
    // run together.
    void tickLabelsFollowThePlotWidthAtOnce_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("wideFont");
        for (const bool wide : { false, true })
            for (const QSize s : { QSize(400, 350), QSize(340, 300), QSize(450, 400) })
                QTest::newRow(qPrintable(QStringLiteral("%1x%2%3").arg(s.width()).arg(s.height())
                                                 .arg(wide ? QStringLiteral(" wide") : QString())))
                        << s.width() << s.height() << wide;
    }
    void tickLabelsFollowThePlotWidthAtOnce()
    {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, wideFont);
        const QString saved = qApp->styleSheet();
        const auto restore = qScopeGuard([&saved]() { qApp->setStyleSheet(saved); });
        if (wideFont)
            qApp->setStyleSheet(saved + QStringLiteral(
                    "* { font-family: 'Courier New', Courier, monospace; }"));
        QWidget host;
        host.setFixedSize(960, 700);
        auto *w = new PvDiagramWidget(&host);
        w->setWindowFlags(Qt::Widget);
        w->setGeometry(0, 0, 960, 700);
        host.show();
        (void)QTest::qWaitForWindowExposed(&host);
        feedLongOffsets(*w);
        QTest::qWait(60);
        QVERIFY2(tickLabelProblem(*w, 4).isEmpty(), qPrintable(tickLabelProblem(*w, 4)));
        // The pane shrinks; nothing replots by hand. The events are let through (the
        // layout and the compact header and footer settle), and the ticks are read as
        // the plot has them.
        host.setFixedSize(width, height);
        w->setGeometry(0, 0, width, height);
        QTest::qWait(60);
        const QString problem = tickLabelProblem(*w, 4);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
    }

    // A file made in a small pane is laid out at its own, larger size (its ticks follow
    // that width), and the window is back at its own ticks at once, with no event
    // loop in between: ten export-sized ticks on a 100 px axis ran together.
    void tickLabelsStayApartAroundAnExport_data()
    {
        QTest::addColumn<QString>("suffix");
        QTest::newRow("png") << QStringLiteral("png");
        QTest::newRow("pdf") << QStringLiteral("pdf");
    }
    void tickLabelsStayApartAroundAnExport()
    {
        QFETCH(QString, suffix);
        QWidget host;
        host.setFixedSize(340, 300);
        auto *w = new PvDiagramWidget(&host);
        w->setWindowFlags(Qt::Widget);
        w->setGeometry(0, 0, 340, 300);
        host.show();
        (void)QTest::qWaitForWindowExposed(&host);
        feedLongOffsets(*w);
        QTest::qWait(60);
        auto *plot = w->findChild<QCustomPlot *>(QStringLiteral("pvDiagramPlot"));
        QVERIFY(plot);
        QVERIFY2(tickLabelProblem(*w, 4).isEmpty(), qPrintable(tickLabelProblem(*w, 4)));
        const int screenTicks = plot->xAxis->tickVector().size();

        // What the file's own layout has: read at each layout made at the export's size.
        QStringList inFile;
        int fileTicks = 0;
        QObject::connect(plot, &QCustomPlot::afterLayout, plot, [&]() {
            if (plot->viewport().width() < 720)
                return;
            fileTicks = plot->xAxis->tickVector().size();
            const QString problem = tickLabelProblem(*w, 4);
            if (!problem.isEmpty())
                inFile << problem;
        });
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QVERIFY(w->exportImage(dir.filePath(QStringLiteral("pv.") + suffix)));
        // No event loop since the export: the window's ticks are its own.
        const QString problem = tickLabelProblem(*w, 4);
        QVERIFY2(problem.isEmpty(), qPrintable(problem));
        QCOMPARE(plot->xAxis->tickVector().size(), screenTicks);
        QVERIFY2(inFile.isEmpty(), qPrintable(inFile.join(QStringLiteral("\n"))));
        QVERIFY2(fileTicks > screenTicks,
                 qPrintable(QStringLiteral("%1 ticks in the file, %2 in the pane")
                                    .arg(fileTicks).arg(screenTicks)));
    }
};

QTEST_MAIN(TestPvHeaderLayout)
#include "test_pv_header_layout.moc"
