// test_narrow_layout.cpp
// Nothing is cut or overlapped in a narrow window: the cursor readout gives up whole fields
// (#1067), a pane header folds its items (#1069), and the tool prompt stays inside the plot,
// clear of the axis labels (#1070).

#include "PaneGrid.h"
#include "ReadoutLabel.h"
#include "ViewHintLabel.h"
#include "theme/SegmentedToggle.h"

#include <QAbstractButton>
#include <QHBoxLayout>
#include <QMenu>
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

    void hintStaysInsideThePlot()
    {
        QWidget view;
        view.resize(500, 400);
        view.show();
        ViewHintLabel hint;
        int left = 136;
        const auto margins = [&left]() { return QMargins(left, 0, 90, 0); };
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
    }
};

QTEST_MAIN(TestNarrowLayout)
#include "test_narrow_layout.moc"
