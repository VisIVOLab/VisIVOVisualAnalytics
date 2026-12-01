#include "MovieSizeChooser.h"

#include "MoviePlan.h"

#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>

using namespace Qt::StringLiterals;

namespace visivo {

namespace {
constexpr int kMaxSide = renderexport::kMaxSide;

QSpinBox *sideBox(int value)
{
    auto *box = new QSpinBox;
    box->setRange(16, kMaxSide);
    box->setSingleStep(2);
    box->setValue(value);
    box->setSuffix(u" px"_s);
    return box;
}
} // namespace

MovieSizeChooser::MovieSizeChooser(const QSize &initial, QWidget *parent) : QWidget(parent)
{
    auto *layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_preset = new QComboBox;
    for (const movie::SizePreset &preset : movie::presets())
        m_preset->addItem(preset.label, preset.size);
    m_preset->addItem(u"Custom"_s, QSize());
    m_preset->setToolTip(u"The size of the frames, whatever the size of the window: the view is "
                         u"rendered at this size without resizing the window."_s);
    m_width = sideBox(1920);
    m_height = sideBox(1080);
    m_times = new QLabel(u"×"_s);
    layout->addWidget(m_preset, 1);
    layout->addWidget(m_width);
    layout->addWidget(m_times);
    layout->addWidget(m_height);
    connect(m_preset, &QComboBox::currentIndexChanged, this, [this](int) { sync(); });
    connect(m_width, &QSpinBox::valueChanged, this, [this](int) { emit sizeChanged(size()); });
    connect(m_height, &QSpinBox::valueChanged, this, [this](int) { emit sizeChanged(size()); });
    setSize(initial.isValid() ? initial : QSize(1920, 1080));
}

QSize MovieSizeChooser::size() const
{
    const QSize preset = m_preset->currentData().toSize();
    return preset.isValid() ? preset : QSize(m_width->value(), m_height->value());
}

void MovieSizeChooser::setSize(const QSize &size)
{
    int index = m_preset->count() - 1;   // Custom
    for (int i = 0; i < m_preset->count(); ++i)
        if (m_preset->itemData(i).toSize() == size)
            index = i;
    if (index == m_preset->count() - 1) {
        m_width->setValue(size.width());
        m_height->setValue(size.height());
    }
    m_preset->setCurrentIndex(index);
    sync();
}

void MovieSizeChooser::sync()
{
    const bool custom = !m_preset->currentData().toSize().isValid();
    m_width->setVisible(custom);
    m_height->setVisible(custom);
    m_times->setVisible(custom);
    emit sizeChanged(size());
}

std::optional<QSize> MovieSizeChooser::askCustomSize(QWidget *parent, const QSize &initial)
{
    QDialog ask(parent);
    ask.setWindowTitle(u"Custom size"_s);
    auto *form = new QFormLayout(&ask);
    QSpinBox *width = sideBox(initial.isValid() ? initial.width() : 1920);
    QSpinBox *height = sideBox(initial.isValid() ? initial.height() : 1080);
    form->addRow(u"Width"_s, width);
    form->addRow(u"Height"_s, height);
    auto *box = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
    connect(box, &QDialogButtonBox::accepted, &ask, &QDialog::accept);
    connect(box, &QDialogButtonBox::rejected, &ask, &QDialog::reject);
    form->addRow(box);
    if (ask.exec() != QDialog::Accepted)
        return std::nullopt;
    return QSize(width->value(), height->value());
}

} // namespace visivo
