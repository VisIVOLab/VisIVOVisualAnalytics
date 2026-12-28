// test_narrow_layout.cpp
// Nothing is cut or overlapped in a narrow window: the cursor readout gives up whole fields
// (#1067), a pane header folds its items (#1069), and the tool prompt stays inside the plot,
// clear of the axis labels (#1070). The status bar and the pane toolbar are set up the way
// the image and cube windows set theirs up, and keep the readout's value and position.

#include "PaneGrid.h"
#include "PaneToolbar.h"
#include "ReadoutLabel.h"
#include "StatusMessageRoom.h"
#include "ViewHintLabel.h"
#include "theme/SegmentedToggle.h"
#include "theme/VisivoTheme.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMenu>
#include <QStatusBar>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtTest>

using namespace Qt::StringLiterals;

namespace {

struct Header
{
    QWidget window;
    PaneGrid::HeaderParts parts;
    SegmentedToggle *toggle{ nullptr };
    QWidget *slot{ nullptr };

    Header()
    {
        auto *layout = new QVBoxLayout(&window);
        layout->setContentsMargins(0, 0, 0, 0);
        parts = PaneGrid::makeHeader(&window);
        layout->addWidget(parts.header);
        parts.titleBtn->setText(u"3D View  \u25BE"_s);
        parts.qualifier->setText(u"volume"_s);
        toggle = new SegmentedToggle;
        for (const QString &s : { u"Auto"_s, u"Local"_s, u"Remote"_s })
            toggle->addItem(s);
        toggle->setCurrentIndex(2);
        slot = PaneGrid::foldable(toggle);
        parts.controls->addWidget(slot);
    }

    void resize(int width)
    {
        window.resize(width, 40);
        QCoreApplication::processEvents();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        QCoreApplication::processEvents();
    }

    /// Every button on screen has the room its words need and stands inside the header.
    void checkNothingCut() const
    {
        QList<QRect> taken;
        for (QToolButton *b : parts.header->findChildren<QToolButton *>()) {
            if (!b->isVisible() || b == parts.titleBtn)
                continue;
            QVERIFY2(b->width() >= b->sizeHint().width(), qPrintable(b->text()));
        }
        for (QAbstractButton *b : toggle->buttons())
            if (b->isVisible())
                QVERIFY2(b->width() >= b->sizeHint().width(), qPrintable(b->text()));
        for (QWidget *w : parts.header->findChildren<QWidget *>()) {
            if (!w->isVisible() || !qobject_cast<QAbstractButton *>(w))
                continue;
            const QRect r(w->mapTo(parts.header, QPoint(0, 0)), w->size());
            QVERIFY2(r.right() < parts.header->width(), qPrintable(w->metaObject()->className()));
            for (const QRect &other : std::as_const(taken))
                QVERIFY(!r.intersects(other));
            taken << r;
        }
    }

    QToolButton *dropDown() const
    {
        for (QToolButton *b : slot->findChildren<QToolButton *>())
            if (b->menu() && b->parentWidget() == slot)
                return b;
        return nullptr;
    }
};

/// The image window's status bar: the readout, its labels and the status rail.
struct ImageBar
{
    QMainWindow window;
    ReadoutLabel *readout{ nullptr };
    ReadoutLabel *data{ nullptr };
    QToolButton *logs{ nullptr };
    QList<QLabel *> slots_;

    ImageBar()
    {
        QStatusBar *bar = window.statusBar();
        const auto label = [this, bar](const QString &text) {
            auto *l = new QLabel(text, &window);
            l->setStyleSheet(u"QLabel { padding-left: 8px; }"_s);
            bar->addPermanentWidget(l);
            return l;
        };
        readout = new ReadoutLabel(&window);
        readout->setStyleSheet(u"QLabel { padding-left: 8px; }"_s);
        bar->addPermanentWidget(readout, 1);
        auto *room = visivo::StatusMessageRoom::attach(bar);
        room->yieldToMessages(readout);
        readout->reserveFor(u"Value=-1.2345678e-05 mJy/beam  RA=12h30m49.42s  Dec=+12d23m28.0s"_s);
        room->keepRoom(readout);
        data = new ReadoutLabel(&window);
        data->setStyleSheet(u"QLabel { padding-left: 8px; }"_s);
        bar->addPermanentWidget(data);
        QLabel *sanity = label(u"Sanity: Warning (2)"_s);
        QLabel *catalogue = label(u"Source: none"_s);
        room->shrinks(data, visivo::StatusMessageRoom::DataDetail);
        room->givesWay(data, visivo::StatusMessageRoom::DataState);
        room->givesWay(sanity, visivo::StatusMessageRoom::Sanity);
        room->givesWay(catalogue, visivo::StatusMessageRoom::Selection);
        data->setFields({ { u"Local backend | full resolution"_s, 0 },
                          { u"Loaded: x=0..2047 y=0..2047"_s, 2 },
                          { u"Dataset: x=0..2047 y=0..2047"_s, 3 },
                          { u"WCS: Galactic"_s, 1 },
                          { u"Axis3: n/a"_s, 4 } },
                        u" | "_s);
        int rank = visivo::StatusMessageRoom::Health;
        for (const auto &[text, at] : { std::pair{ u"backend ok · 12 ms"_s, rank },
                                        std::pair{ u"0 running · 0 queued"_s,
                                                   int(visivo::StatusMessageRoom::Queue) },
                                        std::pair{ u"cache 1/8"_s,
                                                   int(visivo::StatusMessageRoom::Cache) },
                                        std::pair{ u"session 1a2b3c4d…"_s,
                                                   int(visivo::StatusMessageRoom::SessionId) } }) {
            QLabel *sep = label(u"│"_s);
            QLabel *slot = label(text);
            room->givesWay(sep, at);
            room->givesWay(slot, at);
            slots_ << slot;
        }
        label(u"│"_s);
        logs = new QToolButton(bar);
        logs->setText(u"Logs ⌥J"_s);
        bar->addPermanentWidget(logs);
    }

    void probe()
    {
        readout->setFields({ { u"X=1024  Y=1024"_s, 2 },
                             { u"Value=-1.2345678e-05 Jy/beam"_s, 0 },
                             { u"RA=12h30m49.42s  Dec=+12d23m28.0s"_s, 1 } });
    }

    void resize(int width)
    {
        window.resize(width, 200);
        for (int i = 0; i < 3; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        }
    }

    /// Nothing on screen reaches past the bar's right end or lies on another widget.
    void checkNothingCut() const
    {
        const QStatusBar *bar = window.statusBar();
        QVERIFY2(logs->geometry().right() < bar->width(),
                 qPrintable(u"logs end at %1 of %2"_s.arg(logs->geometry().right())
                                    .arg(bar->width())));
        QVERIFY(logs->width() >= logs->sizeHint().width());
        for (const QLabel *slot : slots_)
            if (slot->width() > 1)
                QVERIFY2(slot->width() >= slot->sizeHint().width(), qPrintable(slot->text()));
    }
};

/// The cube window's pane toolbar: the link chips and the cursor readout.
struct CubeStrip
{
    QWidget window;
    PaneToolbar *toolbar{ nullptr };
    ReadoutLabel *readout{ nullptr };

    CubeStrip()
    {
        auto *layout = new QVBoxLayout(&window);
        layout->setContentsMargins(0, 0, 0, 0);
        toolbar = new PaneToolbar(&window);
        layout->addWidget(toolbar);
        for (const QString &name : { u"camera"_s, u"channel"_s, u"colour map"_s, u"render"_s,
                                     u"blend"_s })
            toolbar->addChip({ name, name, true, [](bool) { } });
        readout = new ReadoutLabel;
        readout->setStyleSheet(u"QLabel { padding-left: 8px; font-size: 10px; }"_s);
        readout->reserveFor(u"α 12h30m49.42s  δ +12d23m28.0s  ·  -1.37e-02 mJy/beam"_s);
        toolbar->setReadoutWidget(readout);
    }

    void probe()
    {
        readout->setFields({ { u"α 12h30m49.42s  δ +12d23m28.0s"_s, 1 },
                             { u"-1.37e-02 Jy/beam"_s, 0 },
                             { u"ch 128"_s, 3 } },
                           u"  ·  "_s);
    }

    void resize(int width)
    {
        window.resize(width, 60);
        for (int i = 0; i < 3; ++i) {
            QCoreApplication::processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::LayoutRequest);
        }
    }
};

}   // namespace

class TestNarrowLayout : public QObject
{
    Q_OBJECT
private slots:
    void headerFoldsInsteadOfCutting()
    {
        Header h;
        h.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&h.window));
        h.resize(700);
        QVERIFY(h.toggle->isVisible());
        QCOMPARE(h.parts.qualifier->width(), h.parts.qualifier->sizeHint().width());
        h.checkNothingCut();

        // Narrower, step by step, down to the narrowest the header allows.
        for (int width = 420; width >= 100; width -= 10) {
            h.resize(width);
            h.checkNothingCut();
        }
        QCOMPARE(h.parts.qualifier->width(), 0);
        QVERIFY(!h.toggle->isVisible());
        QVERIFY(h.dropDown() && h.dropDown()->isVisible());
        QVERIFY(h.dropDown()->text().startsWith(u"Remote"_s));
        QVERIFY(h.parts.header->toolTip().contains(u"volume"_s));

        h.resize(700);
        QVERIFY(h.toggle->isVisible());
        QCOMPARE(h.parts.qualifier->width(), h.parts.qualifier->sizeHint().width());
        QVERIFY(!h.dropDown()->isVisible());
        h.checkNothingCut();
    }

    void headerLeavesATakenOutControlAlone()
    {
        Header h;
        h.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&h.window));
        h.parts.controls->removeWidget(h.slot);   // as the cube does before re-hosting it
        h.slot->hide();
        for (int width : { 700, 200, 700 }) {
            h.resize(width);
            QVERIFY(!h.slot->isVisible());
        }
    }

    void headerDropDownFollowsASilentSync()
    {
        Header h;
        h.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&h.window));
        h.resize(150);
        QVERIFY(h.dropDown()->isVisible());
        {
            const QSignalBlocker block(h.toggle);   // as the cube syncs it from its menu
            h.toggle->setCurrentIndex(1);
        }
        QVERIFY(h.dropDown()->text().startsWith(u"Local"_s));
    }

    void aFoldedQualifierStillFollowsItsText()
    {
        Header h;
        h.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&h.window));
        h.resize(150);
        QCOMPARE(h.parts.qualifier->width(), 0);
        h.parts.qualifier->setText(u"pinned at 12, 40"_s);
        QTRY_COMPARE(h.parts.header->toolTip(), u"pinned at 12, 40"_s);
        h.parts.qualifier->setText(QString());
        QTRY_VERIFY(h.parts.header->toolTip().isEmpty());
        h.resize(700);
        h.parts.qualifier->setText(u"volume"_s);
        QTRY_COMPARE(h.parts.qualifier->width(), h.parts.qualifier->sizeHint().width());
    }

    void aControlNotYetInAHeaderStaysHidden()
    {
        auto *toggle = new SegmentedToggle;
        toggle->addItem(u"Auto"_s);
        const std::unique_ptr<QWidget> slot(PaneGrid::foldable(toggle));
        QVERIFY(!slot->isVisible());
    }

    void readoutDropsWholeFields()
    {
        ReadoutLabel label;
        const QString coords = u"l 104.89  b +68.53"_s;
        const QString value = u"-1.37e-02 Jy/beam"_s;
        const QString channel = u"ch 128"_s;
        label.setFields({ { coords, 1 }, { value, 0 }, { channel, 2 } }, u"  \u00B7  "_s);
        label.show();
        const QString full = coords + u"  \u00B7  "_s + value + u"  \u00B7  "_s + channel;
        const auto width = [&label](const QString &s) {
            return label.fontMetrics().horizontalAdvance(s);
        };
        const auto at = [&label](int w) {
            label.resize(w, 20);
            QCoreApplication::processEvents();
            return label.text();
        };
        QCOMPARE(at(width(full) + 20), full);
        QCOMPARE(at(width(full) - 1), coords + u"  \u00B7  "_s + value);
        QCOMPARE(at(width(value) + 2), value);
        QCOMPARE(at(width(value) - 1), u"\u2026"_s);
        QCOMPARE(label.toolTip(), full);
        QCOMPARE(label.fullText(), full);
        QCOMPARE(at(width(full) + 20), full);
        QVERIFY(label.sizeHint().width() >= width(full));
        QCOMPARE(label.minimumSizeHint().width(), 0);
        label.clearFields();
        QVERIFY(label.text().isEmpty());
    }

    void statusBarKeepsTheReadout()
    {
        ImageBar bar;
        bar.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar.window));
        for (int width : { 1280, 1512, 1280 }) {
            bar.resize(width);
            bar.probe();
            bar.resize(width);
            QCOMPARE(bar.window.width(), width);
            const QString shown = bar.readout->text();
            QVERIFY2(shown.contains(u"Value=-1.2345678e-05 Jy/beam"_s),
                     qPrintable(u"%1: %2"_s.arg(width).arg(shown)));
            QVERIFY2(shown.contains(u"RA="_s), qPrintable(u"%1: %2"_s.arg(width).arg(shown)));
            bar.checkNothingCut();
        }
        // Narrower than any bar holds whole: the value and its unit still, nothing cut.
        bar.resize(800);
        QVERIFY2(bar.readout->text().contains(u"Value=-1.2345678e-05 Jy/beam"_s),
                 qPrintable(bar.readout->text()));
        bar.checkNothingCut();
        // Room again: everything comes back.
        bar.resize(2600);
        QCOMPARE(bar.data->text(), bar.data->fullText());
        for (const QLabel *slot : bar.slots_)
            QVERIFY2(slot->width() >= slot->sizeHint().width(), qPrintable(slot->text()));
    }

    void statusBarFitsAfterAMessage()
    {
        ImageBar bar;
        bar.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&bar.window));
        bar.resize(1280);
        bar.probe();
        bar.window.statusBar()->showMessage(u"Panels off: the layers you had on are back."_s);
        bar.resize(1280);
        QVERIFY(bar.readout->isHidden());
        bar.window.statusBar()->clearMessage();
        bar.resize(1280);
        QVERIFY(bar.readout->isVisible());
        QVERIFY2(bar.readout->text().contains(u"RA="_s), qPrintable(bar.readout->text()));
        bar.checkNothingCut();
    }

    void toolbarKeepsTheReadout()
    {
        CubeStrip strip;
        strip.window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&strip.window));
        // The central column of a 1512 px window with both docks open, and narrower.
        for (int width : { 1100, 900, 640 }) {
            strip.resize(width);
            strip.probe();
            strip.resize(width);
            const QString shown = strip.readout->text();
            QVERIFY2(shown.contains(u"12h30m49.42s"_s) && shown.contains(u"Jy/beam"_s),
                     qPrintable(u"%1: %2"_s.arg(width).arg(shown)));
        }
        // Too narrow for the position: the value stays, and the readout is not folded away.
        strip.resize(330);
        QVERIFY(strip.readout->isVisible());
        QVERIFY2(strip.readout->text().contains(u"Jy/beam"_s), qPrintable(strip.readout->text()));
    }

    void hintStaysInsideThePlot()
    {
        QWidget view;
        view.resize(500, 400);
        view.show();
        ViewHintLabel hint;
        int left = 136;
        const auto margins = [&left]() { return QMargins(left, 120, 90, 0); };
        const QString text = u"Drag on the image to draw a rectangle region \u00B7 Esc cancels"_s;
        for (int width : { 900, 500, 380 }) {
            view.resize(width, 400);
            hint.showOn(&view, text, margins);
            QVERIFY2(hint.x() >= left && hint.geometry().right() < width - 90,
                     qPrintable(QString::number(width)));
            QVERIFY(hint.height() >= hint.heightForWidth(hint.width()));
        }
        left = 170;   // the labels grew: placed again
        hint.place();
        QVERIFY(hint.x() >= 170);
        hint.showOn(&view, text);   // no plot to keep clear of
        QVERIFY(hint.width() <= view.width());

        // A cube pane of four: 25 px above the picture, one line, clear of it and of the bar
        // (#1093). Narrower still, the words are cut rather than wrapped.
        const auto pane = []() { return QMargins(70, 25, 100, 0); };
        const QString pv = u"PV path: click points, double-click to finish \u00B7 Esc cancels"_s;
        const QString brief = u"PV path: click points \u00B7 Esc cancels"_s;
        for (int width : { 900, 460, 300 }) {
            view.resize(width, 300);
            hint.showOn(&view, pv, pane, brief);
            QVERIFY2(hint.geometry().bottom() < 25, qPrintable(QString::number(width)));
            QVERIFY(hint.x() >= 70 && hint.geometry().right() < width - 100);
            QVERIFY(hint.height() < 2 * hint.fontMetrics().lineSpacing());
            QVERIFY(hint.width() >= hint.fontMetrics().horizontalAdvance(hint.text()));
        }
        QVERIFY(hint.text().endsWith(u"\u2026"_s));
        view.resize(900, 300);
        hint.place();   // room again: the full words come back
        QCOMPARE(hint.text(), pv);
    }

    // Under the app's style sheet, which sets a font size for every widget: the words written
    // are never wider than the label that holds them, at any size of the view.
    void hintIsNeverCutUnderTheTheme()
    {
        const QString sheet = qApp->styleSheet();
        const QFont font = qApp->font();
        VisivoTheme::applyDarkTo(qApp);
        {
            QWidget view;
            view.resize(395, 110);
            view.show();
            ViewHintLabel hint;
            const QString text = u"drag on the image  \u00B7  Esc cancels"_s;
            const QString brief = u"drag  \u00B7  Esc cancels"_s;
            int left = 70;
            int top = 8;
            const auto margins = [&left, &top]() { return QMargins(left, top, 90, 0); };
            hint.showOn(&view, text, margins, brief);
            // No margin above the picture, one line of it, two.
            for (const int above : { 8, 25, 40 }) {
                top = above;
                for (left = 70; left <= 290; left += 4) {
                    hint.place();
                    if (hint.text().isEmpty()) {
                        QCOMPARE(hint.size(), QSize(0, 0));
                        continue;
                    }
                    const int need = hint.fontMetrics().horizontalAdvance(hint.text());
                    QVERIFY2(hint.wordWrap() || hint.width() >= need,
                             qPrintable(u"%1/%2: %3"_s.arg(above).arg(left).arg(hint.text())));
                    QVERIFY(hint.geometry().right() < 395 - 90);
                }
            }
            // A view with no room for a word writes nothing; with room again, the words.
            left = 70;
            view.resize(115, 110);
            hint.place();
            QVERIFY(hint.text().isEmpty());
            view.resize(900, 300);
            hint.place();
            QCOMPARE(hint.text(), text);
        }
        qApp->setStyleSheet(sheet);
        qApp->setFont(font);
    }
};

QTEST_MAIN(TestNarrowLayout)
#include "test_narrow_layout.moc"
