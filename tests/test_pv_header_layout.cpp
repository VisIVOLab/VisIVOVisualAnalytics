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
#include <QScrollArea>
#include <QScrollBar>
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
        const int bottom = label->mapTo(&w, QPoint(0, label->height())).y();
        // Text of the groups opened in a short pane scrolls: below the pane is allowed.
        const bool scrolled = header->isAncestorOf(label) && header->parentWidget()
                && header->parentWidget()->parentWidget()
                && header->height() > header->parentWidget()->parentWidget()->height();
        if (label->height() + 1 < need || (bottom > w.height() && !scrolled))
            out << QStringLiteral("\"%1\": %2 px high for text of %3 px (bottom %4 of %5)")
                           .arg(label->text().left(30)).arg(label->height()).arg(need)
                           .arg(bottom).arg(w.height());
    }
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
    // The footer's controls: none reaches past the window, no button is cut short.
    if (const QFrame *footer = w.findChild<QFrame *>(QStringLiteral("pvDiagramFooter"))) {
        for (const QWidget *c : footer->findChildren<QWidget *>()) {
            if (!c->isVisibleTo(&w) || !(qobject_cast<const QPushButton *>(c)
                                         || qobject_cast<const QComboBox *>(c)
                                         || qobject_cast<const QAbstractSpinBox *>(c)
                                         || qobject_cast<const QCheckBox *>(c)))
                continue;
            const int right = c->mapTo(&w, QPoint(c->width(), 0)).x();
            const int bottom = c->mapTo(&w, QPoint(0, c->height())).y();
            // The strip behind "More" scrolls in a short pane: below the pane is allowed
            // there (that every control can be scrolled to is a test of its own).
            const QWidget *more = footer->findChild<QWidget *>(QStringLiteral("pvDiagramFooterMore"));
            const bool scrolls = more && more->isAncestorOf(c);
            if ((bottom > w.height() && !scrolls) || c->height() < c->minimumSizeHint().height())
                out << QStringLiteral("footer control %1: %2 px high, needs %3 (bottom %4 of %5)")
                               .arg(QString::fromLatin1(c->metaObject()->className()))
                               .arg(c->height()).arg(c->minimumSizeHint().height())
                               .arg(bottom).arg(w.height());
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

    // "More" (alone, and with "Details" open too) in a short pane: the strip it opens
    // stays inside the pane and scrolls, every control can be brought into view, and
    // the diagram keeps a quarter of the pane.
    void openedFooterStaysReachable_data()
    {
        QTest::addColumn<int>("width");
        QTest::addColumn<int>("height");
        QTest::addColumn<bool>("wideFont");
        QTest::addColumn<bool>("withDetails");
        for (const bool details : { false, true })
            for (const bool wide : { false, true })
                for (const QSize s : { QSize(340, 300), QSize(400, 350) })
                    QTest::newRow(qPrintable(QStringLiteral("%1x%2%3%4").arg(s.width()).arg(s.height())
                                                     .arg(wide ? QStringLiteral(" wide") : QString())
                                                     .arg(details ? QStringLiteral(" +details") : QString())))
                            << s.width() << s.height() << wide << details;
    }
    void openedFooterStaysReachable()
    {
        QFETCH(int, width);
        QFETCH(int, height);
        QFETCH(bool, wideFont);
        QFETCH(bool, withDetails);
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
        const QWidget *footer = w->findChild<QWidget *>(QStringLiteral("pvDiagramFooter"));
        auto *scroll = w->findChild<QScrollArea *>(QStringLiteral("pvDiagramFooterScroll"));
        const QWidget *plot = w->findChild<QWidget *>(QStringLiteral("pvDiagramPlot"));
        QVERIFY(footer && scroll && plot);
        QVERIFY(!scroll->isVisibleTo(w));

        const auto click = [&](const QString &prefix, QWidget *within) {
            for (auto *b : within->findChildren<QToolButton *>())
                if (b->isVisibleTo(w) && b->text().startsWith(prefix)) {
                    b->click();
                    QTest::qWait(30);
                    return true;
                }
            return false;
        };
        if (withDetails)
            QVERIFY(click(QStringLiteral("Details"), w));
        QVERIFY(click(QStringLiteral("More"), w));
        QVERIFY(scroll->isVisibleTo(w));

        // Inside the pane, below nothing else, and not past the bottom edge.
        QVERIFY2(footer->mapTo(w, QPoint(0, footer->height())).y() <= height,
                 qPrintable(QStringLiteral("footer reaches %1 of %2 px (footer %3 high, its strip %4, "
                                           "summary %5, groups %6, plot %7)")
                                    .arg(footer->mapTo(w, QPoint(0, footer->height())).y()).arg(height)
                                    .arg(footer->height()).arg(scroll->height())
                                    .arg(w->findChild<QWidget *>(QStringLiteral("pvDiagramSummary"))->height())
                                    .arg(w->findChild<QWidget *>(QStringLiteral("pvDiagramHeaderScroll"))->height())
                                    .arg(plot->height())));
        const QString clipped = clippedLabels(*w).join(QStringLiteral("\n"));
        QVERIFY2(clipped.isEmpty(), qPrintable(clipped));
        QVERIFY2(plot->height() >= height / 4,
                 qPrintable(QStringLiteral("plot %1 px of a %2 px pane").arg(plot->height()).arg(height)));
        // Every control of the strip can be scrolled into the visible part of it.
        int checked = 0;
        for (QWidget *c : scroll->widget()->findChildren<QWidget *>()) {
            if (!(qobject_cast<QPushButton *>(c) || qobject_cast<QComboBox *>(c)
                  || qobject_cast<QLineEdit *>(c)))
                continue;
            // (ensureWidgetVisible only brings the centre into view.)
            const QPoint at = c->mapTo(scroll->widget(), QPoint(0, 0));
            scroll->ensureVisible(at.x() + c->width(), at.y() + c->height(), 0, 0);
            scroll->ensureVisible(at.x(), at.y(), 0, 0);
            const QPoint top = c->mapTo(scroll->viewport(), QPoint(0, 0));
            QVERIFY2(top.y() >= 0 && top.y() + c->height() <= scroll->viewport()->height()
                             && top.x() >= 0 && top.x() + c->width() <= scroll->viewport()->width(),
                     qPrintable(QStringLiteral("%1 at (%2, %3) %4x%5 in a %6x%7 view, content %8 high, "
                                               "scroll %9 of %10")
                                        .arg(QString::fromLatin1(c->metaObject()->className()))
                                        .arg(top.x()).arg(top.y()).arg(c->width()).arg(c->height())
                                        .arg(scroll->viewport()->width()).arg(scroll->viewport()->height())
                                        .arg(scroll->widget()->height())
                                        .arg(scroll->verticalScrollBar()->value())
                                        .arg(scroll->verticalScrollBar()->maximum())));
            ++checked;
        }
        QVERIFY(checked >= 8);   // Save FITS/PNG, mode, from/to, three more buttons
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
        const QWidget *plot = w->findChild<QWidget *>(QStringLiteral("pvDiagramPlot"));
        QVERIFY(plot);
        QVERIFY2(plot->height() * 2 >= height,
                 qPrintable(QStringLiteral("plot %1 px of a %2 px pane").arg(plot->height()).arg(height)));
        const QWidget *footer = w->findChild<QWidget *>(QStringLiteral("pvDiagramFooter"));
        QVERIFY(footer);
        QVERIFY(footer->mapTo(w, QPoint(0, footer->height())).y() <= height);

        // A roomy pane shows the groups whole; a small one the summary, and the button
        // that opens the groups gives them their text's height in a scroll area that
        // leaves the footer and a quarter of the pane to the diagram.
        const QWidget *summary = w->findChild<QWidget *>(QStringLiteral("pvDiagramSummary"));
        const QWidget *scroll = w->findChild<QWidget *>(QStringLiteral("pvDiagramHeaderScroll"));
        QVERIFY(summary && scroll);
        QCOMPARE(summary->isVisibleTo(w), height < 600);
        QCOMPARE(scroll->isVisibleTo(w), height >= 600);
        if (height < 600) {
            auto *toggle = summary->findChild<QAbstractButton *>();
            QVERIFY(toggle);
            toggle->click();
            QTest::qWait(30);
            QVERIFY(scroll->isVisibleTo(w));
            const QString opened = clippedLabels(*w).join(QStringLiteral("\n"));
            QVERIFY2(opened.isEmpty(), qPrintable(opened));
            QVERIFY(scroll->mapTo(w, QPoint(0, scroll->height())).y() <= footer->y());
            QVERIFY2(plot->height() >= height / 4,
                     qPrintable(QStringLiteral("plot %1 px of a %2 px pane with the details open")
                                        .arg(plot->height()).arg(height)));
        }
    }
};

QTEST_MAIN(TestPvHeaderLayout)
#include "test_pv_header_layout.moc"
