#ifndef PARTICLELAYERSPANEL_H
#define PARTICLELAYERSPANEL_H

// The components of a snapshot in one picture (issue #394): the list of layers
// (gas, dark matter, stars, black holes), what each looks like, and how the
// picture is drawn while the view moves and at rest. The layers themselves are
// app/ParticleLayers.h; this is the sidebar that edits them and the request
// the components view (a RaytraceViewport without a GPU view) asks the backend
// for. Lives in the particle window's "Components" card.

#include "app/ParticleLayers.h"

#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QStringList>
#include <QWidget>

#include <functional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QListWidget;
class QListWidgetItem;
class QNetworkAccessManager;
class QPushButton;
class QTimer;
class QToolButton;

class ParticleLayersPanel : public QWidget
{
    Q_OBJECT

public:
    /// One component of the snapshot, as the backend listed it at open.
    struct Component
    {
        QString name;
        QString reference;   ///< "<file>::gadget-type=0"
        qint64 rows{ -1 };
    };

    explicit ParticleLayersPanel(QWidget *parent = nullptr);

    void setBackend(const QString &url, const QString &token, const QString &sessionId);
    /// The dataset (the opened component) the backend resolves the snapshot from.
    void setDatasetId(const QString &datasetId) { m_datasetId = datasetId; }
    /// The components the snapshot offers, and the opened one, which a first
    /// picture starts with. @p suggestedQuantities: the opened component's
    /// numeric columns, offered for "Colour by" (the other components' columns
    /// are not known here; a name may be typed).
    void setComponents(const QList<Component> &components, const QString &opened,
                       const QStringList &suggestedQuantities);
    /// What a session of this table is kept under (its path).
    void setSessionKey(const QString &key) { m_sessionKey = key; }
    /// The picture of an earlier session if one was kept, else the opened
    /// component alone. Called when the view is turned on.
    void start();

    int layerCount() const { return static_cast<int>(m_set.layers.size()); }
    const visivo::particlelayers::LayerSet &layers() const { return m_set; }
    /// The layer to show in the editor (a Session Data row activated).
    void selectReference(const QString &reference);
    /// Takes the layer out (a Session Data row removed); false when it is not there.
    bool removeReference(const QString &reference);

    /// The request of a frame on screen, without camera and size: a sample
    /// while the view moves, every particle at rest if that is chosen or the
    /// user asked to refine. Remembers what it asked, for previewFrame().
    QJsonObject previewRequest(bool settled);
    /// A still or a movie: every particle, the windows as on screen.
    QJsonObject stillRequest() const;
    /// A frame arrived: the windows it was drawn with (X-Visivo-Layer-Windows)
    /// and the time it took.
    void takePreviewFrame(const QByteArray &windows, qint64 renderMs);

    /// "Draw every particle" once.
    void refineOnce() { m_refineOnce = true; }

signals:
    /// A look changed: the view draws again.
    void changed();
    /// The list changed (a component added, taken out, moved, shown or hidden):
    /// Session Data lists them.
    void listChanged();
    /// A line for the status bar.
    void message(const QString &text);
    /// "Draw every particle" was pressed.
    void refineRequested();
    /// "Save still…" was pressed: the window's output saves the picture.
    void saveStillRequested();

protected:
    void changeEvent(QEvent *event) override;

private:
    using Layer = visivo::particlelayers::Layer;

    void rebuildList(int select = -1);
    /// The arrows, drawn in the theme's colours (again when it changes).
    void refreshIcons();
    void syncEditor();
    void fillColourMaps();
    void currentChanged();
    void editLayer(const std::function<void(Layer &)> &edit);
    void addComponent(const Component &component);
    void removeCurrent();
    void moveCurrent(int delta);
    void applyPreset(int presetIndex);
    void saveLook();
    void loadPresets();
    void scheduleSave();
    void saveSession() const;
    QString lookKey(const visivo::particlelayers::Source &source) const;
    QJsonObject savedLook(const visivo::particlelayers::Source &source) const;
    QString sessionSettingsKey() const;
    int rowOf(int index) const;
    int indexOfRow(int row) const;
    QString layerText(const Layer &layer) const;
    QString noteText() const;

    QString m_backendUrl;
    QString m_token;
    QString m_sessionId;
    QString m_datasetId;
    QString m_sessionKey;
    QList<Component> m_components;
    QString m_opened;
    QStringList m_quantities;

    visivo::particlelayers::LayerSet m_set;
    QList<visivo::particlelayers::Preset> m_presets;
    bool m_presetsAsked{ false };
    QNetworkAccessManager *m_nam{ nullptr };

    // The frame being asked for, so its windows are read as that frame's.
    bool m_requestFull{ false };
    quint64 m_requestRevision{ 0 };
    bool m_refineOnce{ false };
    bool m_sameView{ false };   ///< a look was edited: the next frame is asked as the last was
    qint64 m_lastMs{ -1 };
    bool m_lastFull{ false };
    int m_lastBudget{ 0 };

    QTimer *m_saveTimer{ nullptr };
    bool m_syncing{ false };   ///< the editor is being filled: its edits are not the user's

    QListWidget *m_list{ nullptr };
    QToolButton *m_addButton{ nullptr };
    QPushButton *m_removeButton{ nullptr };
    QToolButton *m_frontButton{ nullptr };
    QToolButton *m_backButton{ nullptr };
    QWidget *m_editor{ nullptr };
    QComboBox *m_preset{ nullptr };
    QComboBox *m_colourMap{ nullptr };
    QComboBox *m_scale{ nullptr };
    QDoubleSpinBox *m_intensity{ nullptr };
    QComboBox *m_quantity{ nullptr };
    QCheckBox *m_quantityLog{ nullptr };
    QComboBox *m_composite{ nullptr };
    QDoubleSpinBox *m_opacity{ nullptr };
    QDoubleSpinBox *m_markerMin{ nullptr };
    QDoubleSpinBox *m_markerMax{ nullptr };
    QDoubleSpinBox *m_markerOpacity{ nullptr };
    QWidget *m_markerRow{ nullptr };
    QWidget *m_lightRows{ nullptr };
    QPushButton *m_saveLook{ nullptr };
    QPushButton *m_remeasure{ nullptr };
    QComboBox *m_quality{ nullptr };
    QDoubleSpinBox *m_gamma{ nullptr };
    QPushButton *m_refine{ nullptr };
    QPushButton *m_saveStill{ nullptr };
    QLabel *m_note{ nullptr };
    QLabel *m_hint{ nullptr };
};

#endif // PARTICLELAYERSPANEL_H
