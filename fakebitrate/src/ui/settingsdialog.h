/*
 * Fooyin Fake Bitrate Detector Plugin
 * Copyright © 2026
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "fakebitratesettings.h"

#include <QDialog>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QSlider;

namespace Fooyin::FakeBitrate {

//! Settings → Plugins → Fake Bitrate Detector.
class SettingsDialog : public QDialog
{
    Q_OBJECT

public:
    explicit SettingsDialog(QWidget* parent = nullptr);

    //! Reads the widgets into a settings struct (viewer-only spectrogram options are kept).
    [[nodiscard]] FakeBitrateSettings currentSettings() const;
    void setSettings(const FakeBitrateSettings& settings);

    void accept() override;

private:
    void restoreDefaults();
    void updateThreadLabel();

    FakeBitrateSettings m_loaded;

    QComboBox* m_mode;
    QComboBox* m_sensitivity;
    QCheckBox* m_checkLossy;
    QCheckBox* m_checkHiRes;
    QCheckBox* m_checkCodecGrid;
    QCheckBox* m_useLossprint;
    QCheckBox* m_useLossprintLossy;
    QCheckBox* m_autoThreads;
    QSlider* m_threads;
    QLabel* m_threadLabel;
    QLineEdit* m_tagField;
    QLineEdit* m_tagFormat;
    QCheckBox* m_skipTagged;
    QCheckBox* m_encoderLines;
};

} // namespace Fooyin::FakeBitrate
