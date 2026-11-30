#include "ParticleLayersPanel.h"

#include "ColormapIcon.h"
#include "vtk/ColorMaps.h"
#include "app/BackendClient.h"
#include "theme/VisivoTheme.h"

#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDoubleSpinBox>
#include <QEvent>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QLinearGradient>
#include <QListWidget>
#include <QMenu>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <utility>

using namespace Qt::Literals::StringLiterals;
namespace pl = visivo::particlelayers;

namespace {

/// The colour maps offered by name: all start dark, as a layer's faint pixels
/// are drawn in the first colours of its map. The backend knows these (and any
/// matplotlib name).
const QStringList &mapNames()
{
    static const QStringList names{ u"Inferno"_s, u"Magma"_s,   u"Plasma"_s,      u"Viridis"_s,
                                    u"Cividis"_s, u"afmhot"_s,  u"Glow"_s,        u"Gray"_s,
                                    u"RdYlBu_r"_s, u"Coolwarm"_s, u"Temperature"_s };
    return names;
}

QIcon iconOf(const QJsonValue &colormap)
{
    if (colormap.isString()) {
        const std::string name = colormap.toString().toStdString();
        // Names the app's own maps do not have (afmhot, RdYlBu_r) draw no swatch.
        const auto known = ColorMaps::GetColorMapNames();
        if (std::find(known.begin(), known.end(), name) == known.end())
            return {};
        return makeColormapIcon(name, 28, 10);
    }
    // Control points: drawn as the gradient they are.
    QPixmap pix(28, 10);
    pix.fill(Qt::black);
    QLinearGradient gradient(0, 0, 28, 0);
    for (const QJsonValue &p : colormap.toArray()) {
        const QJsonArray a = p.toArray();
        if (a.size() == 4)
            gradient.setColorAt(std::clamp(a.at(0).toDouble(), 0.0, 1.0),
                                QColor::fromRgbF(std::clamp(a.at(1).toDouble(), 0.0, 1.0),
                                                 std::clamp(a.at(2).toDouble(), 0.0, 1.0),
                                                 std::clamp(a.at(3).toDouble(), 0.0, 1.0)));
    }
    QPainter painter(&pix);
    painter.fillRect(pix.rect(), gradient);
    return QIcon(pix);
}

QString shown(QString name)
{
    if (!name.isEmpty())
        name[0] = name[0].toUpper();
    return name;
}

QDoubleSpinBox *spin(double lo, double hi, double step, int decimals, double value,
                     QWidget *parent)
{
    auto *s = new QDoubleSpinBox(parent);
    s->setRange(lo, hi);
    s->setSingleStep(step);
    s->setDecimals(decimals);
    s->setValue(value);
    s->setKeyboardTracking(false);
    return s;
}

} // namespace

ParticleLayersPanel::ParticleLayersPanel(QWidget *parent)
    : QWidget(parent), m_nam(new QNetworkAccessManager(this))
{
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(6);

    m_hint = new QLabel(
            u"One layer per component, drawn from the back of the list to the front. Each has "
            u"its own colour map, brightness and visibility."_s,
            this);
    m_hint->setWordWrap(true);
    m_hint->setStyleSheet(u"color: #64748b;"_s);
    root->addWidget(m_hint);

    // Front on top, as a layer stack is usually shown.
    m_list = new QListWidget(this);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setIconSize(QSize(28, 10));
    // A long row is cut short, never a scroll bar sideways: the card fits the dock.
    m_list->setTextElideMode(Qt::ElideRight);
    m_list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    m_list->setMinimumHeight(96);
    m_list->setMaximumHeight(150);
    m_list->setAccessibleName(u"Components in the picture"_s);
    root->addWidget(m_list);

    auto *buttons = new QGridLayout;
    m_addButton = new QToolButton(this);
    m_addButton->setText(u"Add component…"_s);
    m_addButton->setPopupMode(QToolButton::InstantPopup);
    m_addButton->setToolTip(u"Put another particle type of this snapshot in the picture, "
                            u"with its own colour map"_s);
    m_addButton->setMenu(new QMenu(m_addButton));
    connect(m_addButton->menu(), &QMenu::aboutToShow, this, [this]() {
        // What is in the picture is not offered again.
        for (QAction *a : m_addButton->menu()->actions())
            if (!a->data().toString().isEmpty())
                a->setEnabled(m_set.indexOfReference(a->data().toString()) < 0);
    });
    m_frontButton = new QToolButton(this);
    m_frontButton->setAccessibleName(u"Toward the front"_s);
    m_frontButton->setToolTip(u"Toward the front: drawn after the layers below it, so it is "
                              u"not dimmed by an absorbing one"_s);
    m_backButton = new QToolButton(this);
    m_backButton->setAccessibleName(u"Toward the back"_s);
    m_backButton->setToolTip(u"Toward the back"_s);
    m_removeButton = new QPushButton(u"Remove"_s, this);
    m_removeButton->setToolTip(u"Take this component out of the picture"_s);
    refreshIcons();
    // Two rows: the sidebar is a fixed ~270 px column, too narrow for the four
    // controls side by side (Remove was squeezed to "Re").
    buttons->addWidget(m_addButton, 0, 0, 1, 3);
    buttons->addWidget(m_frontButton, 1, 0);
    buttons->addWidget(m_backButton, 1, 1);
    buttons->addWidget(m_removeButton, 1, 2);
    buttons->setColumnStretch(2, 1);
    buttons->setContentsMargins(0, 0, 0, 0);
    buttons->setSpacing(4);
    root->addLayout(buttons);

    // ── The look of the selected component ───────────────────────────────────
    m_editor = new QWidget(this);
    auto *form = new QFormLayout(m_editor);
    form->setContentsMargins(0, 0, 0, 0);
    // The sidebar is about 270 px wide: a label beside its field would not fit.
    form->setRowWrapPolicy(QFormLayout::WrapAllRows);
    form->setVerticalSpacing(4);
    m_preset = new QComboBox(m_editor);
    m_preset->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_preset->setMinimumContentsLength(8);
    m_preset->setToolTip(u"A common look for this component. Everything below can be changed "
                         u"after it."_s);
    form->addRow(u"Look"_s, m_preset);
    m_colourMap = new QComboBox(m_editor);
    m_colourMap->setIconSize(QSize(28, 10));
    m_colourMap->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_colourMap->setMinimumContentsLength(8);
    m_colourMap->setToolTip(u"The component's colours"_s);
    fillColourMaps();
    form->addRow(u"Colour map"_s, m_colourMap);

    m_lightRows = new QWidget(m_editor);
    auto *light = new QFormLayout(m_lightRows);
    light->setContentsMargins(0, 0, 0, 0);
    light->setRowWrapPolicy(QFormLayout::WrapAllRows);
    light->setVerticalSpacing(4);
    m_scale = new QComboBox(m_lightRows);
    m_scale->addItem(u"Logarithmic"_s, u"log"_s);
    m_scale->addItem(u"Linear"_s, u"linear"_s);
    m_scale->addItem(u"Asinh"_s, u"asinh"_s);
    m_scale->setToolTip(u"How the column density maps to brightness. Its window is measured "
                        u"once and kept as the view turns."_s);
    light->addRow(u"Scale"_s, m_scale);
    m_quantity = new QComboBox(m_lightRows);
    m_quantity->setEditable(true);
    m_quantity->setInsertPolicy(QComboBox::NoInsert);
    m_quantity->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_quantity->setMinimumContentsLength(6);
    m_quantity->setToolTip(u"A column whose mass-weighted mean along each ray sets the hue "
                           u"(temperature of the gas, say). Empty: the colours follow the "
                           u"density. Changing it prepares the component's particles again."_s);
    m_quantityLog = new QCheckBox(u"log"_s, m_lightRows);
    auto *quantityRow = new QHBoxLayout;
    quantityRow->setContentsMargins(0, 0, 0, 0);
    quantityRow->addWidget(m_quantity, 1);
    quantityRow->addWidget(m_quantityLog);
    light->addRow(u"Colour by"_s, quantityRow);
    m_composite = new QComboBox(m_lightRows);
    m_composite->addItem(u"Adds light"_s, u"emission"_s);
    m_composite->addItem(u"Absorbs what is behind it"_s, u"absorption"_s);
    m_composite->setToolTip(u"Emission adds to the layers behind it; absorption dims them, "
                            u"as dust does, and adds its own light. List an absorbing layer "
                            u"before the stars to keep dense gas from hiding them."_s);
    light->addRow(u"Composite"_s, m_composite);
    m_opacity = spin(0.0, 50.0, 0.1, 2, 1.0, m_lightRows);
    m_opacity->setToolTip(u"Optical depth of an absorbing layer at the top of its window"_s);
    light->addRow(u"Opacity"_s, m_opacity);
    form->addRow(m_lightRows);

    m_markerRow = new QWidget(m_editor);
    auto *markers = new QFormLayout(m_markerRow);
    markers->setContentsMargins(0, 0, 0, 0);
    markers->setRowWrapPolicy(QFormLayout::WrapAllRows);
    markers->setVerticalSpacing(4);
    m_markerMin = spin(0.5, 64.0, 0.5, 1, 3.0, m_markerRow);
    m_markerMax = spin(0.5, 64.0, 0.5, 1, 16.0, m_markerRow);
    m_markerOpacity = spin(0.0, 1.0, 0.05, 2, 0.8, m_markerRow);
    m_markerOpacity->setToolTip(u"How much of the picture a marker covers (1: all of it)"_s);
    m_markerMin->setSuffix(u" px"_s);
    m_markerMax->setSuffix(u" px"_s);
    m_markerMin->setToolTip(u"Radius of the lightest marker"_s);
    m_markerMax->setToolTip(u"Radius of the most massive marker (the size grows with the "
                            u"logarithm of the mass)"_s);
    markers->addRow(u"Smallest"_s, m_markerMin);
    markers->addRow(u"Largest"_s, m_markerMax);
    markers->addRow(u"Marker opacity"_s, m_markerOpacity);
    form->addRow(m_markerRow);

    m_intensity = spin(0.0, 100.0, 0.1, 2, 1.0, m_editor);
    m_intensity->setToolTip(u"How bright the component is, as a factor of its colours "
                            u"(markers fade below 1)"_s);
    form->addRow(u"Intensity"_s, m_intensity);

    auto *lookRow = new QVBoxLayout;
    lookRow->setSpacing(4);
    m_saveLook = new QPushButton(u"Save look"_s, m_editor);
    m_saveLook->setToolTip(u"Keep this look for this particle type: it is the one a new "
                           u"picture of any snapshot starts from"_s);
    m_remeasure = new QPushButton(u"Re-measure brightness"_s, m_editor);
    m_remeasure->setToolTip(u"The brightness windows are measured on the first picture and "
                            u"kept, so the view does not flicker as it turns. Measure them "
                            u"again from what is on screen."_s);
    lookRow->addWidget(m_saveLook);
    lookRow->addWidget(m_remeasure);
    form->addRow(lookRow);
    root->addWidget(m_editor);

    // ── The picture ──────────────────────────────────────────────────────────
    auto *picture = new QFormLayout;
    picture->setContentsMargins(0, 0, 0, 0);
    picture->setRowWrapPolicy(QFormLayout::WrapAllRows);
    picture->setVerticalSpacing(4);
    m_quality = new QComboBox(this);
    m_quality->addItem(u"Sample while moving, every particle at rest"_s, true);
    m_quality->addItem(u"Sample always"_s, false);
    m_quality->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_quality->setMinimumContentsLength(8);
    m_quality->setToolTip(u"While the view moves each component draws a sample of its "
                          u"particles, each standing for those it left out: the view stays "
                          u"interactive. At rest every particle is drawn, which takes a few "
                          u"seconds for tens of millions."_s);
    picture->addRow(u"Quality"_s, m_quality);
    m_gamma = spin(0.1, 10.0, 0.1, 2, 1.0, this);
    m_gamma->setToolTip(u"Of the whole picture. The colour maps are display colours already, "
                        u"so 1 is usually right."_s);
    picture->addRow(u"Gamma"_s, m_gamma);
    root->addLayout(picture);
    m_refine = new QPushButton(u"Draw every particle"_s, this);
    m_refine->setToolTip(u"Draw this view from every particle of every component once"_s);
    // The still of this picture, by the window's output (rendered on the backend
    // with every particle, then saved as a PNG).
    m_saveStill = new QPushButton(u"Save still…"_s, this);
    m_saveStill->setToolTip(u"Render this picture from every particle and save it as a PNG "
                            u"(Output, below, also makes a movie)"_s);
    // One under the other: side by side they need more than the column has.
    root->addWidget(m_refine);
    root->addWidget(m_saveStill);
    m_note = new QLabel(this);
    m_note->setWordWrap(true);
    m_note->setStyleSheet(u"color: #64748b;"_s);
    root->addWidget(m_note);

    m_saveTimer = new QTimer(this);
    m_saveTimer->setSingleShot(true);
    m_saveTimer->setInterval(600);
    connect(m_saveTimer, &QTimer::timeout, this, [this]() { saveSession(); });

    // ── Wiring ───────────────────────────────────────────────────────────────
    connect(m_list, &QListWidget::currentRowChanged, this, [this](int) { currentChanged(); });
    connect(m_list, &QListWidget::itemChanged, this, [this](QListWidgetItem *item) {
        if (m_syncing)
            return;
        const int index = indexOfRow(m_list->row(item));
        if (index < 0)
            return;
        const bool visible = item->checkState() == Qt::Checked;
        if (m_set.layers[index].visible == visible)
            return;
        m_set.layers[index].visible = visible;
        m_set.touch();
        m_sameView = true;
        // Hiding does not change what the backend prepares: the view composes
        // its maps again.
        emit listChanged();
        emit changed();
        scheduleSave();
    });
    connect(m_removeButton, &QPushButton::clicked, this, [this]() { removeCurrent(); });
    connect(m_frontButton, &QPushButton::clicked, this, [this]() { moveCurrent(+1); });
    connect(m_backButton, &QPushButton::clicked, this, [this]() { moveCurrent(-1); });
    connect(m_preset, &QComboBox::activated, this, [this](int i) {
        if (!m_syncing)
            applyPreset(m_preset->itemData(i).toInt());
    });
    connect(m_colourMap, &QComboBox::activated, this, [this](int i) {
        if (m_syncing)
            return;
        const QJsonValue value = QJsonValue::fromVariant(m_colourMap->itemData(i));
        // "Preset colours" (control points) is kept as the layer has it.
        if (value.isString())
            editLayer([value](Layer &l) { l.colormap = value; });
    });
    connect(m_scale, &QComboBox::activated, this, [this](int i) {
        if (m_syncing)
            return;
        const QString scale = m_scale->itemData(i).toString();
        editLayer([scale](Layer &l) { l.setScale(scale); });
    });
    connect(m_intensity, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!m_syncing)
            editLayer([v](Layer &l) { l.intensity = v; });
    });
    const auto quantityEdited = [this]() {
        if (m_syncing)
            return;
        const QString field = m_quantity->currentText().trimmed();
        const bool log = m_quantityLog->isChecked();
        const int at = indexOfRow(m_list->currentRow());
        if (at < 0 || (m_set.layers[at].quantityField == field && m_set.layers[at].quantityLog == log))
            return;
        editLayer([field, log](Layer &l) { l.setQuantity(field, log); });
    };
    connect(m_quantity, &QComboBox::activated, this, quantityEdited);
    connect(m_quantity->lineEdit(), &QLineEdit::editingFinished, this, quantityEdited);
    connect(m_quantityLog, &QCheckBox::toggled, this, quantityEdited);
    connect(m_composite, &QComboBox::activated, this, [this](int i) {
        if (m_syncing)
            return;
        const QString composite = m_composite->itemData(i).toString();
        editLayer([composite](Layer &l) { l.composite = composite; });
        syncEditor();
    });
    connect(m_opacity, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (!m_syncing)
            editLayer([v](Layer &l) { l.opacity = v; });
    });
    const auto markerEdited = [this]() {
        if (m_syncing)
            return;
        const double lo = m_markerMin->value();
        const double hi = std::max(lo, m_markerMax->value());
        editLayer([lo, hi](Layer &l) {
            QJsonObject marker = l.extra.value(u"marker"_s).toObject();
            marker.insert(u"min_px"_s, lo);
            marker.insert(u"max_px"_s, hi);
            l.extra.insert(u"marker"_s, marker);
        });
    };
    connect(m_markerOpacity, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        if (m_syncing)
            return;
        editLayer([v](Layer &l) {
            QJsonObject marker = l.extra.value(u"marker"_s).toObject();
            marker.insert(u"opacity"_s, v);
            l.extra.insert(u"marker"_s, marker);
        });
    });
    connect(m_markerMin, &QDoubleSpinBox::valueChanged, this, markerEdited);
    connect(m_markerMax, &QDoubleSpinBox::valueChanged, this, markerEdited);
    connect(m_saveLook, &QPushButton::clicked, this, [this]() { saveLook(); });
    connect(m_remeasure, &QPushButton::clicked, this, [this]() {
        m_set.remeasure();
        emit changed();
        scheduleSave();
    });
    connect(m_quality, &QComboBox::activated, this, [this]() { emit changed(); });
    connect(m_gamma, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        m_set.gamma = v;
        m_set.touch();
        m_sameView = true;
        emit changed();
        scheduleSave();
    });
    connect(m_saveStill, &QPushButton::clicked, this, &ParticleLayersPanel::saveStillRequested);
    connect(m_refine, &QPushButton::clicked, this, [this]() {
        refineOnce();
        emit refineRequested();
    });
    // The wheel scrolls the sidebar unless a control has the focus (the
    // application's ScrollWheelGuard). A control the mouse just used keeps the
    // focus, and the next scroll would edit it: let it go once the choice is made.
    for (QComboBox *combo : findChildren<QComboBox *>())
        connect(combo, &QComboBox::activated, combo, [combo]() { combo->clearFocus(); });
    for (QAbstractSpinBox *box : findChildren<QAbstractSpinBox *>())
        connect(box, &QAbstractSpinBox::editingFinished, box, [box]() { box->clearFocus(); });
    refreshIcons();
    syncEditor();
}

void ParticleLayersPanel::refreshIcons()
{
    // The spin boxes' arrows in the colour that shows on the theme's field: the
    // light sheet's arrows were not seen on this card.
    const QString arrows =
            u"QDoubleSpinBox::up-arrow { image: url(:/icons/chevron_up%1.svg);"
            u" width: 10px; height: 7px; }"
            u"QDoubleSpinBox::down-arrow { image: url(:/icons/chevron_down%1.svg);"
            u" width: 10px; height: 7px; }"_s
                    .arg(VisivoTheme::isDark() ? QString() : u"_light"_s);
    for (QAbstractSpinBox *box : findChildren<QAbstractSpinBox *>())
        if (box->styleSheet() != arrows)   // setting it again would re-polish for nothing
            box->setStyleSheet(arrows);

    const QColor glyph{ QString::fromLatin1(VisivoTheme::kOnSurfaceVariant()) };
    m_frontButton->setIcon(
            QIcon(VisivoTheme::renderThemeIcon(u":/icons/arrow_up.svg"_s, 14, &glyph,
                                               devicePixelRatioF())));
    m_backButton->setIcon(
            QIcon(VisivoTheme::renderThemeIcon(u":/icons/arrow_down.svg"_s, 14, &glyph,
                                               devicePixelRatioF())));
    m_frontButton->setIconSize(QSize(14, 14));
    m_backButton->setIconSize(QSize(14, 14));
}

void ParticleLayersPanel::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    // The theme was switched: the arrows take its colours.
    if (event->type() == QEvent::PaletteChange && m_frontButton && m_backButton)
        refreshIcons();
}

void ParticleLayersPanel::fillColourMaps()
{
    m_colourMap->clear();
    for (const QString &name : mapNames())
        m_colourMap->addItem(iconOf(name), name, name);
}

void ParticleLayersPanel::setBackend(const QString &url, const QString &token,
                                     const QString &sessionId)
{
    m_backendUrl = url;
    m_token = token;
    m_sessionId = sessionId;
}

void ParticleLayersPanel::setComponents(const QList<Component> &components, const QString &opened,
                                        const QStringList &suggestedQuantities)
{
    m_components = components;
    m_opened = opened;
    m_quantities = suggestedQuantities;
    m_quantity->clear();
    m_quantity->addItem(QString());
    m_quantity->addItems(m_quantities);
    // The components not in the picture yet.
    QMenu *menu = m_addButton->menu();
    menu->clear();
    for (const Component &c : std::as_const(m_components)) {
        if (!pl::sourceOfReference(c.reference).valid())
            continue;
        QString text = shown(c.name);
        if (c.rows >= 0)
            text += u"  (%L1 particles)"_s.arg(c.rows);
        QAction *action = menu->addAction(text);
        action->setData(c.reference);
        connect(action, &QAction::triggered, this, [this, c]() { addComponent(c); });
    }
    menu->addSeparator();
    QAction *all = menu->addAction(u"All components"_s);
    connect(all, &QAction::triggered, this, [this]() {
        for (const Component &c : std::as_const(m_components))
            if (pl::sourceOfReference(c.reference).valid()
                && m_set.indexOfReference(c.reference) < 0)
                addComponent(c);
    });
}

void ParticleLayersPanel::start()
{
    if (!m_set.layers.isEmpty())
        return;
    loadPresets();
    // The picture of an earlier session of this table, for the components it
    // still has.
    QSettings settings;
    const QString saved = settings.value(sessionSettingsKey()).toString();
    if (!saved.isEmpty()) {
        const pl::LayerSet kept =
                pl::LayerSet::fromSession(QJsonDocument::fromJson(saved.toUtf8()).object());
        m_set.gamma = kept.gamma;
        for (Layer l : kept.layers)
            for (const Component &c : std::as_const(m_components))
                if (c.reference == l.reference) {
                    l.rows = c.rows;
                    l.name = shown(c.name);
                    m_set.add(l);
                    break;
                }
    }
    if (m_set.layers.isEmpty())
        for (const Component &c : std::as_const(m_components))
            if (c.reference == m_opened) {
                addComponent(c);
                break;
            }
    {
        const QSignalBlocker block(m_gamma);
        m_gamma->setValue(m_set.gamma);
    }
    rebuildList(m_set.layers.isEmpty() ? -1 : static_cast<int>(m_set.layers.size()) - 1);
    emit listChanged();
    emit changed();
}

QString ParticleLayersPanel::sessionSettingsKey() const
{
    return u"layout_v2/particleLayers/%1"_s.arg(QString::fromLatin1(
            QCryptographicHash::hash(m_sessionKey.toUtf8(), QCryptographicHash::Sha1).toHex()));
}

QString ParticleLayersPanel::lookKey(const pl::Source &source) const
{
    return u"layout_v2/particleLooks/%1"_s.arg(
            source.gadgetType >= 0 ? u"gadget-%1"_s.arg(source.gadgetType)
                                   : u"family-"_s + source.family);
}

QJsonObject ParticleLayersPanel::savedLook(const pl::Source &source) const
{
    QSettings settings;
    return QJsonDocument::fromJson(settings.value(lookKey(source)).toString().toUtf8()).object();
}

void ParticleLayersPanel::saveLook()
{
    const int index = indexOfRow(m_list->currentRow());
    if (index < 0)
        return;
    const Layer &l = m_set.layers[index];
    // The look, not the measured windows: they belong to this snapshot and view.
    QJsonObject look = l.style();
    look.remove(u"range"_s);
    look.remove(u"quantity_range"_s);
    look.remove(u"visible"_s);
    QSettings settings;
    settings.setValue(lookKey(l.source), QString::fromUtf8(QJsonDocument(look).toJson(
                                                 QJsonDocument::Compact)));
    emit message(u"Look saved for %1: new pictures start from it."_s.arg(l.name.toLower()));
}

void ParticleLayersPanel::loadPresets()
{
    if (m_presetsAsked || m_backendUrl.isEmpty())
        return;
    m_presetsAsked = true;
    QUrl url(m_backendUrl);
    url.setPath(u"/v1/particle_layers/presets"_s);
    QNetworkRequest req(url);
    BackendClient::applySessionHeaders(req, m_backendUrl,
                                       BackendClient(m_backendUrl, m_token).token(), m_sessionId);
    QNetworkReply *reply = m_nam->get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply]() {
        reply->deleteLater();
        // A backend without the route leaves the built-in looks, which are the
        // same ones.
        if (reply->error() != QNetworkReply::NoError)
            return;
        m_presets = pl::parsePresets(QJsonDocument::fromJson(reply->readAll()).object());
        syncEditor();
    });
}

void ParticleLayersPanel::addComponent(const Component &component)
{
    const pl::Source source = pl::sourceOfReference(component.reference);
    QJsonObject look = savedLook(source);
    if (look.isEmpty()) {
        const int preset = pl::presetFor(m_presets, source);
        if (preset >= 0)
            look = m_presets[preset].layer;
    }
    Layer layer = pl::makeLayer(shown(component.name), component.reference, look);
    layer.rows = component.rows;
    QString why;
    if (!m_set.add(layer, &why)) {
        emit message(u"%1: %2."_s.arg(shown(component.name), why));
        return;
    }
    rebuildList(static_cast<int>(m_set.layers.size()) - 1);
    emit listChanged();
    emit changed();
    scheduleSave();
}

void ParticleLayersPanel::removeCurrent()
{
    const int index = indexOfRow(m_list->currentRow());
    if (index < 0)
        return;
    m_set.remove(index);
    rebuildList(std::min<int>(index, static_cast<int>(m_set.layers.size()) - 1));
    emit listChanged();
    emit changed();
    scheduleSave();
}

bool ParticleLayersPanel::removeReference(const QString &reference)
{
    const int index = m_set.indexOfReference(reference);
    if (index < 0)
        return false;
    m_set.remove(index);
    rebuildList(std::min<int>(index, static_cast<int>(m_set.layers.size()) - 1));
    emit listChanged();
    emit changed();
    scheduleSave();
    return true;
}

void ParticleLayersPanel::selectReference(const QString &reference)
{
    const int index = m_set.indexOfReference(reference);
    if (index >= 0)
        m_list->setCurrentRow(rowOf(index));
}

void ParticleLayersPanel::moveCurrent(int delta)
{
    const int index = indexOfRow(m_list->currentRow());
    if (index < 0 || !m_set.move(index, index + delta))
        return;
    rebuildList(index + delta);
    emit listChanged();
    emit changed();
    scheduleSave();
}

void ParticleLayersPanel::applyPreset(int presetIndex)
{
    if (presetIndex < 0 || presetIndex >= m_presets.size())
        return;
    const QJsonObject style = m_presets[presetIndex].layer;
    editLayer([style](Layer &l) {
        const bool visible = l.visible;
        l.applyStyle(style);
        l.visible = visible;   // a look is not a visibility
    });
    syncEditor();
    // Named while it stands; any other edit makes it Custom again (editLayer).
    const QSignalBlocker block(m_preset);
    m_preset->setCurrentIndex(std::max(0, m_preset->findData(presetIndex)));
}

void ParticleLayersPanel::editLayer(const std::function<void(Layer &)> &edit)
{
    const int index = indexOfRow(m_list->currentRow());
    if (index < 0)
        return;
    Layer &layer = m_set.layers[index];
    edit(layer);
    m_set.touch();
    {
        const QSignalBlocker block(m_preset);
        m_preset->setCurrentIndex(0);   // Custom
    }
    // The same view, restyled: the backend composes the maps it has.
    m_sameView = true;
    // The row's text and swatch follow: a colour map, a quantity.
    m_syncing = true;
    if (QListWidgetItem *item = m_list->item(rowOf(index))) {
        item->setText(layerText(layer));
        item->setIcon(iconOf(layer.colormap));
    }
    m_syncing = false;
    emit listChanged();
    emit changed();
    scheduleSave();
}

int ParticleLayersPanel::rowOf(int index) const
{
    return static_cast<int>(m_set.layers.size()) - 1 - index;
}

int ParticleLayersPanel::indexOfRow(int row) const
{
    const int index = static_cast<int>(m_set.layers.size()) - 1 - row;
    return row >= 0 && index >= 0 && index < m_set.layers.size() ? index : -1;
}

QString ParticleLayersPanel::layerText(const Layer &layer) const
{
    QString text = layer.name;
    if (layer.isMarkers())
        text += u" · markers by mass"_s;
    else if (!layer.quantityField.isEmpty())
        text += u" · "_s + layer.quantityField;
    if (layer.composite == QLatin1String("absorption") && !layer.isMarkers())
        text += u" · absorbs"_s;
    return text;
}

void ParticleLayersPanel::rebuildList(int select)
{
    m_syncing = true;
    m_list->clear();
    for (int row = 0; row < m_set.layers.size(); ++row) {
        const Layer &l = m_set.layers[indexOfRow(row)];
        auto *item = new QListWidgetItem(iconOf(l.colormap), layerText(l));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
        item->setCheckState(l.visible ? Qt::Checked : Qt::Unchecked);
        QString tip = l.name;
        if (l.rows >= 0)
            tip += u": %L1 particles"_s.arg(l.rows);
        item->setToolTip(tip);
        m_list->addItem(item);
    }
    if (select >= 0 && select < m_set.layers.size())
        m_list->setCurrentRow(rowOf(select));
    m_syncing = false;
    syncEditor();
}

void ParticleLayersPanel::currentChanged()
{
    if (!m_syncing)
        syncEditor();
}

void ParticleLayersPanel::syncEditor()
{
    const int index = indexOfRow(m_list->currentRow());
    const bool any = index >= 0;
    m_editor->setEnabled(any);
    m_removeButton->setEnabled(any);
    m_frontButton->setEnabled(any && index < m_set.layers.size() - 1);
    m_backButton->setEnabled(any && index > 0);
    m_refine->setEnabled(m_set.anyVisible());
    m_note->setText(noteText());
    if (!any)
        return;
    const Layer &l = m_set.layers[index];
    const QSignalBlocker b1(m_preset), b2(m_colourMap), b3(m_scale), b4(m_intensity),
            b5(m_quantity), b6(m_quantityLog), b7(m_composite), b8(m_opacity), b9(m_markerMin),
            b10(m_markerMax), b11(m_markerOpacity);
    const bool wasSyncing = std::exchange(m_syncing, true);

    // Presets meant for this component's type first, then the others.
    m_preset->clear();
    m_preset->addItem(u"Custom"_s, -1);
    for (int pass = 0; pass < 2; ++pass)
        for (int i = 0; i < m_presets.size(); ++i) {
            const bool mine = m_presets[i].gadgetType == l.source.gadgetType;
            if ((pass == 0) == mine)
                m_preset->addItem(m_presets[i].label, i);
        }
    m_preset->setCurrentIndex(0);

    fillColourMaps();
    if (l.colormap.isString()) {
        int at = m_colourMap->findData(l.colormap.toString());
        if (at < 0) {   // a map of the backend's that this list does not have
            m_colourMap->addItem(iconOf(l.colormap), l.colormap.toString(), l.colormap.toString());
            at = m_colourMap->count() - 1;
        }
        m_colourMap->setCurrentIndex(at);
    } else {
        m_colourMap->addItem(iconOf(l.colormap), u"Preset colours"_s, QVariant());
        m_colourMap->setCurrentIndex(m_colourMap->count() - 1);
    }
    m_scale->setCurrentIndex(std::max(0, m_scale->findData(l.scale)));
    m_intensity->setValue(l.intensity);
    m_quantity->setCurrentText(l.quantityField);
    m_quantityLog->setChecked(l.quantityLog);
    m_composite->setCurrentIndex(std::max(0, m_composite->findData(l.composite)));
    m_opacity->setValue(l.opacity);
    m_opacity->setEnabled(l.composite == QLatin1String("absorption"));
    const QJsonObject marker = l.extra.value(u"marker"_s).toObject();
    m_markerMin->setValue(marker.value(u"min_px"_s).toDouble(3.0));
    m_markerMax->setValue(marker.value(u"max_px"_s).toDouble(16.0));
    m_markerOpacity->setValue(marker.value(u"opacity"_s).toDouble(0.8));
    // Markers are sized by mass, not lit by density.
    m_lightRows->setVisible(!l.isMarkers());
    m_markerRow->setVisible(l.isMarkers());
    m_syncing = wasSyncing;
}

QString ParticleLayersPanel::noteText() const
{
    QString text;
    // The backend keeps this many components' particles prepared: more are
    // prepared again at every frame, which takes a minute for a snapshot.
    constexpr int kPrepared = 4;
    if (m_set.layers.size() > kPrepared)
        text += u"The backend keeps %1 components' particles ready; with more in the picture "
                u"every move prepares some again, which is slow for a large snapshot. Hide or "
                u"remove components you do not need. "_s.arg(kPrepared);
    if (m_lastMs >= 0)
        text += u"Last frame: %1 (%2 ms)."_s.arg(pl::samplingNote(m_lastFull, m_lastBudget))
                        .arg(m_lastMs);
    return text.trimmed();
}

QJsonObject ParticleLayersPanel::previewRequest(bool settled)
{
    const bool atRestWhole = m_quality->currentData().toBool();
    if (m_set.layers.isEmpty())
        return {};
    bool full = settled && (atRestWhole || m_refineOnce);
    // A look edited: asked as the last frame was, so the maps the backend kept of
    // that view are composed again instead of drawn again.
    if (settled && m_sameView && !m_refineOnce && m_lastMs >= 0)
        full = m_lastFull;
    m_sameView = false;
    if (full)
        m_refineOnce = false;
    m_requestFull = full;
    m_requestRevision = m_set.revision;
    m_lastBudget = m_set.draftBudget();
    return m_set.request(m_datasetId, full);
}

QJsonObject ParticleLayersPanel::stillRequest() const
{
    if (m_set.layers.isEmpty())
        return {};
    return m_set.stillRequest(m_datasetId);
}

void ParticleLayersPanel::takePreviewFrame(const QByteArray &windows, qint64 renderMs)
{
    const QJsonArray array = QJsonDocument::fromJson(windows).array();
    if (m_set.takeWindows(array, !m_requestFull, m_requestRevision))
        scheduleSave();
    m_lastMs = renderMs;
    m_lastFull = m_requestFull;
    m_note->setText(noteText());
}

void ParticleLayersPanel::scheduleSave()
{
    m_saveTimer->start();
}

void ParticleLayersPanel::saveSession() const
{
    if (m_sessionKey.isEmpty())
        return;
    QSettings settings;
    if (m_set.layers.isEmpty())
        settings.remove(sessionSettingsKey());
    else
        settings.setValue(sessionSettingsKey(),
                          QString::fromUtf8(QJsonDocument(m_set.toSession())
                                                    .toJson(QJsonDocument::Compact)));
}
