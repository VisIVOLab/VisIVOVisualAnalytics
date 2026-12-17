#pragma once

#include "ColourBarColumn.h"
#include "ColourBarLayout.h"
#include "IsoLevels.h"

#include <QString>
#include <QVector>
#include <QWidget>


/// The legend of the 3-D view's isosurfaces (issue #526): one row per level,
/// highest first, with its colour, its value and its opacity. Floats at the
/// left of the bars in the view's colour-bar strip (ColourBarColumn), so it is
/// never over the data nor over a bar, and lets the mouse through. The unit is
/// said once, under the header. In a narrow pane the opacity column goes, then
/// the legend (visivo::isolegend::place). Drawn like the bars: light text with
/// a dark halo, no box, so it reads on any background.
class IsoLegend : public QWidget, public ColourBarStripItem
{
    Q_OBJECT

public:
    explicit IsoLegend(QWidget *parent = nullptr);

    /// Moves the legend onto `host` (the 3-D view now shown) and re-places it.
    void attachTo(QWidget *host);
    /// What it lists; `unit` follows each value. An empty list shows nothing.
    void setLevels(const QVector<visivo::isolevels::Level> &levels, const QString &unit);

    /// The text of a row: the level's value, then its opacity in percent unless `compact`.
    static QString rowText(const visivo::isolevels::Level &level, bool compact = false);

    int stripRightOffset() const override { return m_rightOffset; }
    void placeInStrip() override { this->relayout(); }
    /// The last row when `hidden` levels do not fit above the host's bottom reserve.
    static QString moreText(int hidden);

protected:
    bool eventFilter(QObject *obj, QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;

private:
    void reposition();   ///< relayout(), then re-fits the strip
    void relayout();     ///< size and place, from the bars and the pane now

    QVector<visivo::isolevels::Level> m_levels;
    QString m_unit;
    int m_rowsShown = 0;
    int m_rightOffset = 0;
    visivo::isolegend::Form m_form = visivo::isolegend::Form::Hidden;
};
