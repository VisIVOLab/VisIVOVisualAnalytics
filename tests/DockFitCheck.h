#pragma once

// DockFitCheck.h: the three measurements the dock tests share (issue #684), so
// the left dock of the cube window and the Inspector of the image window are held
// to the same rule. Each is a plain function that fails the running test with a
// message naming the offending widget.

#include "theme/DockRowLayout.h"
#include "theme/DockWidgets.h"
#include "theme/SegmentedToggle.h"

#include <QAbstractButton>
#include <QAbstractSpinBox>
#include <QCheckBox>
#include <QRadioButton>
#include <QComboBox>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QTest>

#include <algorithm>

namespace dockfit {

using namespace Qt::StringLiterals;

inline QString nameOf(const QWidget *w)
{
    QString text;
    if (auto *label = qobject_cast<const QLabel *>(w))
        text = label->text();
    else if (auto *button = qobject_cast<const QAbstractButton *>(w))
        text = button->text();
    else if (auto *combo = qobject_cast<const QComboBox *>(w))
        text = combo->currentText();
    return QString::fromLatin1(w->metaObject()->className()) + u" '"_s + text + u"' w="_s
            + QString::number(w->width());
}

/// No horizontal scrollbar is needed: the content's own minimum fits the viewport,
/// and no visible widget reaches past the content's right edge.
inline void checkFits(QScrollArea *scroll, QWidget *content)
{
    QVERIFY2(!scroll->horizontalScrollBar()->isVisible(), "a horizontal scrollbar is showing");
    QCOMPARE(scroll->horizontalScrollBar()->maximum(), 0);
    const int viewport = scroll->viewport()->width();
    QVERIFY2(content->layout(), "the content has no layout");
    const int wanted = content->layout()->minimumSize().width();
    if (qEnvironmentVariableIsSet("VISIVO_DOCKFIT_DEBUG") || wanted > viewport) {
        qWarning().noquote() << u"content needs %1 of %2 px"_s.arg(wanted).arg(viewport);
        // Name the widest rows, so a failure on another platform's fonts says
        // which row to narrow.
        const auto widgets = content->findChildren<QWidget *>();
        QList<QPair<int, QString>> rows;
        for (QWidget *w : widgets)
            if (w->layout() && w->isVisibleTo(content))
            {
                QStringList texts;
                for (QWidget *c : w->findChildren<QWidget *>(Qt::FindDirectChildrenOnly))
                    if (auto *l = qobject_cast<QLabel *>(c); l && !l->text().isEmpty())
                        texts << l->text().left(24);
                    else if (auto *b = qobject_cast<QAbstractButton *>(c); b && !b->text().isEmpty())
                        texts << b->text().left(24);
                rows.append({ w->layout()->minimumSize().width(),
                              nameOf(w) + u" ["_s + texts.join(u" | "_s) + u"]"_s });
            }
        std::sort(rows.begin(), rows.end(),
                  [](const auto &a, const auto &b) { return a.first > b.first; });
        for (int i = 0; i < std::min<qsizetype>(6, rows.size()); ++i)
            qWarning().noquote() << u"min %1 px: %2"_s.arg(rows[i].first).arg(rows[i].second);
    }
    QVERIFY2(wanted <= viewport,
             qPrintable(u"content needs %1 px, the viewport has %2"_s.arg(wanted).arg(viewport)));
    QVERIFY2(content->width() <= viewport, "the content is wider than the viewport");
    const auto widgets = content->findChildren<QWidget *>();
    for (QWidget *w : widgets) {
        if (!w->isVisibleTo(content) || w->width() <= 0)
            continue;
        const int right = w->mapTo(content, QPoint(w->width(), 0)).x();
        QVERIFY2(right <= content->width(),
                 qPrintable(nameOf(w) + u" ends at %1, past the %2 px column"_s.arg(right)
                                    .arg(content->width())));
    }
}

/// Nothing a person reads is elided or cut: key labels, buttons, combo texts and
/// field values are as wide as their text needs; wrapped labels are tall enough.
/// (A value that is elided on purpose, a path or a session id, is not in these
/// docks' fixed controls and is left out.)
inline void checkNothingElided(QWidget *content)
{
    const auto labels = content->findChildren<QLabel *>();
    for (QLabel *label : labels) {
        if (!label->isVisibleTo(content) || label->width() <= 1)
            continue;
        const QFontMetrics fm(label->font());
        if (label->property("visivoElideMode").toInt() == static_cast<int>(Qt::ElideRight)) {
            const QString full = label->property("visivoFullText").toString();
            QVERIFY2(fm.horizontalAdvance(full) <= label->width(),
                     qPrintable(u"key \"%1\" is elided in %2 px"_s.arg(full).arg(label->width())));
        } else if (label->wordWrap()) {
            QVERIFY2(label->heightForWidth(label->width()) <= label->height(),
                     qPrintable(u"wrapped label is cut: "_s + nameOf(label)));
        } else if (!label->property("visivoFullText").isValid()) {
            QVERIFY2(label->sizeHint().width() <= label->width(),
                     qPrintable(u"label is cut: "_s + nameOf(label)));
        }
    }
    const auto buttons = content->findChildren<QAbstractButton *>();
    for (QAbstractButton *b : buttons) {
        if (!b->isVisibleTo(content) || b->text().isEmpty())
            continue;
        // A check box has its indicator to add; for any other button what counts
        // is the text and a little padding (a style sheet pads a tool button by
        // more than its drawn text needs, so its sizeHint overstates).
        const bool checkable = qobject_cast<QCheckBox *>(b) || qobject_cast<QRadioButton *>(b);
        const int needed = checkable
                ? b->sizeHint().width()
                : std::min(b->sizeHint().width(),
                           QFontMetrics(b->font()).horizontalAdvance(b->text()) + 8);
        QVERIFY2(needed <= b->width(),
                 qPrintable(u"button text is cut (needs %1): "_s.arg(needed) + nameOf(b)));
    }
    const auto combos = content->findChildren<QComboBox *>();
    for (QComboBox *c : combos) {
        if (!c->isVisibleTo(content))
            continue;
        const int icon = c->itemIcon(c->currentIndex()).isNull() ? 0 : c->iconSize().width() + 4;
        const int needed = QFontMetrics(c->font()).horizontalAdvance(c->currentText()) + icon + 28;
        QVERIFY2(needed <= c->width(),
                 qPrintable(u"combo shows a cut text (needs %1): "_s.arg(needed) + nameOf(c)));
    }
    const auto edits = content->findChildren<QLineEdit *>();
    for (QLineEdit *e : edits) {
        if (!e->isVisibleTo(content) || e->text().isEmpty()
            || qobject_cast<QAbstractSpinBox *>(e->parentWidget()))
            continue;
        const int needed = QFontMetrics(e->font()).horizontalAdvance(e->text()) + 12;
        QVERIFY2(needed <= e->width(),
                 qPrintable(u"field shows a cut value (needs %1, has %2): %3"_s.arg(needed)
                                    .arg(e->width()).arg(e->text())));
    }
}

/// The widest minimum any label/value row's value (one that does not elide) asks
/// for, measured as the rows are laid out on this machine's fonts. A test sizes its
/// dock from this instead of assuming one platform's pixels.
inline int widestValueMin(QWidget *content)
{
    int widest = 0;
    const auto labels = content->findChildren<QLabel *>();
    for (QLabel *key : labels) {
        if (key->property("visivoElideMode").toInt() != static_cast<int>(Qt::ElideRight))
            continue;
        auto *h = qobject_cast<QHBoxLayout *>(key->parentWidget()->layout());
        if (!h || h->count() < 2)
            continue;
        QWidget *value = h->itemAt(1)->widget();
        const bool text = qobject_cast<QLabel *>(value) || qobject_cast<QAbstractButton *>(value)
                || (qobject_cast<QLineEdit *>(value) && qobject_cast<QLineEdit *>(value)->isReadOnly());
        if (value && !text)
            widest = std::max(widest, visivo::dock::valueMinWidth(value));
    }
    return widest;
}

/// The width of a dock page whose rows have exactly @p valueMin for their value
/// beside the label column, plus @p slack more.
inline int dockWidthForValue(int valueMin, int slack = 0)
{
    // the section's side margins (10 + 10), the label column and the gap
    return valueMin + visivo::dock::kLabelColumn + visivo::dock::kColumnGap + 20 + slack;
}

/// Every label/value row is one the shared builder made, and they all have the
/// same label column and the same value column. A row of a hand-made layout (a
/// label, then a field) is what put Color map, Threshold and Show as at three
/// different x.
inline void checkOneValueColumn(QWidget *content)
{
    int valueX = -1, keyW = -1, rows = 0;
    const auto labels = content->findChildren<QLabel *>();
    for (QLabel *key : labels) {
        if (!key->isVisibleTo(content)
            || key->property("visivoElideMode").toInt() != static_cast<int>(Qt::ElideRight))
            continue;
        auto *h = qobject_cast<QHBoxLayout *>(key->parentWidget()->layout());
        QVERIFY2(h && h->count() >= 2, "a key label outside a row layout");
        QWidget *value = h->itemAt(1)->widget();
        QVERIFY2(value, "a row with no value widget");
        ++rows;
        if (keyW < 0)
            keyW = key->width();
        QCOMPARE(key->width(), keyW);
        // A value shown as text, and a lone button, hug the right edge; every
        // other kind starts the value column.
        const bool text = qobject_cast<QLabel *>(value) || qobject_cast<QAbstractButton *>(value)
                || (qobject_cast<QLineEdit *>(value) && qobject_cast<QLineEdit *>(value)->isReadOnly());
        if (text)
            continue;
        // A value that does not fit beside its label goes under it, and only such a
        // value does: a row that stacked without need would leave the column, one
        // that should have and did not would be cut.
        QWidget *row = key->parentWidget();
        const bool stacked = row->property("dockStacked").toBool();
        const bool needed = visivo::dock::dropsUnderLabel(row->width(),
                                                          visivo::dock::valueMinWidth(value));
        QVERIFY2(stacked == needed,
                 qPrintable(u"row \"%1\": stacked=%2 but its value %3 beside the label"_s
                                    .arg(key->property("visivoFullText").toString())
                                    .arg(stacked).arg(needed ? u"does not fit"_s : u"fits"_s)));
        const int x = value->mapTo(content, QPoint(0, 0)).x();
        if (stacked) {
            QCOMPARE(x, key->mapTo(content, QPoint(0, 0)).x());   // under the label, full width
            continue;
        }
        if (valueX < 0)
            valueX = x;
        QVERIFY2(x == valueX,
                 qPrintable(u"value of \"%1\" starts at %2, the column at %3"_s
                                    .arg(key->property("visivoFullText").toString()).arg(x)
                                    .arg(valueX)));
    }
    QVERIFY2(rows > 0, "no label/value row was found");
    QCOMPARE(keyW, visivo::dock::kLabelColumn);

    // No row of the old kind: a plain label followed by a field in one HBox.
    const auto layouts = content->findChildren<QHBoxLayout *>();
    for (QHBoxLayout *l : layouts) {
        if (l->count() < 2)
            continue;
        auto *first = qobject_cast<QLabel *>(l->itemAt(0)->widget());
        if (!first || first->property("visivoElideMode").isValid())
            continue;
        for (int i = 1; i < l->count(); ++i) {
            QWidget *w = l->itemAt(i)->widget();
            const bool field = qobject_cast<QComboBox *>(w) || qobject_cast<QLineEdit *>(w)
                    || qobject_cast<QAbstractSpinBox *>(w) || qobject_cast<SegmentedToggle *>(w)
                    || qobject_cast<QSlider *>(w);
            QVERIFY2(!field, qPrintable(u"hand-made label/field row: \"%1\""_s.arg(first->text())));
        }
    }
}

}   // namespace dockfit
