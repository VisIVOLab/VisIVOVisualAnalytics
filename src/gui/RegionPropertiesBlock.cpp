#include "RegionPropertiesBlock.h"

#include "RegionStyleEditor.h"

#include "app/BackendClient.h"

#include <QAbstractItemDelegate>
#include <QAbstractItemView>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QVBoxLayout>
#include <QtConcurrentRun>

using namespace Qt::StringLiterals;
using namespace visivo::regions;

RegionPropertiesBlock::RegionPropertiesBlock(const Backend &backend, QWidget *parent)
    : ToolParamBlock(parent), m_backend(backend)
{
    setWindowTitle(u"Region Properties"_s);
    // As a tool window (a window without an Inspector) the X deletes it, as the
    // dialog it was did; in the Inspector nothing ever closes it.
    setAttribute(Qt::WA_DeleteOnClose);

    // The same "label | field" form as ToolParamBlock's rows, in a host of its
    // own so rows can be hidden for the multi-selection form.
    const auto makeForm = [](QWidget *host) {
        auto *form = new QFormLayout(host);
        form->setContentsMargins(0, 0, 0, 0);
        form->setHorizontalSpacing(8);
        form->setVerticalSpacing(4);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        return form;
    };
    m_headHost = new QWidget(this);
    m_head = makeForm(m_headHost);
    m_name = new QLineEdit(m_headHost);
    m_shapeLabel = new QLabel(m_headHost);
    m_frame = new QComboBox(m_headHost);
    m_frame->setToolTip(u"The frame the numbers below are read and typed in. Positions are "
                        u"converted with the dataset's WCS by the backend."_s);
    for (QWidget *field : { static_cast<QWidget *>(m_name), static_cast<QWidget *>(m_shapeLabel),
                            static_cast<QWidget *>(m_frame) })
        field->setSizePolicy(QSizePolicy::Expanding, field->sizePolicy().verticalPolicy());
    m_head->addRow(u"Name"_s, m_name);
    m_head->addRow(u"Shape"_s, m_shapeLabel);
    m_head->addRow(u"Frame"_s, m_frame);
    // What the mark does (#883): it has no field of its own (it is set from the
    // region's right-click menu), so the editor says so when it is on.
    m_backgroundNote = new QLabel(
            u"Background region: Analyse subtracts the mean of the nearest background region "
            u"from a region's flux and takes its scatter as the noise; Estimate Noise reads "
            u"it too. Drawn dashed, tagged \"bg\". Untick Background Region in its "
            u"right-click menu to make it a source again."_s, m_headHost);
    m_backgroundNote->setWordWrap(true);
    m_backgroundNote->hide();
    m_head->addRow(m_backgroundNote);
    addSection(u"Region"_s);
    addWidget(m_headHost);

    m_fieldsHost = new QWidget(this);
    m_fieldsForm = makeForm(m_fieldsHost);
    addWidget(m_fieldsHost);

    // The style (#583): one region's, or a selection's with a tick per field.
    m_style = new RegionStyleEditor(false, this);
    m_multiStyle = new RegionStyleEditor(true, this);
    addSection(u"Style"_s);
    addWidget(m_style);
    addWidget(m_multiStyle);
    m_multiStyle->hide();
    connect(m_style, &RegionStyleEditor::edited, this, [this]() { m_styleEdited = true; });
    // Enter in the style's number boxes applies too (the default button's job).
    for (RegionStyleEditor *editor : { m_style, m_multiStyle })
        for (QLineEdit *edit : editor->findChildren<QLineEdit *>())
            connect(edit, &QLineEdit::returnPressed, this, &RegionPropertiesBlock::applyOnEnter);

    m_applyButton = addButton(u"Apply"_s, /*primary=*/true);
    QPushButton *close = addButton(u"Close"_s);
    connect(m_applyButton, &QPushButton::clicked, this, &RegionPropertiesBlock::apply);
    connect(close, &QPushButton::clicked, this, &RegionPropertiesBlock::closeRequested);
    connect(m_name, &QLineEdit::textEdited, this, &RegionPropertiesBlock::markEdited);
    // Enter applies, as the default button of the dialog did.
    connect(m_name, &QLineEdit::returnPressed, this, &RegionPropertiesBlock::applyOnEnter);

    // A drag on screen sends a region per mouse move; only the last one needs
    // converting.
    m_refreshTimer = new QTimer(this);
    m_refreshTimer->setSingleShot(true);
    m_refreshTimer->setInterval(60);
    connect(m_refreshTimer, &QTimer::timeout, this, &RegionPropertiesBlock::showInCurrentFrame);

    connect(m_frame, &QComboBox::currentIndexChanged, this, [this]() {
        if (m_filling)
            return;
        // A new frame shows the region as it is; half-typed numbers in the old
        // frame would not mean anything in this one.
        m_dirty = false;
        rebuildFields();
        showInCurrentFrame();
    });

    populateFrames(false);
    if (m_backend.datasetId.isEmpty()) {
        m_framesKnown = true;
        report(u"No dataset on the backend: positions in image pixels only."_s, false);
    } else {
        report(u"Reading the dataset's coordinate frame…"_s, false);
        // An empty conversion only reports the dataset's sky frame.
        convert({}, u"image"_s, {}, [this](const BackendRegionConvertResult &r) {
            m_framesKnown = true;
            if (!r.valid) {
                report(u"Positions in image pixels only (%1)."_s.arg(r.error), true);
                return;
            }
            populateFrames(!r.nativeFrame.isEmpty());
            if (r.nativeFrame.isEmpty())
                report(u"The dataset has no celestial WCS: positions in image pixels only."_s, false);
            else
                report(QString(), false);
            // Numbers typed in pixels while the frame was being read stay: the
            // frame changes only when nothing is being edited.
            if (m_dirty)
                return;
            if (m_preferredFrame.isEmpty() && !r.nativeFrame.isEmpty())
                m_preferredFrame = r.nativeFrame;
            const int i = m_frame->findData(static_cast<int>(frameChoiceFor(m_preferredFrame)));
            if (i >= 0) {
                const QSignalBlocker block(m_frame);
                m_frame->setCurrentIndex(i);
            }
            rebuildFields();
            showInCurrentFrame();
        });
    }
}

void RegionPropertiesBlock::convert(const QJsonArray &regions, const QString &toFrame,
                                     const QString &unit, Done done)
{
    QPointer<RegionPropertiesBlock> self(this);
    auto *watcher = new QFutureWatcher<BackendRegionConvertResult>(this);
    connect(watcher, &QFutureWatcher<BackendRegionConvertResult>::finished, this,
            [self, watcher, done]() {
                const BackendRegionConvertResult r = watcher->result();
                watcher->deleteLater();
                if (self)
                    done(r);
            });
    const Backend b = m_backend;
    watcher->setFuture(QtConcurrent::run([b, regions, toFrame, unit]() {
        BackendClient client(b.url, b.token);
        client.setSessionId(b.sessionId);
        return client.convertRegions(regions, toFrame, b.datasetId, /*origin=*/0, unit);
    }));
}

void RegionPropertiesBlock::populateFrames(bool hasCelestialWcs)
{
    const QSignalBlocker block(m_frame);
    const int was = m_frame->currentData().isValid() ? m_frame->currentData().toInt()
                                                     : static_cast<int>(FrameChoice::Pixels);
    m_frame->clear();
    for (FrameChoice c : availableFrames(hasCelestialWcs))
        m_frame->addItem(frameInfo(c).label, static_cast<int>(c));
    const int keep = m_frame->findData(was);
    m_frame->setCurrentIndex(keep >= 0 ? keep : 0);
}

FrameChoice RegionPropertiesBlock::currentFrame() const
{
    return m_frame->currentData().isValid() ? static_cast<FrameChoice>(m_frame->currentData().toInt())
                                            : FrameChoice::Pixels;
}

void RegionPropertiesBlock::showRegion(const Region &region)
{
    if (isMultiple()) {
        m_multiIds.clear();
        m_region = Region();   // a different "region": nothing is kept
        updateMode();
    }
    setRegion(region);
}

void RegionPropertiesBlock::setRegions(const std::vector<Region> &regions)
{
    m_multiIds.clear();
    for (const Region &r : regions)
        m_multiIds.push_back(r.id);
    m_region = Region();
    m_dirty = false;
    m_styleEdited = false;
    m_multiStyle->setStyle(regions.empty() ? RegionStyle() : styleOf(regions.front()));
    setWindowTitle(u"Region Properties: %1 regions"_s.arg(regions.size()));
    report(u"Tick what to change; the other fields stay as each region has them."_s, false);
    updateMode();
}

void RegionPropertiesBlock::updateMode()
{
    const bool multi = isMultiple();
    for (QWidget *w : { static_cast<QWidget *>(m_name), static_cast<QWidget *>(m_shapeLabel),
                        static_cast<QWidget *>(m_frame) })
        m_head->setRowVisible(w, !multi);
    m_fieldsHost->setVisible(!multi);
    if (multi)
        m_backgroundNote->hide();
    m_style->setVisible(!multi);
    m_multiStyle->setVisible(multi);
}

void RegionPropertiesBlock::setRegion(const Region &region)
{
    if (isMultiple())
        return;
    const bool other = region.id != m_region.id;
    m_region = region;
    m_backgroundNote->setVisible(isBackground(region));
    setWindowTitle(u"Region Properties: %1"_s.arg(region.name));
    if (other || !m_styleEdited) {
        m_styleEdited = false;
        m_style->setStyle(styleOf(region));
    }
    if (other) {
        m_dirty = false;
        if (!region.sourceFrame.isEmpty() && region.sourceFrame != u"image"_s)
            m_preferredFrame = region.sourceFrame;
        {
            const QSignalBlocker block(m_name);
            m_name->setText(region.name);
        }
        m_shapeLabel->setText(shapeLabel(region.shape));
        // Open in the frame the region was typed or read in, when offered.
        if (m_framesKnown && !m_preferredFrame.isEmpty()) {
            const int i = m_frame->findData(static_cast<int>(frameChoiceFor(m_preferredFrame)));
            if (i >= 0) {
                const QSignalBlocker block(m_frame);
                m_frame->setCurrentIndex(i);
            }
        }
        rebuildFields();
        showInCurrentFrame();
        return;
    }
    if (!m_dirty)
        scheduleRefresh();
}

bool RegionPropertiesBlock::follow(const RegionList &regions)
{
    if (isMultiple())
        return true;
    if (const Region *sel = regions.selected())
        setRegion(*sel);
    else if (const Region *shown = regions.find(m_region.id))
        setRegion(*shown);
    else
        return false;
    return true;
}

void RegionPropertiesBlock::scheduleRefresh()
{
    m_refreshTimer->start();
}

void RegionPropertiesBlock::rebuildFields()
{
    while (m_fieldsForm->rowCount() > 0)
        m_fieldsForm->removeRow(0);
    m_lon = m_lat = nullptr;
    m_vertices = nullptr;
    m_angle = nullptr;
    m_sizes.clear();
    m_fieldsShape = static_cast<int>(m_region.shape);

    const FrameChoice frame = currentFrame();
    const bool sky = isSky(frame);
    const bool equatorial = frame != FrameChoice::GalacticDegrees;
    const QString lonName = !sky ? u"X"_s : equatorial ? u"RA"_s : u"l"_s;
    const QString latName = !sky ? u"Y"_s : equatorial ? u"Dec"_s : u"b"_s;
    const QString hint = !sky ? u"pixels, the first pixel is 1"_s
                       : frameInfo(frame).sexagesimal
                               ? (equatorial ? u"hh:mm:ss.s and ±dd:mm:ss, or degrees"_s
                                             : u"dd:mm:ss or degrees"_s)
                               : u"degrees"_s;

    if (isPointList(m_region.shape)) {
        m_vertices = new QTableWidget(0, 2, m_fieldsHost);
        m_vertices->setHorizontalHeaderLabels({ lonName, latName });
        m_vertices->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        m_vertices->setToolTip(u"Vertices (%1). Edit a cell, or add and remove rows."_s.arg(hint));
        m_vertices->setMinimumHeight(140);
        // A row as tall as the cell editor the theme gives a line edit: a shorter
        // row clips what is typed (#883).
        // The theme pads a table item by 6 px above and below, and an editor is given
        // the item's rect less that padding: the editor was 12 px shorter than the line
        // edit it is, and clipped the digits. No vertical padding here.
        m_vertices->setStyleSheet(u"QTableView::item { padding: 0px 4px; }"_s);
        {
            const QLineEdit sample(m_fieldsHost);
            const int rowHeight = sample.sizeHint().height() + 2;
            m_vertices->verticalHeader()->setMinimumSectionSize(rowHeight);
            m_vertices->verticalHeader()->setDefaultSectionSize(rowHeight);
        }
        connect(m_vertices, &QTableWidget::itemChanged, this, [this]() {
            if (!m_filling)
                markEdited();
        });
        auto *rowButtons = new QWidget(m_fieldsHost);
        auto *rb = new QHBoxLayout(rowButtons);
        rb->setContentsMargins(0, 0, 0, 0);
        auto *add = new QPushButton(u"Add vertex"_s, rowButtons);
        auto *remove = new QPushButton(u"Remove vertex"_s, rowButtons);
        rb->addWidget(add);
        rb->addWidget(remove);
        rb->addStretch(1);
        connect(add, &QPushButton::clicked, this, [this]() {
            // After the selected row, or the last one; at the middle of the edge
            // that follows it, so no two vertices sit on the same point.
            const int after = m_vertices->currentRow() >= 0 ? m_vertices->currentRow()
                                                            : m_vertices->rowCount() - 1;
            std::vector<std::array<QString, 2>> rows;
            for (int i = 0; i < m_vertices->rowCount(); ++i) {
                const auto *x = m_vertices->item(i, 0);
                const auto *y = m_vertices->item(i, 1);
                rows.push_back({ x ? x->text() : QString(), y ? y->text() : QString() });
            }
            const auto vertex = insertedVertex(rows, after, m_region.shape != Shape::Line, currentFrame());
            {
                const QSignalBlocker block(m_vertices);   // one edit, not one per cell
                m_vertices->insertRow(after + 1);
                for (int c = 0; c < 2; ++c)
                    m_vertices->setItem(after + 1, c, new QTableWidgetItem(vertex[std::size_t(c)]));
            }
            m_vertices->setCurrentCell(after + 1, 0);   // listeners see the new selection
            markEdited();
        });
        connect(remove, &QPushButton::clicked, this, [this]() {
            if (m_vertices->rowCount() <= minVertices(m_region.shape)) {
                report(m_region.shape == Shape::Line ? u"A line keeps at least two vertices."_s
                                                        : u"A polygon keeps at least three vertices."_s,
                          true);
                return;
            }
            m_vertices->removeRow(m_vertices->currentRow() >= 0 ? m_vertices->currentRow()
                                                                : m_vertices->rowCount() - 1);
            markEdited();
        });
        // Enter in a cell commits it and closes the editor with SubmitModelCache
        // (a click elsewhere or Tab closes it another way): that is an Apply.
        connect(m_vertices->itemDelegate(), &QAbstractItemDelegate::closeEditor, this,
                [this](QWidget *, QAbstractItemDelegate::EndEditHint hint) {
                    if (hint == QAbstractItemDelegate::SubmitModelCache)
                        applyOnEnter();
                });
        // The table takes the whole row, under its caption: beside a label it
        // would be too narrow for a sexagesimal position, which it elided.
        m_fieldsForm->addRow(new QLabel(u"Vertices"_s, m_fieldsHost));
        m_fieldsForm->addRow(m_vertices);
        m_fieldsForm->addRow(rowButtons);
    } else {
        m_lon = new QLineEdit(m_fieldsHost);
        m_lat = new QLineEdit(m_fieldsHost);
        for (QLineEdit *e : { m_lon, m_lat }) {
            e->setToolTip(hint);
            // A sexagesimal position must fit whole (fitControls sizes it).
            e->setProperty(kNumberSample, u"-00:00:00.0000"_s);
            connect(e, &QLineEdit::textEdited, this, &RegionPropertiesBlock::markEdited);
            connect(e, &QLineEdit::returnPressed, this, &RegionPropertiesBlock::applyOnEnter);
        }
        m_fieldsForm->addRow(u"Centre %1"_s.arg(lonName), m_lon);
        m_fieldsForm->addRow(u"Centre %1"_s.arg(latName), m_lat);
    }

    const QString unit = sky ? u" arcsec"_s : u" px"_s;
    for (const QString &label : sizeLabels(m_region.shape)) {
        auto *spin = new QDoubleSpinBox(m_fieldsHost);
        spin->setRange(0.0, 1e9);
        spin->setDecimals(3);
        spin->setSuffix(unit);
        spin->setKeyboardTracking(false);
        connect(spin, &QDoubleSpinBox::valueChanged, this, [this]() {
            if (!m_filling)
                markEdited();
        });
        connect(spin->findChild<QLineEdit *>(), &QLineEdit::returnPressed, this,
                &RegionPropertiesBlock::applyOnEnter);
        m_fieldsForm->addRow(label, spin);
        m_sizes.push_back(spin);
    }
    if (hasAngle(m_region.shape)) {
        m_angle = new QDoubleSpinBox(m_fieldsHost);
        m_angle->setRange(-360.0, 360.0);
        m_angle->setDecimals(3);
        m_angle->setSuffix(u"°"_s);
        m_angle->setKeyboardTracking(false);
        m_angle->setToolTip(sky ? u"Counter-clockwise from the longitude axis, as ds9 writes it."_s
                                : u"Counter-clockwise from the pixel x axis."_s);
        connect(m_angle, &QDoubleSpinBox::valueChanged, this, [this]() {
            if (!m_filling)
                markEdited();
        });
        connect(m_angle->findChild<QLineEdit *>(), &QLineEdit::returnPressed, this,
                &RegionPropertiesBlock::applyOnEnter);
        m_fieldsForm->addRow(u"Angle"_s, m_angle);
    }
    // The fields are new: size them to what they show, as the block does when
    // it is shown (it is already on screen here).
    fitControls();
}

void RegionPropertiesBlock::showEvent(QShowEvent *event)
{
    ToolParamBlock::showEvent(event);
    // Shown again after another tool had the Inspector: catch up with the
    // region as it is now, unless the user left numbers half typed.
    if (m_stale && !m_dirty)
        showInCurrentFrame();
}

void RegionPropertiesBlock::applyOnEnter()
{
    // After the field's own editingFinished, which is where a spin box commits
    // what was typed: Apply reads the numbers, so they must be committed first.
    // One Apply however many signals the key press raised.
    if (m_enterQueued)
        return;
    m_enterQueued = true;
    QTimer::singleShot(0, this, [this]() {
        m_enterQueued = false;
        apply();
    });
}

void RegionPropertiesBlock::showInCurrentFrame()
{
    if (m_region.id <= 0)
        return;
    // A block parked behind another tool's (or in a closed dock) is not looked
    // at: converting every region that moves on screen for nobody would cost the
    // backend a request per move. showEvent() catches up.
    if (!isVisible()) {
        m_stale = true;
        return;
    }
    m_stale = false;
    if (m_fieldsShape != static_cast<int>(m_region.shape))
        rebuildFields();
    const FrameChoice frame = currentFrame();
    if (!isSky(frame)) {
        fillFields(fieldsFromCanonical(toCanonical(m_region, 1.0), frame));
        return;
    }
    const int generation = ++m_showGeneration;
    const int shownId = m_region.id;
    convert(QJsonArray{ toCanonical(m_region, 0.0) }, frameInfo(frame).backendFrame, u"arcsec"_s,
            [this, generation, frame, shownId](const BackendRegionConvertResult &r) {
                // Only the latest request, for the region and frame still shown,
                // and never over numbers the user is typing.
                if (generation != m_showGeneration || shownId != m_region.id
                    || frame != currentFrame() || m_dirty)
                    return;
                if (!r.valid || r.regions.isEmpty()) {
                    report(u"Cannot show the region in this frame: %1"_s.arg(r.error), true);
                    return;
                }
                fillFields(fieldsFromCanonical(r.regions.first().toObject(), frame));
            });
}

void RegionPropertiesBlock::fillFields(const RegionFields &f)
{
    m_filling = true;
    if (m_lon && m_lat) {
        m_lon->setText(f.center[0]);
        m_lat->setText(f.center[1]);
    }
    if (m_vertices) {
        m_vertices->setRowCount(static_cast<int>(f.vertices.size()));
        for (int i = 0; i < static_cast<int>(f.vertices.size()); ++i) {
            for (int c = 0; c < 2; ++c)
                m_vertices->setItem(i, c, new QTableWidgetItem(f.vertices[static_cast<std::size_t>(i)][static_cast<std::size_t>(c)]));
        }
    }
    for (std::size_t i = 0; i < m_sizes.size() && i < f.sizes.size(); ++i)
        m_sizes[i]->setValue(f.sizes[i]);
    if (m_angle)
        m_angle->setValue(f.angleDeg);
    m_filling = false;
    // A good conversion clears the error of an earlier one; "Applied." stays.
    if (m_statusError)
        report(QString(), false);
}

RegionFields RegionPropertiesBlock::readFields() const
{
    RegionFields f;
    f.shape = m_region.shape;
    if (m_lon && m_lat)
        f.center = { m_lon->text(), m_lat->text() };
    if (m_vertices) {
        for (int i = 0; i < m_vertices->rowCount(); ++i) {
            const auto *x = m_vertices->item(i, 0);
            const auto *y = m_vertices->item(i, 1);
            f.vertices.push_back({ x ? x->text() : QString(), y ? y->text() : QString() });
        }
    }
    for (const QDoubleSpinBox *s : m_sizes)
        f.sizes.push_back(s->value());
    if (m_angle)
        f.angleDeg = m_angle->value();
    return f;
}

void RegionPropertiesBlock::markEdited()
{
    m_dirty = true;
    m_refreshTimer->stop();
}

void RegionPropertiesBlock::report(const QString &text, bool error)
{
    m_statusError = error;
    setStatus(text, error);
}

void RegionPropertiesBlock::apply()
{
    if (isMultiple()) {
        const StyleChange change = m_multiStyle->changes();
        if (change.empty()) {
            report(u"Nothing ticked: nothing to change."_s, true);
            return;
        }
        emit stylesEdited(m_multiIds, change);
        report(u"Applied."_s, false);
        return;
    }
    if (m_region.id <= 0)
        return;
    // Spin boxes commit a typed value on focus loss; Apply must not race that.
    // Before the check below: committing is what marks the numbers edited.
    for (QDoubleSpinBox *s : m_sizes)
        s->interpretText();
    if (m_angle)
        m_angle->interpretText();
    // Only the style changed: the numbers are not read back (a sky frame would
    // send them through the backend and round them for nothing).
    if (!m_dirty) {
        finishApply(m_region);
        return;
    }
    const FrameChoice frame = currentFrame();
    QJsonObject typed;
    QString why;
    if (!canonicalFromFields(readFields(), frame, &typed, &why)) {
        report(why, true);
        return;
    }
    if (!isSky(frame)) {
        Region edited;
        if (!fromCanonical(typed, 1.0, &edited, &why)) {
            report(why, true);
            return;
        }
        edited.sourceFrame = u"image"_s;
        edited.sourceUnit = u"pix"_s;
        finishApply(edited);
        return;
    }
    const int generation = ++m_applyGeneration;
    const int editedId = m_region.id;
    m_applyButton->setEnabled(false);
    report(u"Converting with the dataset's WCS…"_s, false);
    const QString frameName = frameInfo(frame).backendFrame;
    convert(QJsonArray{ typed }, u"image"_s, {},
            [this, generation, editedId, frameName](const BackendRegionConvertResult &r) {
                if (generation != m_applyGeneration)
                    return;
                m_applyButton->setEnabled(true);
                if (editedId != m_region.id)
                    return;   // another region was selected meanwhile
                Region edited;
                QString why;
                if (!r.valid || r.regions.isEmpty()) {
                    report(u"Not applied: %1"_s.arg(r.error), true);
                    return;
                }
                if (!fromCanonical(r.regions.first().toObject(), 0.0, &edited, &why)) {
                    report(u"Not applied: %1"_s.arg(why), true);
                    return;
                }
                edited.sourceFrame = frameName;
                edited.sourceUnit = u"arcsec"_s;
                finishApply(edited);
            });
}

void RegionPropertiesBlock::finishApply(Region edited)
{
    edited.id = m_region.id;
    applyStyle(edited, m_style->style());
    m_styleEdited = false;
    // What the numbers do not set: the file's properties, a text's string,
    // the line of the file it came from.
    edited.props = m_region.props;
    edited.text = m_region.text;
    edited.sourceLine = m_region.sourceLine;
    edited.batch = m_region.batch;
    edited.name = m_name->text().trimmed().isEmpty() ? m_region.name : m_name->text().trimmed();
    if (edited.name != m_region.name) {
        // The name is what is drawn: a text region's string, or the label a
        // region file gave (`text={…}`), which an export writes back.
        if (edited.shape == Shape::Text)
            edited.text = edited.name;
        if (edited.props.contains(u"text"_s))
            edited.props[u"text"_s] = edited.name;
    }
    m_dirty = false;
    report(u"Applied."_s, false);
    emit regionEdited(edited);
}
