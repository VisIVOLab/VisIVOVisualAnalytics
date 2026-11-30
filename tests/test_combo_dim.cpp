// test_combo_dim.cpp
// VisivoTheme::dimDisabledComboItems: a combo box's popup shows a choice that cannot be
// taken dimmed, and keeps doing so when the style switches between a menu-style and a
// list-style popup (SH_ComboBox_Popup), which makes Qt replace its built-in delegate.
//
// A process of its own: it needs QtWidgets, which VisIVOTests does not link.

#include "theme/VisivoTheme.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QComboBox>
#include <QImage>
#include <QListView>
#include <QProxyStyle>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QtTest/QtTest>

#include <algorithm>
#include <cmath>

namespace {

// A style that says whether the combo popup is a menu or a list.
class PopupStyle : public QProxyStyle
{
public:
    explicit PopupStyle(bool menuPopup) : m_menuPopup(menuPopup) {}
    int styleHint(StyleHint hint, const QStyleOption *option = nullptr,
                  const QWidget *widget = nullptr,
                  QStyleHintReturn *returnData = nullptr) const override
    {
        if (hint == SH_ComboBox_Popup)
            return m_menuPopup ? 1 : 0;
        return QProxyStyle::styleHint(hint, option, widget, returnData);
    }

private:
    bool m_menuPopup;
};

QComboBox *makeCombo(bool dim, QWidget *parent)
{
    auto *combo = new QComboBox(parent);
    combo->addItem(QStringLiteral("Uniform"));
    combo->addItem(QStringLiteral("Smoothing length"));
    combo->addItem(QStringLiteral("From neighbours"));
    qobject_cast<QStandardItemModel *>(combo->model())->item(1)->setEnabled(false);
    if (dim)
        VisivoTheme::dimDisabledComboItems(combo);
    return combo;
}

// How much ink (distance from the row's own background) a row of the open popup has.
double rowInk(QComboBox *combo, int row)
{
    QAbstractItemView *view = combo->view();
    const QImage img = view->viewport()->grab().toImage();
    const QRect r = view->visualRect(combo->model()->index(row, 0)).adjusted(8, 2, -8, -2);
    const QColor bg = img.pixelColor(qMin(r.left() + 1, img.width() - 1),
                                     qMin(r.top() + 1, img.height() - 1));
    double ink = 0.0;
    for (int y = qMax(0, r.top()); y <= qMin(img.height() - 1, r.bottom()); ++y)
        for (int x = qMax(0, r.left()); x <= qMin(img.width() - 1, r.right()); ++x) {
            const QColor c = img.pixelColor(x, y);
            ink = qMax(ink, std::abs(c.redF() - bg.redF()) + std::abs(c.greenF() - bg.greenF())
                                    + std::abs(c.blueF() - bg.blueF()));
        }
    return ink;
}

QSize rowHint(QComboBox *combo)
{
    QStyleOptionViewItem option;
    option.initFrom(combo->view());
    return combo->view()->itemDelegate()->sizeHint(option, combo->model()->index(0, 0));
}

} // namespace

class TestComboDim : public QObject
{
    Q_OBJECT

private slots:
    void aDisabledChoiceIsDimmed()
    {
        QWidget host;
        QComboBox *combo = makeCombo(true, &host);
        host.show();
        combo->showPopup();
        QApplication::processEvents();
        const double enabled = rowInk(combo, 2);
        const double disabled = rowInk(combo, 1);
        QVERIFY2(enabled > 0.1, qPrintable(QString::number(enabled)));
        QVERIFY2(disabled < enabled * 0.7, qPrintable(QString::number(disabled / enabled)));
    }

    void theDimmingSurvivesTheStyleSwitchingTheDelegate()
    {
        PopupStyle menu(true), list(false);
        // Both directions: what Qt picks for a plain combo is what the dimmed
        // one has underneath, and the disabled row is still dimmed.
        for (const bool toMenu : { false, true }) {
            QWidget host;
            QComboBox *plain = makeCombo(false, &host);
            QComboBox *dimmed = makeCombo(true, &host);
            PopupStyle &first = toMenu ? list : menu;
            PopupStyle &second = toMenu ? menu : list;
            host.show();
            plain->setStyle(&first);
            dimmed->setStyle(&first);
            QApplication::processEvents();
            plain->setStyle(&second);
            dimmed->setStyle(&second);
            QApplication::processEvents();   // the wrapper is put back after the switch
            const QString where = toMenu ? QStringLiteral("list to menu")
                                         : QStringLiteral("menu to list");
            QCOMPARE(rowHint(dimmed), rowHint(plain));
            dimmed->showPopup();
            QApplication::processEvents();
            const double enabled = rowInk(dimmed, 2);
            const double disabled = rowInk(dimmed, 1);
            QVERIFY2(enabled > 0.1, qPrintable(where));
            QVERIFY2(disabled < enabled * 0.7, qPrintable(where));
            dimmed->hidePopup();
            plain->setStyle(nullptr);
            dimmed->setStyle(nullptr);
        }
    }

    void theTwoStylesGiveDifferentDelegates()
    {
        // The precondition of the test above: a plain combo's delegate does
        // change with the hint, so a wrapper that blocked it would show.
        PopupStyle menu(true), list(false);
        QWidget host;
        QComboBox *a = makeCombo(false, &host);
        QComboBox *b = makeCombo(false, &host);
        a->setStyle(&menu);
        b->setStyle(&list);
        QVERIFY(QString::fromLatin1(a->view()->itemDelegate()->metaObject()->className())
                != QString::fromLatin1(b->view()->itemDelegate()->metaObject()->className()));
        a->setStyle(nullptr);
        b->setStyle(nullptr);
    }

    void wrappingTwiceDoesNotStack()
    {
        QWidget host;
        QComboBox *combo = makeCombo(true, &host);
        QAbstractItemDelegate *once = combo->view()->itemDelegate();
        VisivoTheme::dimDisabledComboItems(combo);
        QCOMPARE(combo->view()->itemDelegate(), once);
    }

    // Issue #603: the themed spin box buttons drew no arrow in the light theme
    // (styling the buttons takes the style's own away, and the sheet gave none
    // back). Each half of the button column must hold a glyph that stands out of
    // its background, in both themes.
    void aSpinBoxShowsItsArrowsInBothThemes_data()
    {
        QTest::addColumn<bool>("light");
        QTest::newRow("light") << true;
        QTest::newRow("dark") << false;
    }

    void aSpinBoxShowsItsArrowsInBothThemes()
    {
        QFETCH(bool, light);
        qApp->setStyleSheet(light ? VisivoTheme::lightStyleSheet() : VisivoTheme::darkStyleSheet());
        QSpinBox box;
        box.setRange(1, 512);
        box.resize(110, 40);
        const QImage image = box.grab().toImage();
        const auto contrast = [&](int y0, int y1) {
            int lo = 255, hi = 0;
            for (int y = y0; y < y1; ++y)
                for (int x = image.width() - 17; x < image.width() - 2; ++x) {
                    const int g = qGray(image.pixel(x, y));
                    lo = std::min(lo, g);
                    hi = std::max(hi, g);
                }
            return hi - lo;
        };
        const int half = image.height() / 2;
        const int up = contrast(3, half - 1);
        const int down = contrast(half + 1, image.height() - 3);
        qApp->setStyleSheet(QString());
        QVERIFY2(up > 40, qPrintable(QString::number(up)));
        QVERIFY2(down > 40, qPrintable(QString::number(down)));
    }
};

QTEST_MAIN(TestComboDim)
#include "test_combo_dim.moc"
