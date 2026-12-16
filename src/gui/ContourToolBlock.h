#ifndef ContourToolBlock_h
#define ContourToolBlock_h

// ContourToolBlock.h
// The Parameters block of the Contours tool, the same in every viewer (issue
// #681): a "Show contours" check box for the set that is picked, the "Contours
// of" box that picks which source's set that is (ContourSets.h), the shared
// ContourSettingsPanel, and Export Contour Lines. It holds no contours: the window
// keeps its ContourLayers, tells the block what to list and show, and applies
// what the block reports. The image window and the cube window mount an
// instance each in the Inspector's tool-settings stack; a viewer with another
// kind of source lists it as one more Target (ContourSets.h).

#include "ContourSets.h"
#include "ContourSettings.h"

#include <QPointer>
#include <QVector>
#include <QWidget>

class ContourSettingsPanel;
class QCheckBox;
class QComboBox;
class QPushButton;

class ContourToolBlock : public QWidget
{
    Q_OBJECT
public:
    /// @p exportTip says what Export Contour Lines writes in this viewer.
    explicit ContourToolBlock(const QString &exportTip, QWidget *parent = nullptr);

    ContourSettingsPanel *panel() const { return m_panel; }

    /// List @p targets and stand on line @p show (-1 for none). Does not emit
    /// targetPicked(). The box is hidden while there is nothing to choose from.
    void setTargets(const QVector<visivo::contours::Target> &targets, int show);
    const QVector<visivo::contours::Target> &targets() const { return m_targets; }
    int currentIndex() const;
    /// The line the box stands on, or null. Valid until the next setTargets().
    const visivo::contours::Target *current() const;
    /// Stand on line @p index; emits targetPicked().
    void setCurrentIndex(int index);

    /// Show the settings of the picked set (or the defaults when it has none),
    /// why nothing is drawn, and whether the panel can be edited.
    void showSettings(const visivo::contours::Settings &settings, const QString &problem,
                      bool editable);
    /// The "Show contours" box and Delete follow the picked set; neither emits.
    void setShown(bool shown);
    void setDeletable(bool deletable);

signals:
    /// The user picked another line of the box.
    void targetPicked();
    /// The user ticked or cleared "Show contours".
    void showToggled(bool on);
    void deleteRequested();
    void exportRequested();

private:
    QPointer<QCheckBox> m_show;
    QPointer<QWidget> m_targetRow;
    QPointer<QComboBox> m_target;
    QPointer<QPushButton> m_delete;
    QPointer<ContourSettingsPanel> m_panel;
    QVector<visivo::contours::Target> m_targets;
};

#endif   // ContourToolBlock_h
