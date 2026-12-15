#ifndef HiMassBlock_h
#define HiMassBlock_h

// HiMassBlock.h
// The settings of the HI mass of a region (issues #401, #863), as a block of the
// right Inspector: the distance the mass is computed at, and the formula in one line.
// The mass itself comes with Analyse Region, on a map of HI flux; this block only
// holds the distance (kept between sessions, shared by the cube and the image
// viewers: RegionFluxUi.h) and says whether the map shown can have a mass at all.
//
// It replaces the input dialog the distance used to be typed in: a tool's
// parameters live in the Inspector, not in a dialog of their own.

#include "ToolParamBlock.h"

#include <QPointer>

class QLabel;
class QLineEdit;

class HiMassBlock : public ToolParamBlock
{
    Q_OBJECT
public:
    explicit HiMassBlock(QWidget *parent = nullptr);

    /// Tell the block what the map shown is: @p applies is whether an HI mass can be
    /// computed from it, @p reason the sentence for when it cannot (CommandGate).
    void setMapState(bool applies, const QString &reason);

    /// The one-line formula the block states, for the docs and the tests.
    static QString formulaText();

private:
    void commit();
    void refreshStatus();
    /// Show the stored distance again: another viewer's panel changed it.
    void adoptStoredDistance();
    /// Tell the other open panels the stored distance changed.
    void notifyPeers();

    QPointer<QLineEdit> m_distance;
    QPointer<QLabel> m_mapNote;
};

#endif   // HiMassBlock_h
