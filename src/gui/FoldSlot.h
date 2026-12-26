#ifndef FoldSlot_h
#define FoldSlot_h

// FoldSlot.h
// The one way a strip of controls gives way when it is too narrow, so that no word is cut:
// the pane toolbar (PaneToolbar) and the pane headers (PaneGrid::makeHeader). The strip
// decides what folds; the slot knows how: a segmented toggle becomes a drop-down reading its
// current segment, a button or a label is left out (the toolbar lists the buttons in "⋯").

#include "ReadoutLabel.h"
#include "theme/SegmentedToggle.h"
#include "theme/VisivoTheme.h"

#include <QAbstractButton>
#include <QEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPointer>
#include <QToolButton>

#include <algorithm>
#include <functional>

// One foldable control of a strip (the pane toolbar, a pane header). Folding hides a box around the control, never the
// control itself, so what the window showed or hid (the region shapes, Linked) is kept.
class FoldSlot : public QWidget
{
public:
    FoldSlot(QWidget *content, std::function<void()> changed, QWidget *parent)
        : QWidget(parent), m_content(content), m_changed(std::move(changed))
    {
        auto *layout = new QHBoxLayout(this);
        layout->setContentsMargins(0, 0, 0, 0);
        layout->setSpacing(0);
        m_box = new QWidget(this);
        auto *boxLayout = new QHBoxLayout(m_box);
        boxLayout->setContentsMargins(0, 0, 0, 0);
        boxLayout->addWidget(content);
        layout->addWidget(m_box);
        if (auto *toggle = qobject_cast<SegmentedToggle *>(content))
            addDropDown(toggle, layout);
        content->installEventFilter(this);
        apply();
    }

    /// What a control takes in a strip: the room the cursor readout wants, a set minimum,
    /// nothing for a text that may be elided away, else its own size.
    static int naturalWidth(const QWidget *w)
    {
        if (const auto *readout = dynamic_cast<const ReadoutLabel *>(w))
            return std::min(readout->keptWidth(), w->maximumWidth());
        int width = w->minimumWidth();
        if (width <= 0)
            width = w->minimumSizeHint().width() == 0 ? 0 : w->sizeHint().width();
        return std::min(width, w->maximumWidth());
    }

    QWidget *content() const { return m_content; }
    QToolButton *dropDown() const { return m_dropDown; }
    bool isFolded() const { return m_folded; }
    /// The window's own choice, which folding leaves alone.
    bool contentHidden() const
    {
        return !m_content
                || (m_content->isHidden()
                    && m_content->testAttribute(Qt::WA_WState_ExplicitShowHide));
    }
    /// Only what has another place to go: a menu entry, a drop-down, or a text to leave out.
    bool canFold() const
    {
        // The readout is never folded away: it shrinks, leaving fields out.
        if (contentHidden() || naturalWidth(m_content) <= 0
            || dynamic_cast<const ReadoutLabel *>(m_content.data()))
            return false;
        if (m_dropDown)
            return naturalWidth(m_content) > m_dropDown->sizeHint().width();
        return qobject_cast<QAbstractButton *>(m_content.data())
                || qobject_cast<QLabel *>(m_content.data());
    }

    void setFolded(bool folded)
    {
        m_folded = folded;
        apply();
    }

protected:
    bool eventFilter(QObject *watched, QEvent *event) override
    {
        if (watched == m_content
            && (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)) {
            apply();
            m_changed();
        }
        return false;
    }

private:
    void addDropDown(SegmentedToggle *toggle, QHBoxLayout *layout)
    {
        m_dropDown = new QToolButton(this);
        m_dropDown->setPopupMode(QToolButton::InstantPopup);
        m_dropDown->setCursor(Qt::PointingHandCursor);
        // The selected segment's look: what is armed stays on screen when folded.
        m_dropDown->setStyleSheet(QStringLiteral(
                "QToolButton{background:%1;color:%2;border:none;border-radius:4px;"
                "font-size:11px;font-weight:600;padding:3px 8px;}"
                "QToolButton::menu-indicator{image:none;width:0;}")
                                          .arg(QLatin1StringView(VisivoTheme::kPrimary()),
                                               QLatin1StringView(VisivoTheme::kOnPrimary())));
        auto *menu = new QMenu(m_dropDown);
        menu->setToolTipsVisible(true);
        m_dropDown->setMenu(menu);
        QObject::connect(menu, &QMenu::aboutToShow, menu, [menu, toggle]() {
            menu->clear();
            for (QAbstractButton *segment : toggle->buttons()) {
                QAction *a = menu->addAction(segment->text());
                a->setToolTip(segment->toolTip());
                a->setCheckable(true);
                a->setChecked(segment->isChecked());
                a->setEnabled(segment->isEnabled());
                QObject::connect(a, &QAction::triggered, segment, [segment]() { segment->click(); });
            }
        });
        const auto read = [this, toggle]() {
            const QList<QAbstractButton *> segments = toggle->buttons();
            const int i = toggle->currentIndex();
            const bool chosen = i >= 0 && i < segments.size();
            m_dropDown->setText((chosen ? segments[i]->text() + u' ' : QString()) + QChar(0x25BE));
            m_dropDown->setToolTip(chosen ? segments[i]->toolTip() : QString());
            m_changed();
        };
        QObject::connect(toggle, &SegmentedToggle::looksChanged, this, read);
        // Also the segments themselves: a window that syncs its toggle blocks the toggle's
        // signals (the segment let go still reports), and the folded button must not keep
        // reading the old segment.
        for (QAbstractButton *segment : toggle->buttons())
            QObject::connect(segment, &QAbstractButton::toggled, this, read);
        layout->addWidget(m_dropDown);
        const QList<QAbstractButton *> segments = toggle->buttons();
        const int i = toggle->currentIndex();
        if (i >= 0 && i < segments.size())
            m_dropDown->setText(segments[i]->text() + u' ' + QChar(0x25BE));
        m_dropDown->hide();
    }

    void apply()
    {
        m_box->setVisible(!m_folded);
        if (m_dropDown)
            m_dropDown->setVisible(m_folded);
        // Not before it is in a strip: shown without a parent it would be a window of its own.
        if (parentWidget())
            setVisible(!contentHidden() && (!m_folded || m_dropDown));
    }

    QPointer<QWidget> m_content;
    std::function<void()> m_changed;
    QWidget *m_box{ nullptr };
    QToolButton *m_dropDown{ nullptr };
    bool m_folded{ false };
};

#endif // FoldSlot_h
