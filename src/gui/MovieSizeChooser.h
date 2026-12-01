#pragma once

// The size of a movie's frames (issue #54), chosen apart from the window: the
// presets of MoviePlan.h (720p, 1080p, 4K, 8K, square) and a custom width and
// height. One chooser for the cube viewer's movie dialog; the ray-traced card
// uses askCustomSize() for the same custom entry.

#include <QSize>
#include <QWidget>

#include <optional>

class QComboBox;
class QLabel;
class QSpinBox;

namespace visivo {

class MovieSizeChooser : public QWidget
{
    Q_OBJECT

public:
    explicit MovieSizeChooser(const QSize &initial = QSize(1920, 1080), QWidget *parent = nullptr);

    /// The size chosen (never empty).
    QSize size() const;
    void setSize(const QSize &size);

    /// A dialog for a custom width and height, starting at `initial`; empty
    /// when cancelled.
    static std::optional<QSize> askCustomSize(QWidget *parent, const QSize &initial);

signals:
    void sizeChanged(const QSize &size);

private:
    void sync();

    QComboBox *m_preset{ nullptr };
    QSpinBox *m_width{ nullptr };
    QSpinBox *m_height{ nullptr };
    QLabel *m_times{ nullptr };
};

} // namespace visivo
