#pragma once

#include "ToolParamBlock.h"

#include <QPointer>
#include <QString>
#include <QStringList>

class QComboBox;
class QLabel;
class QSpinBox;

struct ChannelMapsConfig
{
    int channelStart{ 0 };
    int channelEnd{ 63 };
    int stride{ 1 };
    int columns{ 8 };
    QString lutName;
    bool sharedRange{ true };
    /// The spectral value of channel channelStart + i, with unit and frame
    /// ("32.1534 km/s LSRK"), as the cube window shows its axis; empty when
    /// the axis is the channel number (issue #496).
    QStringList channelCaptions;
};

/// The parameters of Channel Maps, in the right Inspector (issue #685): the
/// channel range and stride, the grid and the colour map, with Generate at the
/// bottom. The mosaic itself stays a window of its own (ChannelMapsWindow).
class ChannelMapsSettings : public ToolParamBlock
{
    Q_OBJECT

public:
    explicit ChannelMapsSettings(int cubeDepth, int currentSlice, const QString &currentLut,
                                 QWidget *parent = nullptr);

    /// The parameters as set (channels 0-based). Empty channelCaptions: the
    /// window adds them.
    ChannelMapsConfig config() const;
    /// Whether the range can be run (start not after end).
    bool valid() const;
    /// Start the range at the channel the cube shows now, for the next mosaic.
    void setStartChannel(int channel);

signals:
    /// Generate pressed with a valid range.
    void generateRequested();

private:
    void updateSummary();

    int m_cubeDepth;
    QPointer<QSpinBox> m_startSpin;
    QPointer<QSpinBox> m_endSpin;
    QPointer<QSpinBox> m_strideSpin;
    QPointer<QSpinBox> m_colsSpin;
    QPointer<QComboBox> m_lutCombo;
    QPointer<QLabel> m_summaryLabel;
};
