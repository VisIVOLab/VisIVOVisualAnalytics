#ifndef MASSFUNCTIONSPANEL_H
#define MASSFUNCTIONSPANEL_H

#include "app/MassFunctions.h"

#include <QPointer>
#include <QWidget>

class QCheckBox;
class QComboBox;
class QCPAxisRect;
class QCPTextElement;
class QCustomPlot;
class QDoubleSpinBox;
class QLabel;
class QLineEdit;
class QPlainTextEdit;
class QPushButton;

/// The galaxy stellar mass function and the black-hole luminosity function of the box the
/// catalogue is of (issue #602), as one figure of two panels, from the object table of the
/// dialog it sits in and from what /v1/tasks/box_population reads (the box's volume and the
/// accretion rate of every black hole). The binning, the volume, the efficiency and the
/// observed function are changed here and redrawn at once: nothing goes back to the backend.
/// Everything a number depends on is written on the figure and into the files.
class MassFunctionsPanel : public QWidget
{
    Q_OBJECT
public:
    explicit MassFunctionsPanel(QWidget *parent = nullptr);

    /// The object table the stellar mass function is of: the stellar masses (Msun, NaN where
    /// not known), what the run was (one line each, for the figure) and what it leaves out
    /// of the function (a limit on the objects, centrals only), said under the figure.
    void setObjects(const QVector<double> &stellarMassMsun, const QStringList &objectLines,
                    const QStringList &caveats);
    void clearObjects();
    /// What the backend read: the volume and the accretion rates.
    void setPopulation(const visivo::massfn::Population &population);
    /// A read is under way (the button waits) or ended with @p text to say.
    void setReading(bool reading, const QString &text = {});

    bool hasObjects() const { return m_haveObjects; }
    bool hasPopulation() const { return m_havePopulation; }
    /// Something to save: a function with at least one bin.
    bool hasFunctions() const;
    QCustomPlot *plot() const;
    /// The figure as a file, with the definitions written under the two panels (on screen
    /// they are in the box below, not on the plot).
    bool savePng(const QString &path, int width, int height);
    bool savePdf(const QString &path, const QString &title);
    /// The functions on show as a file, with every definition.
    QString csv() const;
    QByteArray fits() const;

    /// Whether a read can be asked for (not while another run is under way).
    void setReadAllowed(bool allowed);

signals:
    /// The figure was drawn again: what there is to save may have changed.
    void drawn();
    /// The user asks for the volume and the accretion rates to be read again.
    void readRequested();

private:
    void update();
    void draw();
    /// Puts the caption under the panels (a saved figure) or takes it off again.
    void setFigureCaption(bool on);
    /// The warning above the figure and the note under it.
    void updateTexts(const visivo::massfn::Function *smf, const visivo::massfn::Function *lf);
    /// Volume the functions are normalised by under the mode chosen: NaN for counts.
    double chosenVolumeMpc3() const;
    QString volumeText() const;
    QStringList definitions() const;
    void drawFunction(const visivo::massfn::Function &f, QCPAxisRect *rect, const QString &name,
                      const QColor &colour);

    QPointer<QCustomPlot> m_plot;
    QPointer<QCPAxisRect> m_smfRect, m_lfRect;
    QPointer<QCPTextElement> m_caption;
    QPointer<QPushButton> m_read;
    QPointer<QLabel> m_status, m_warning, m_note;
    QPointer<QPlainTextEdit> m_defs;
    QPointer<QComboBox> m_volumeMode, m_convention;
    QPointer<QLineEdit> m_ownVolume, m_minLog;
    QPointer<QDoubleSpinBox> m_smfWidth, m_lfWidth, m_efficiency;
    QPointer<QCheckBox> m_baldry;

    QVector<double> m_logMass;
    QStringList m_objectLines, m_caveats;
    bool m_haveObjects{ false }, m_havePopulation{ false };
    visivo::massfn::Population m_population;
    QVector<visivo::massfn::Function> m_functions;
};

#endif
