#include "IsoLevelsPanel.h"

#include "ColourSheet.h"
#include <QComboBox>
#include <QDoubleValidator>
#include <QDoubleSpinBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>

#include <algorithm>

using namespace visivo::isolevels;

namespace {
constexpr int kValueColumn = 0;
constexpr int kColourColumn = 1;
constexpr int kOpacityColumn = 2;

QString swatchStyle(const QColor &c)
{
    return QStringLiteral("QPushButton { background-color: %1; border: 1px solid #888; "
                          "min-width: 28px; }")
            .arg(c.name());
}
}

IsoLevelsPanel::IsoLevelsPanel(const Setup &setup, QWidget *parent)
    : ToolParamBlock(parent)
    , m_setup(setup)
    , m_levels(setup.current)
{
    addNote(tr("Surfaces at several levels of the field, nested: the highest level is the "
               "innermost. Give a count between two values, or type the levels."));

    addSection(tr("Levels"));
    m_count = new QSpinBox;
    m_count->setRange(1, kMaxLevels);
    m_count->setValue(m_levels.isEmpty() ? 3 : static_cast<int>(m_levels.size()));
    m_count->setToolTip(tr("How many surfaces (at most %1).").arg(kMaxLevels));
    addRow(tr("Count"), m_count);
    m_min = new QLineEdit(QString::number(m_levels.isEmpty() ? setup.range.min
                                                              : m_levels.first().value, 'g', 6));
    m_max = new QLineEdit(QString::number(m_levels.isEmpty() ? setup.range.max
                                                              : m_levels.last().value, 'g', 6));
    for (auto *e : { m_min.data(), m_max.data() })
        e->setValidator(new QDoubleValidator(e));
    addRow(unitLabel(tr("From → to")), rangeRow(m_min, m_max));
    m_spacing = new QComboBox;
    m_spacing->addItem(tr("Linear"), static_cast<int>(Spacing::Linear));
    m_spacing->addItem(tr("Log"), static_cast<int>(Spacing::Log));
    m_spacing->setCurrentIndex(setup.range.spacing == Spacing::Log ? 1 : 0);
    m_spacing->setToolTip(tr("Evenly spaced in the values, or in their logarithm (a field over "
                             "many decades, such as a simulation's density)."));
    addRow(tr("Spacing"), m_spacing);
    auto *generateButton = new QPushButton(tr("Generate"));
    generateButton->setAutoDefault(false);
    addRow({}, generateButton);

    m_list = new QLineEdit;
    m_list->setPlaceholderText(tr("0.01, 0.1, 1"));
    addRow(tr("List"), m_list);
    auto *useList = new QPushButton(tr("Use list"));
    useList->setAutoDefault(false);
    addRow({}, useList);

    addSection(tr("Opacity"));
    m_ramp = new QComboBox;
    m_ramp->addItem(tr("Increasing"), static_cast<int>(Ramp::Increasing));
    m_ramp->addItem(tr("Decreasing"), static_cast<int>(Ramp::Decreasing));
    m_ramp->addItem(tr("Constant"), static_cast<int>(Ramp::Constant));
    m_ramp->setCurrentIndex(m_ramp->findData(static_cast<int>(setup.ramp)));
    m_ramp->setToolTip(tr("How the opacity runs from the lowest level to the highest. "
                          "Increasing: the inner surface is the most opaque (an emission peak); "
                          "Decreasing: the outer one is (a density or pressure shell); "
                          "Constant: all the same. Opacities you typed are kept."));
    addRow(tr("Ramp"), m_ramp);
    const OpacityRange range = sanitised(setup.opacityRange);
    const auto opacitySpin = [](double value) {
        auto *spin = new QDoubleSpinBox;
        spin->setRange(kMinOpacity, 1.0);
        spin->setSingleStep(0.05);
        spin->setDecimals(2);
        spin->setValue(value);
        return spin;
    };
    m_opacityLow = opacitySpin(range.low);
    m_opacityHigh = opacitySpin(range.high);
    m_opacityLow->setToolTip(tr("The opacity at the faint end of the ramp."));
    m_opacityHigh->setToolTip(tr("The opacity at the strong end of the ramp (the only one "
                                 "for a constant ramp)."));
    addRow(tr("From → to"), rangeRow(m_opacityLow, m_opacityHigh));
    m_opacityLow->setEnabled(setup.ramp != Ramp::Constant);

    addSection(tr("Surfaces"));
    m_table = new QTableWidget(0, 3);
    m_table->setHorizontalHeaderLabels(
            // The unit under the word: one line would be wider than the whole
            // column of values and push the Opacity column out of the table.
            { setup.unit.isEmpty() ? tr("Level") : tr("Level\n(%1)").arg(setup.unit), tr("Colour"),
              tr("Opacity") });
    m_table->verticalHeader()->hide();
    m_table->setSelectionMode(QAbstractItemView::NoSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setMinimumHeight(180);
    // Columns follow their contents (the level's figures, the colour swatch); the
    // rows are sized from the spin box in fillTable(). The last column takes what
    // the first two leave and no more: all three at their contents were 40 px wider
    // than the Inspector, which ran the Opacity column out of the table.
    m_table->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(kOpacityColumn, QHeaderView::Stretch);
    // A section is never narrower than the header's minimum, nor (stretched) than
    // its default: 100 px each, more than is left of the table for this one.
    m_table->horizontalHeader()->setMinimumSectionSize(40);
    m_table->horizontalHeader()->setDefaultSectionSize(40);
    m_table->verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
    // The theme pads a cell 8 px each side; here that is 16 px of the 244 the table
    // has, taken from the Opacity column's spin box, whose arrows were cut at the
    // right edge. Four each side still keeps the figures off the borders.
    m_table->setStyleSheet(QStringLiteral("QTableView::item { padding: 6px 4px; }"));
    addWidget(m_table);

    QPushButton *apply = addButton(tr("Apply"), /*primary=*/true);
    QPushButton *single = addButton(tr("One surface"));
    single->setToolTip(tr("Go back to the single surface at the threshold."));

    connect(generateButton, &QPushButton::clicked, this, &IsoLevelsPanel::generate);
    connect(m_min, &QLineEdit::returnPressed, this, &IsoLevelsPanel::generate);
    connect(m_max, &QLineEdit::returnPressed, this, &IsoLevelsPanel::generate);
    connect(useList, &QPushButton::clicked, this, &IsoLevelsPanel::useTypedList);
    connect(m_list, &QLineEdit::returnPressed, this, &IsoLevelsPanel::useTypedList);
    connect(apply, &QPushButton::clicked, this, [this]() {
        if (m_levels.isEmpty()) {
            setStatus(tr("Generate or type the levels first."), true);
            return;
        }
        emit applied(m_levels);
    });
    connect(single, &QPushButton::clicked, this, [this]() {
        m_levels.clear();
        fillTable();
        emit singleSurfaceRequested();
    });
    connect(m_ramp, &QComboBox::currentIndexChanged, this, &IsoLevelsPanel::rampEdited);
    connect(m_opacityLow, &QDoubleSpinBox::valueChanged, this, &IsoLevelsPanel::rampEdited);
    connect(m_opacityHigh, &QDoubleSpinBox::valueChanged, this, &IsoLevelsPanel::rampEdited);

    if (m_levels.isEmpty())
        generate();
    else
        fillTable();
}

QString IsoLevelsPanel::unitLabel(const QString &label) const
{
    return m_setup.unit.isEmpty() ? label : tr("%1 (%2)").arg(label, m_setup.unit);
}

OpacityRange IsoLevelsPanel::opacityRange() const
{
    return sanitised({ m_opacityLow->value(), m_opacityHigh->value() });
}

void IsoLevelsPanel::adopt(const QVector<double> &values)
{
    const auto ramp = static_cast<Ramp>(m_ramp->currentData().toInt());
    m_levels = keepEdits(makeLevels(values, m_setup.colourAt, ramp, opacityRange()), m_levels);
    fillTable();
}

void IsoLevelsPanel::rampEdited()
{
    const auto ramp = static_cast<Ramp>(m_ramp->currentData().toInt());
    m_opacityLow->setEnabled(ramp != Ramp::Constant);
    emit rampChanged(ramp, opacityRange());
    if (m_levels.isEmpty())
        return;
    // Only the opacities not typed by hand follow the ramp.
    m_levels = applyRamp(m_levels, ramp, opacityRange());
    fillTable();
}

void IsoLevelsPanel::generate()
{
    QString error;
    const auto spacing = static_cast<Spacing>(m_spacing->currentData().toInt());
    const QVector<double> values =
            spaced(m_count->value(), QLocale::c().toDouble(m_min->text()),
                   QLocale::c().toDouble(m_max->text()), spacing, &error);
    if (values.isEmpty()) {
        setStatus(error, true);
        return;
    }
    adopt(values);
}

void IsoLevelsPanel::useTypedList()
{
    QString error;
    const QVector<double> values = parseList(m_list->text(), &error);
    if (values.isEmpty()) {
        setStatus(error, true);
        return;
    }
    m_count->setValue(static_cast<int>(values.size()));
    adopt(values);
}

void IsoLevelsPanel::fillTable()
{
    m_table->setRowCount(0);
    // Highest first, as the legend: the innermost surface at the top.
    for (int i = static_cast<int>(m_levels.size()) - 1; i >= 0; --i) {
        const int row = m_table->rowCount();
        m_table->insertRow(row);
        // Six digits: the levels of a simulation differ in the fourth.
        m_table->setItem(row, kValueColumn,
                         new QTableWidgetItem(QString::number(m_levels[i].value, 'g', 6)));
        auto *colour = new QPushButton(this);
        colour->setStyleSheet(swatchStyle(m_levels[i].colour));
        colour->setToolTip(tr("Pick this surface's colour."));
        colour->setAutoDefault(false);
        colour->setFixedWidth(36);   // a swatch, not a button with a label
        connect(colour, &QPushButton::clicked, this, [this, i, colour]() {
            // The sheet runs an event loop: the levels may be rebuilt or reordered while it
            // is up, so the row is applied only if it still holds the level it was opened for.
            const QPointer<QPushButton> swatch(colour);
            const double value = m_levels[i].value;
            const QColor picked = visivo::runColourSheet(this, m_levels[i].colour,
                                                         tr("Surface colour"));
            if (!picked.isValid() || !swatch || i >= m_levels.size()
                || m_levels[i].value != value)
                return;
            m_levels[i].colour = picked;
            swatch->setStyleSheet(swatchStyle(picked));
        });
        m_table->setCellWidget(row, kColourColumn, colour);
        auto *opacity = new QDoubleSpinBox(this);
        opacity->setRange(kMinOpacity, 1.0);
        opacity->setSingleStep(0.05);
        opacity->setDecimals(2);
        opacity->setValue(m_levels[i].opacity);
        connect(opacity, &QDoubleSpinBox::valueChanged, this, [this, i](double v) {
            m_levels[i].opacity = v;
            m_levels[i].opacityEdited = true;
        });
        m_table->setCellWidget(row, kOpacityColumn, opacity);
        // The row is the spin box's own height plus the cell's frame: asked after
        // the style (and the application's style sheet, with its padding) has been
        // applied to it, as a row sized before that clips the digits' bottoms.
        opacity->ensurePolished();
        colour->ensurePolished();
        const int content = std::max({ opacity->sizeHint().height(),
                                       opacity->minimumSizeHint().height(),
                                       colour->sizeHint().height() });
        opacity->setMinimumHeight(opacity->sizeHint().height());
        m_table->setRowHeight(row, content + 2 * m_table->frameWidth() + 6);
    }
    m_table->resizeColumnToContents(kValueColumn);
    m_table->resizeColumnToContents(kColourColumn);
    setStatus(tr("%1 surface(s). Colours follow the colour map; opacity follows the "
                 "ramp above. Edit either, then Apply.").arg(m_levels.size()),
              false);
}
